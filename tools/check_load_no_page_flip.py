#!/usr/bin/env python3
"""A level load starts no page flip (the notebook's `HUD_DRC_TurnPages.set`), whatever the load.

The playtest report (2026-11-12): every load into a level (a new game, a save continued, an area change)
played a page-flip sound. The only page flip in the data is the Prepper pad's, DRC manager kit item 0x1E
(`HUD_DRC_Mng.snk`, `HUD_DRC_TurnPages.set`, bus 10), and the DLL has two callers of it: the notebook's and the
game manual's update (`0x1021B700`, `0x102351A0`), each when FIRe's `NotebookPage` (an fscommand the book's
movie sends as a page is turned) differs from the application's own count, which its readiness resets to 0
(`0x1021A2D0`). Nothing sends it on a load: the checks below read the gamecode's own sound starts
(`--front-end-play-sounds`) through each load, from the loading video to 150 frames into the play, and
require none of the pad's page sounds (`HUD_DRC_TurnPages`, `HUD_DRC_OnLine_Scroll_Page`) and no start on
the pad's UI bus (10) in it.

What a load does play with a weapon equipped is its draw sound (`Wea_HandGun_Swap_In_Gen.set` for a gun,
`Wea_Mel_Bat_SwapIn.set` for the bat: a 0.5 s noise burst, the closest of the load's sounds to a page turn):
the inventory's load (`0x101F9610`) starts the weapon switch (behaviour 0x25) on the new survivor, whose
selection arms the weapon (`0x100E6BE0` -> `0x10052CC0`, item 4 of its puppet's kit). That path is read in the
DLL; whether the original's is audible on a load is an open retail check (docs/sound_audit/retail-checks.md),
so the check pins what the code does: it plays once, at the set-up, with a weapon.

Runs the live window's own frames offscreen (ZOMBI --front-end-play, synchronous loads) with isolated
temporary saves: New Game (the intro skipped), the Safe House door's area change (a survivor with a weapon,
the loading video skipped), and a save continued (the bed's save of the survivor with the pad, the bag and a
newspaper in the notebook, made by `check_notebook.py`'s recipe).
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import ZOMBI
from check_notebook import run as headless_run

NEW_GAME = "60 .;1 Enter;40 .;1 Enter;60 .;1 Enter;40 .;1 Enter;150 .;1 Enter;300 W;100 ."
CONTINUE = "60 .;1 Enter;60 .;1 Enter;60 .;1 Enter;150 .;1 Enter;600 ."
DOOR = "30 .;2 E;240 .;2 Enter;90 .;300 W"
PAGE_SOUNDS = ("HUD_DRC_TurnPages.set", "HUD_DRC_OnLine_Scroll_Page.set")
DRAW_SOUNDS = ("Wea_HandGun_Swap_In_Gen.set", "Wea_Mel_Bat_SwapIn.set")
AFTER_PLAY = 150  # frames of play checked after the start state


def run(save, config, script, *args):
    result = subprocess.run([str(ZOMBI), "--data", str(DATA), *args, "--front-end-play", script, "--front-end-play-sounds",
                             "--screenshot", str(save / "end.png"), "--size", "320x180"],
                            cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(save), "ZD_CONFIG_DIR": str(config)},
                            text=True, errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert result.returncode == 0, result.stdout[-2000:]
    return result.stdout.splitlines()


def sounds(lines):
    """(frame, set name, bus) of every sound the gamecode started, in order."""
    found = []
    for line in lines:
        match = re.match(r"front-end-play frame (\d+) sound (.+)$", line)
        if not match:
            continue
        for name, bus in re.findall(r"([A-Za-z0-9_$()]+\.set) \(-?\d+ mB, bus (\d+)\)", match.group(2)):
            found.append((int(match.group(1)), name, int(bus)))
    return found


def frame_of(lines, pattern, after=0):
    for line in lines:
        match = re.search(pattern, line)
        if match and int(match.group(1)) >= after:
            return int(match.group(1))
    raise AssertionError(f"no '{pattern}'")


def check(name, lines, draw):
    loading = frame_of(lines, r"frame (\d+) state 0xe ")
    setup = frame_of(lines, r"frame (\d+) state 0x10 ", loading)
    play = frame_of(lines, r"frame (\d+) state 0x14 ", setup)
    window = [s for s in sounds(lines) if loading <= s[0] <= play + AFTER_PLAY]
    assert any(s[0] >= setup for s in window), f"{name}: nothing started after the set-up"
    for frame, sound, bus in window:
        assert sound not in PAGE_SOUNDS, f"{name}: {sound} at frame {frame} (the load's {loading}..{play})"
        assert bus != 10, f"{name}: {sound} started on the pad's UI bus (10) at frame {frame}"
    drawn = [s for s in window if s[1] in DRAW_SOUNDS and setup <= s[0] <= play + 10]
    if draw:
        assert len(drawn) == 1, f"{name}: the weapon's draw at the set-up played {len(drawn)} times"
        said = f"; the equipped weapon's draw ({drawn[0][1]}) plays once at the set-up"
    else:
        assert not drawn, f"{name}: a weapon's draw with none equipped"
        said = "; no weapon, no draw"
    # (no frame numbers or counts in the line: the regression compares it with a baseline)
    print(f"ok  {name}: no page flip from the loading video to {AFTER_PLAY} frames into the play{said}")


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-load-page-") as folder:
        root = Path(folder)
        for part in ("new", "door", "cont/save", "cont/config"):
            (root / part).mkdir(parents=True)
        check("New Game, the intro skipped", run(root / "new", root / "new", NEW_GAME), draw=False)
        door = ("--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--play-profile", "rebirth", "--play", "--play-start",
                "-34.17,-50.4,60.9,270")
        check("the Safe House door's area change", run(root / "door", root / "door", DOOR, *door), draw=True)
        # A save of the survivor with the pad, the bag and the newspaper's page in the notebook (the bed of
        # check_notebook.py), continued from the main menu
        out = headless_run(root / "cont", "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                           "--give-item", "520,1,20", "--give-item", "532,1,25",
                           "--teleport", "1,-25.914,-22.0,60.93,90", "--teleport", "2.5,-83.3,-6.8,57.913,-90",
                           "--bed-use", "WP_LD_Trigg_REST,3", "--input", "62 .;20 . 0,15;10 .;30 E;600 .",
                           "--every", "6000", "--flow", "--hud")
        assert "save: slept at a bed" in out, "no bed save"
        check("a save continued", run(root / "cont/save", root / "cont/config", CONTINUE), draw=True)


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
