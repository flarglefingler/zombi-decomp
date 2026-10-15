#!/usr/bin/env python3
"""An opened door after an area change, a death and the rebirth (docs/gpe/doors.md 11.4).

The Safe House's door at the subway platform is opened, the player takes the subway exit to the
supermarket (M02), dies there, and the rebirth loads the Safe House again. The door's saved state
opens it once from its initial frame: the world's reinit puts every object back at its initial
transform before its init (0x632250 -> 0x62F470), so a load's first reinit doesn't open the door a
second time (the leaf turned 180 degrees, into the wall beside its frame). Uses the installed Data and
temporary save and config folders; nothing enters the repo.
"""

import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
NAME = "GPE_Door_WoodSafehouse($DAD)_0.obj"
LINE = re.compile(r"^\s*(\d+)\s+\S+ door (listed|state) " + re.escape(NAME) +
                  r" .*?sight ([+-]?[\d.]+),([+-]?[\d.]+) state (\d+)|"
                  r"^\s*(\d+)\s+\S+ door (state) " + re.escape(NAME) + r" state (\d+) .*sight ([+-]?[\d.]+),([+-]?[\d.]+)",
                  re.M)


def run(folder, *args):
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT,
                            env={**os.environ, "ZD_SAVE_DIR": str(folder / "save"),
                                 "ZD_CONFIG_DIR": str(folder / "config")},
                            text=True, capture_output=True)
    if result.returncode:
        raise AssertionError(f"zd_player exited {result.returncode}: {result.stderr[-1200:]}")
    return result.stdout


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-door-rebirth-") as tmp:
        folder = Path(tmp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        # Open the door, the subway exit (M02's mission active) at 3 s, the arrival's screen
        # confirmed, a deadly hit at 20 s, the death screen's confirm, the rebirth
        out = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-11,-14.278,60.92,180",
                  "--mission", "activate,2,1,0.1", "--teleport", "3,-34.17,-50.4,60.9,270",
                  "--paf", "0x1008001,1000,20", "--paf-count", "1",
                  "--input", "20 .;8 W;2 E;180 .;2 E;600 .;2 Enter;1100 .;2 Enter;400 .",
                  "--every", "300", "--flow", "--doors")
        to_m02 = re.search(r"^\s*(\d+) flow level change: ADD19188", out, re.M)
        back = re.search(r"^\s*(\d+) flow level change: ADD190F0", out, re.M)
        assert to_m02 and back and int(back[1]) > int(to_m02[1]), "no area change, death and rebirth"
        rows = []
        for m in LINE.finditer(out):
            if m[1]:
                rows.append((int(m[1]), m[2], float(m[3]), float(m[4]), int(m[5])))
            else:
                rows.append((int(m[6]), m[7], float(m[9]), float(m[10]), int(m[8])))
        closed = next(((x, y) for f, kind, x, y, s in rows if kind == "listed" and f == 0), None)
        opened = next(((x, y) for f, kind, x, y, s in rows if kind == "state" and s == 12 and f < int(to_m02[1])), None)
        reborn = [(x, y, s) for f, kind, x, y, s in rows if kind == "listed" and f > int(back[1])]
        assert closed and opened and reborn, f"door rows missing: {rows[:3]} ... {rows[-3:]}"
        turned = math.degrees(math.acos(max(-1.0, min(1.0, closed[0] * opened[0] + closed[1] * opened[1]))))
        assert abs(turned - 90.0) < 1.0, f"the door didn't open by 90 degrees: {closed} -> {opened}"
        x, y, state = reborn[0]
        assert state == 12, f"the door isn't open after the rebirth (state {state})"
        assert math.dist((x, y), opened) < 0.01, \
            f"the door's leaf after the rebirth {x, y} isn't where it was opened {opened} (closed {closed})"
        print(f"ok  {NAME}: opened {closed} -> {opened}; after M02, the death and the rebirth: {(x, y)}, open")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
