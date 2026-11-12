#!/usr/bin/env python3
"""A spawned effect's MOTION bodies are placed on their targets (0x102728D0, OT-0333).

Puppet::effectSpawn (0x102728D0) ends by asking the physics interface (vt+0x2C) for each of the copy's .mtn
modifiers and calling the entity's vt+0x40 (0x72CD10 -> 0x7508E0): every body goes on its target at the effect's
matrix and its velocities are zeroed. A dismembered zombie's flesh pendulum (VFX_Flesh_Pendulum1..6, a skinned strip
on a .mtn) is such an effect: without the call its free body starts at the world's origin and is dragged across
the room by the chain's joints, at 1.8 to 3.3 m from its bone in the first frames; with it, it hangs off the bone.

The case is regress's zombie_cut_shin (a heavy blow cuts a shin; the draw for the pendulum is deterministic) run with
--every 1 --motion Pendulum: at the frame the pendulum is spawned, every one of its bodies is within half a metre of
the bone it hangs from (the rows' `d`), and stays so over the next ten frames.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS

ARGS = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,9,55.5,270", "--local-second", "4",
        "--zombie", "Roaming_00", "--zpaf", "0x100,150,1,1,3,1,1", "--input", "300 .", "--every", "1", "--melee",
        "--sound", "--gore", "--motion", "Pendulum"]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-effect-motion-") as scratch:
        folder = Path(scratch)
        result = subprocess.run([*HEADLESS, str(DATA), *ARGS], cwd=ROOT, text=True, errors="replace",
                                env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-1500:]
    log = result.stdout
    spawns = [(int(m[1]), m[2]) for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ gore spawn fx\d+ (VFX_Flesh_Pendulum\d)", log, re.M)]
    assert spawns, "no flesh pendulum was spawned: the case's cut changed"
    rows = [(int(m[1]), m[2], float(m[3])) for m in
            re.finditer(r"^\s*(\d+)\s+[\d.]+ motion (VFX_Flesh_Pendulum\d)\.obj/\d+\.\d+ rigid.* d ([0-9.e+-]+)$", log, re.M)]
    for frame, name in spawns:
        near = [d for f, n, d in rows if n == name and frame <= f <= frame + 10]
        assert near, f"{name} spawned at frame {frame} has no body row in the next ten frames"
        assert max(near) < 0.5, f"{name} spawned at frame {frame}: a body is {max(near):.2f} m from its bone"
        print(f"ok  {name} spawned at frame {frame}: its {len(near)} body rows in the next ten frames stay within "
              f"{max(near):.2f} m of the bone")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
