#!/usr/bin/env python3
"""The AI director's start reseeds the seeded generator (open-traces OT-0388 / OT-0184, docs/deviations.md T87 (6)).

`0x1029F3C0` is vt+0x48 of rabbids::AIDirector (vtable `0x10349728`, whose vt+0x0C `0x102A05D0` stores the director in
the AI manager's `+0x60`); the AI manager's init (`0x10284DB0`, at `0x10284DEA`) calls it between the interest and the
sound managers, and it draws `MTH_IntRand(0, 100000)` from the engine's shared 17-bit generator and hands it to
`MTH_RandSeedSet` (805, `0xB92C10`: the Mersenne Twister of `mth::RandomSeedInterface`, which the hordes' spawn points
and `Section_LD` draw from).

ZD_DIRECTOR_TRACE=1 prints `ai-director start: reseed <seed>` at each start. The director object (AIDirector.obj, in the
kit world _kit_interne) is loaded with the kit, the AI manager's init runs at the state's load and again at the world's
first reinit, and the seeds are in [0, 100000), differ from one start to the next (the shared generator moved on) and
repeat exactly on a second run (the headless run is deterministic, docs/engine.md).
Isolated save folders; nothing is written into the repository."""
import os
from pathlib import Path
import re
import sys
import tempfile

from check_saves import run


def starts(folder):
    os.environ["ZD_DIRECTOR_TRACE"] = "1"
    log = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--input", "60 .")
    return [int(m[1]) for m in re.finditer(r"^ai-director start: reseed (-?\d+)$", log, re.M)]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-ai-director-") as scratch:
        first = starts(Path(scratch) / "one")
        second = starts(Path(scratch) / "two")
    assert len(first) >= 2, f"the AI manager's init ran the director's start {len(first)} times"
    assert all(0 <= seed < 100000 for seed in first), f"seeds out of [0, 100000): {first}"
    assert len(set(first)) == len(first), f"the shared generator did not move between the starts: {first}"
    assert first == second, f"two runs differ: {first} / {second}"
    print(f"ok  the AI manager's init runs the director's start {len(first)} times, reseeding with {first} "
          f"(MTH_IntRand(0, 100000) each, the same in a second run)")


if __name__ == "__main__":
    sys.exit(main())
