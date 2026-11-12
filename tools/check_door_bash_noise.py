#!/usr/bin/env python3
"""The noise of a door bashed open by the player's run (rabbids::Door::smash, 0x10156930; docs/gpe/doors.md 6).

The Safe House room's bedroom door (a type 0 door) used while the player's run (behaviour 0x2D) is on: the
smash motion and then the interest manager's stimulus 0x10295490(the door's position, life 5, radius 20, path
radius 20, priority 2, follow 0, no emitter, type 0x10, for all), seen with ZD_INTEREST_TRACE. A plain use of
the same door (walking, no shift) bashes nothing and adds no stimulus of type 0x10.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT
from zombi_app import HEADLESS

START = ["--wog", "M01M02_SafeHouseRoomSASS", "--start", "-81,11.156,57.922,0"]
BASH = ["--input", "10 .;48 W+LShift;2 W+LShift+E;30 W+LShift;30 .", "--every", "30", "--doors", "--interact"]
WALK = ["--input", "10 .;48 W;2 W+E;30 W;30 .", "--every", "30", "--doors", "--interact"]
STIMULUS = re.compile(r"^interest type 0x10 at ([-\d.]+),([-\d.]+),([-\d.]+) life 5\.00 radius 20\.00 path 20\.00 "
                      r"priority 2 follow 0$", re.M)


def run(folder, *args):
    folder.mkdir(parents=True)
    env = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"), "ZD_INTEREST_TRACE": "1"}
    result = subprocess.run([*HEADLESS, str(DATA), *START, *args], cwd=ROOT, env=env, text=True,
                            errors="backslashreplace", capture_output=True)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout, result.stderr


def main():
    with tempfile.TemporaryDirectory(prefix="zd-door-bash-noise-") as scratch:
        out, err = run(Path(scratch) / "bash", *BASH)
        walk_out, walk_err = run(Path(scratch) / "walk", *WALK)
    bashed = STIMULUS.findall(err)
    print(f"door bash noise: {len(bashed)} stimulus at {bashed}")
    assert len(bashed) == 1, "the bashed door made no noise (or made more than one)"
    assert not STIMULUS.findall(walk_err), "a walked-through door made the bash noise"
    print("ok  the run's bash makes the door's noise (type 0x10, life 5, radius 20, priority 2)")


if __name__ == "__main__":
    sys.exit(main())
