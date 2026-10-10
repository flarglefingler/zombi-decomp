#!/usr/bin/env python3
"""Check the traced weather state and SLib global parameter transitions."""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
ROW = re.compile(r"^\s*(\d+)\s+[\d.]+ weather present (\d) target (\d) value ([\d.]+) covered (\d) rain-param ([-\d.]+) roof-param ([-\d.]+) lists (\d+)/(\d+)$")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-weather-save-") as saves:
        run = subprocess.run([
            str(PLAYER), str(DATA), "--wog", "M04M05_FrontGatestoFrontGatesSASshelter",
            "--input", "780 .", "--every", "60", "--weather", "--sound",
            "--weather-set", "1,1", "--weather-set", "2,5", "--weather-set", "0,10",
        ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True)
    assert run.returncode == 0, f"zd_player exited {run.returncode}: {run.stderr[-1200:]}"
    rows = {}
    for line in run.stdout.splitlines():
        if match := ROW.match(line):
            frame = int(match[1])
            rows[frame] = (int(match[2]), int(match[3]), float(match[4]), int(match[5]),
                           float(match[6]), float(match[7]), int(match[8]), int(match[9]))
    for frame, target, value in [(60, 0, 0), (120, 1, .25), (180, 1, .5),
                                 (240, 1, .75), (300, 1, 1), (360, 2, 1 + 1 / 12),
                                 (600, 2, 1 + 5 / 12), (660, 0, 1 + 4 / 12)]:
        assert frame in rows, f"missing weather row {frame}"
        present, actual_target, actual, covered, rain, roof, outside, inside = rows[frame]
        assert present == 1 and actual_target == target and covered == 0, f"frame {frame}: {rows[frame]}"
        assert (outside, inside) == (35, 19), f"frame {frame}: list-5/list-6 {outside}/{inside}"
        assert abs(actual - value) < .004, f"frame {frame}: blend {actual}, expected {value}"
        assert abs(rain - (actual - 1)) < .0002 and roof == 0, f"frame {frame}: SLib params {rain}, {roof}"
    for target in (1, 2, 0):
        assert f"weather set {target}: done" in run.stdout, f"weather state {target} did not run"
    print("Weather 0 -> light -> heavy -> dry: 35/19 rain objects, 4 s / 12 s blends and SLib 0x9B/0x9C match")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
