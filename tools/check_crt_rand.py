#!/usr/bin/env python3
"""The game thread's C runtime rand() (Gear/Math/CrtRand.h, docs/deviations.md T335, open-traces OT-0387).

ZOMBI.exe and Rabbids.win32.f.dll both import rand() from MSVCR110.DLL, whose generator (_holdrand, 1 at the
thread's start; holdrand * 214013 + 2531011, bits 16..30) is the calling thread's, so the DLL's draws (the
resources manager's random_shuffle, 0x102C2FE0) follow whatever the exe drew before them on that thread. The only
such draws in the campaign are the post chain's glitch effect's table, 0x520DF0, made when the display's view
is created at the start (0x45B830 -> 0x478140 -> 0x4832C0 -> 0x484060 -> 0x4B8170: 0x24C2 words). So the first
draw the gamecode gets is the 0x24C3rd of the generator from 1, not the first.

`ZOMBI --headless <Data> --crt-rand N` prints the engine's first N draws; this recomputes them independently.
Nothing is written into the repository."""
import os
from pathlib import Path
import re
import subprocess
import sys

from zombi_app import HEADLESS

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
TABLE = 0x24C2  # 0x520DF0's loop count


def expected(count):
    hold = 1
    out = []
    for i in range(TABLE + count):
        hold = (hold * 214013 + 2531011) & 0xFFFFFFFF
        if i >= TABLE:
            out.append((hold >> 16) & 0x7FFF)
    return out


def main():
    count = 12
    run = subprocess.run([*HEADLESS, str(DATA), "--crt-rand", str(count)], capture_output=True, text=True, timeout=120)
    assert run.returncode == 0, run.stderr
    got = [int(m[2]) for m in re.finditer(r"^crt-rand (\d+) (\d+)$", run.stdout, re.M)]
    want = expected(count)
    assert got == want, f"the engine's draws {got} differ from the generator after the table's {TABLE}: {want}"
    # The first draws of a fresh thread, for contrast: the table's draws are not skipped by accident
    assert want[0] != 41, "the generator from seed 1 draws 41 first: the table's draws were not counted"
    print(f"ok  the shared rand() starts after the post chain's {TABLE} draws: {want[:4]} ...")


if __name__ == "__main__":
    sys.exit(main())
