#!/usr/bin/env python3
"""Exercise the shipped Front Gates SCR graph with and without its trigger zone.

The summary deliberately reads the script's rule transitions and the sound log,
not a hand-authored thunder clock.  No game audio is copied into the repository.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
WOG = "M04M05_FrontGatestoFrontGatesSASshelter"
THUNDER = re.compile(r"^\s*(\d+)\s+[\d.]+ sound (Amb_Sfx_Thunder_[^ ]+\.set)", re.M)


def run(start: str, zone: bool, saves: str, teleports: tuple[str, ...] = ()) -> tuple[str, str]:
    args = [str(PLAYER), str(DATA), "--wog", WOG, "--start", start,
            "--input", "900 .", "--every", "900", "--sound"]
    if zone:
        args += ["--obj-apply", "LD_ZDE_BeginThunder_Random,1,0"]
    for teleport in teleports:
        args += ["--teleport", teleport]
    result = subprocess.run(args, cwd=ROOT, text=True, capture_output=True,
                            env={**os.environ, "ZD_SAVE_DIR": saves, "ZD_SCR_TRACE": "1"})
    if result.returncode:
        raise AssertionError(f"zd_player exited {result.returncode}: {result.stderr[-1200:]}")
    if "SCR " in result.stderr and "stopped at word" in result.stderr:
        raise AssertionError("an SCR instance stopped: " +
                             next(line for line in result.stderr.splitlines() if "stopped at word" in line))
    return result.stdout, result.stderr


def main() -> None:
    with tempfile.TemporaryDirectory(prefix="zd-scr-save-") as saves:
        # Both positions are in the actual Front Gates WOG.  The zone's shipped
        # transform is (-26.3666,-10.9787,2.2789); the second position is outside.
        inside, inside_rules = run("-26.36,-10.98,2.28,0", True, saves)
        outside, outside_rules = run("10,20,0,0", False, saves)
        # The compiled Start_Thunder rule becomes a one-shot after its first
        # true zone test. A later move out and back must not reset that rule.
        reentry, reentry_rules = run("-26.36,-10.98,2.28,0", True, saves,
                                     ("0,-26.36,-10.98,2.28,0", "4,10,20,0,0",
                                      "8,-26.36,-10.98,2.28,0"))
    for rule in ("Start_Thunder", "Sun_Thunder", "Sun_Update", "Display_Lighting"):
        assert re.search(rf"SCR 5F10C6AF rule {rule} flags", inside_rules), rule
    assert re.search(r"zone 5F10BCE3 loaded 1 inside 1", inside_rules), "trigger zone was never entered"
    assert not re.search(r"zone 5F10BCE3 loaded 1 inside 1", outside_rules), "outside position entered trigger"
    with_zone = [(int(frame), name) for frame, name in THUNDER.findall(inside)]
    without_zone = [(int(frame), name) for frame, name in THUNDER.findall(outside)]
    assert with_zone and with_zone[0][0] == 153, f"triggered thunder timing: {with_zone}"
    assert any("Distant" in name for _, name in with_zone), f"triggered thunder sounds: {with_zone}"
    assert not any("Distant" in name for _, name in without_zone), f"distant thunder outside zone: {without_zone}"
    assert reentry.count("teleport ") == 3, "zone exit/re-entry teleports"
    assert reentry_rules.count("rule Start_Thunder flags 9 -> A") == 1, "one-shot thunder rule restarted"
    assert THUNDER.search(reentry), "zone-entry thunder absent"
    print("SCR Front Gates: trigger entered; Start_Thunder -> Sun_Thunder -> Sun_Update and lightning rules ran")
    print("SCR Front Gates: zone thunder starts at frame 153 with distant/crack kits; outside has no distant kit")
    print("SCR Front Gates: exit/re-entry retains the one-shot Start_Thunder rule state")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
