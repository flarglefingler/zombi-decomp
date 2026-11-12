#!/usr/bin/env python3
"""A zombie's anti-penetration runs (0x1008CD50, OT-0344, T309).

The after-physics callback of every zombie's puppet (0x100867A0) starts with 0x1008CD50: it measures how far each
of the body's bones (the neck 0.4 m, the hands and forearms 0.2 m, the legs 0.3 m; the legs left out in category 7
or 4) lies out from the object horizontally, takes out the bone that lies most along the direction the animation's
magic box ends in (or the longest), smooths a reach (+0xAF0) toward it at 6 m/s (its height the bone's, at least
0.2) and casts a ray from the object's position at that height along the reach, for the next frame's answer. The
hips are pushed out (+0xAFC) only when the cast meets a keyframed body.

The original takes the reach's height (the bone's height above the object) for the ray's world height, so on a
level above the ground it casts below the floor and meets nothing; the subway (z 55) is such a level. The check
runs the subway's roaming zombie with --penetration rows:

 - the reach is non-zero and moves (the bone choice follows the animation); it stays within the longest bone
   offset plus its radius horizontally (1.5 m at most) and between 0.2 m and 1.6 m high, the bones' heights;
 - the hips' shift stays zero, as no keyframed body lies at the reach's height.

Without the anti-penetration the reach never leaves zero.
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

ARGS = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "7,-7,55.5,-90", "--local-second", "34",
        "--input", "600 .", "--every", "10", "--zombie", "Roaming_00", "--penetration"]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-anti-penetration-") as scratch:
        folder = Path(scratch)
        result = subprocess.run([*HEADLESS, str(DATA), *ARGS], cwd=ROOT, text=True, errors="replace",
                                env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-1500:]
    rows = []
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ penetration \S+ reach (\S+) shift (\S+)$", result.stdout, re.M):
        reach = [float(v) for v in m[2].split(",")]
        shift = [float(v) for v in m[3].split(",")]
        rows.append((int(m[1]), reach, shift))
    assert len(rows) >= 40, f"too few penetration rows: {len(rows)}"
    later = [r for r in rows if r[0] >= 30]
    moving = [r for r in later if any(abs(v) > 1e-4 for v in r[1])]
    assert len(moving) >= 0.8 * len(later), f"the reach is zero in {len(later) - len(moving)} of {len(later)} rows"
    assert len({tuple(r[1]) for r in later}) > 10, "the reach never moves"
    for frame, reach, shift in later:
        assert (reach[0] ** 2 + reach[1] ** 2) ** 0.5 < 1.5, f"frame {frame}: reach {reach} is too long"
        assert -1e-4 <= reach[2] <= 1.6, f"frame {frame}: reach height {reach[2]}"
        assert all(abs(v) < 1e-6 for v in shift), f"frame {frame}: hips shifted by {shift} with no keyframed body"
    print(f"ok  {len(rows)} rows: the reach moves in {len(moving)} of {len(later)} (within 1.5 m, heights "
          f"{min(r[1][2] for r in later):.2f}..{max(r[1][2] for r in later):.2f}), the hips' shift stays zero")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
