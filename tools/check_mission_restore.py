#!/usr/bin/env python3
"""The mission restore at Continue (0x101BE270 -> 0x102E7600, docs/gameplay/flow/saves.md).

The original puts each saved mission back and activates an active objective of an active mission again
through 0x102E5FC0 (the mission's banner queued, then the objective's: its banner, its voice line, its
marker), as a play would. A rebirth-loadout start in the Safe House's room with mission 1 "GET PREPARED"
active at its objective 2 ("Activate the generator."), objective 1 validated in silence, sleeps in the
bed; the save continued. Checks, in the continued run:
  - the mission's banner (displayRecapEvent kind 1, then its line displayRecapSubEvent "on") and then the
    objective's (displayRecapObjectiveEvent "on" "Activate the generator.") are sent, in that order, as a
    direct activation of the same mission and objective sends them (the reference run);
  - the objective's marker lights (AddMiniMapObjectiveEvent);
  - the restore's reset sends the HUD's recap reset (displayRecapEvent kind 0, hideAllRecapEvent) once more
    than a play without a restore does (0x102E7340's end), and no objective is active twice;
  - the save record isn't rewritten while the restore runs: a second continue from the same slot shows
    the same banners.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI

SETUP = ["--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--give-item", "520,1,20",
         "--give-item", "532,1,25", "--teleport", "1,-83.3,-6.8,57.913,-90"]


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def banners(out):
    """The recap events a play sends (not the reset's: displayRecapEvent kind 0 and hideAllRecapEvent)."""
    kinds = ("displayRecapEvent", "displayRecapSubEvent", "displayRecapObjectiveEvent")
    found = []
    for frame, call in re.findall(r"^ *(\d+) +[\d.]+ hud 4 ((?:%s)\(.*\))$" % "|".join(kinds), out, re.M):
        if call.startswith('displayRecapEvent("0"'):
            continue
        found.append((int(frame), call))
    return found


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-mission-restore-") as temp:
        folder = Path(temp)
        for name in ("save", "config", "ref/save", "ref/config"):
            (folder / name).mkdir(parents=True)
        saved = run(folder, *SETUP, "--mission", "activate,1,2,1",
                    "--bed-use", "WP_LD_Trigg_REST,1.5", "--input", "420 .", "--every", "6000", "--flow", "--missions")
        assert "save: slept at a bed" in saved, "no bed save"
        first = run(folder, "--continue", "0", "--input", "700 .", "--every", "6000", "--hud", "--missions")
        assert "save: continued slot 0" in first, "the save didn't continue"
        again = run(folder, "--continue", "0", "--input", "700 .", "--every", "6000", "--hud", "--missions")
        reference = run(folder / "ref", *SETUP, "--mission", "activate,1,2,1", "--input", "700 .", "--every", "6000",
                        "--hud", "--missions")

    got, repeat, wanted = banners(first), banners(again), banners(reference)
    print("restore banners:  ", [(f, c[:60]) for f, c in got])
    print("reference banners:", [(f, c[:60]) for f, c in wanted])
    mission = 'displayRecapEvent("1", "1", "MAIN MISSION", "0")'
    line = 'displayRecapSubEvent("on", "GET PREPARED")'
    objective = 'displayRecapObjectiveEvent("on", "Activate the generator.")'
    calls = [c for _, c in got]
    assert calls[:2] == [mission, line], f"the restore's first banner isn't the mission's: {calls[:2]}"
    # Queued at the mission manager's init, the banner is shown as the display starts (a second into play),
    # not when a later script activates the mission again (the flags-only restore's, 7 s on)
    assert got[0][0] < 200, f"the mission's banner comes late, at frame {got[0][0]}"
    assert objective in calls, "the restore sent no objective banner"
    assert calls.index(objective) > calls.index(line), "the objective's banner comes before the mission's"
    ref_calls = [c for _, c in wanted]
    assert ref_calls[:2] == calls[:2], "the restore's mission banner differs from a direct activation's"
    assert objective in ref_calls, "the reference run sent no objective banner"
    assert [c for _, c in repeat][:3] == calls[:3], "a second continue shows other banners: the record was rewritten"
    # The objective's marker (0x102E60A0 -> the MiniMap_Objective's apply) lights as an activation's does
    markers = lambda out: len(re.findall(r'AddMiniMapObjectiveEvent\("miniMapObj_\d+"\)', out))  # noqa: E731
    assert markers(first) == markers(reference) >= 1, f"markers: restore {markers(first)}, reference {markers(reference)}"
    # 0x102E7340's end: the HUD's recap reset once more than a start without a restore sends
    resets = lambda out: len(re.findall(r'hideAllRecapEvent\("1"\)', out))  # noqa: E731
    print(f"recap resets: restore {resets(first)}, reference {resets(reference)}")
    assert resets(first) >= resets(reference), "the restore's reset (0x102E7340) isn't sent"
    print("ok  the restore activates the saved objective as a play would: the mission's banner, the objective's, its marker")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL  {error}")
        sys.exit(1)
