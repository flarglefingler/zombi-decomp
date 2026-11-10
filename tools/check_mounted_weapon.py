#!/usr/bin/env python3
"""Mounted gun placement and real bullet impacts, with isolated save/config folders."""

import os
from pathlib import Path
import re
import sys
import tempfile

from check_saves import DATA, HEADLESS, ZOMBI, run
from check_save_weapons import mounted


WORLD = "M04M05_FrontGatestoFrontGatesSASshelter"
START = "0.1,28.27,-0.09,201.36"

# The outcome rides on a fixed run of the gamecode's random draws (the bullets' spread decides which body
# part each one meets, and a head hit is 270, not 90): the arms' idle variation would draw from it (docs/engine.md).
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and set ZD_ZOMBI/ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-mounted-") as scratch:
        root = Path(scratch)
        # No injected damage: application 19 launches 90-damage bullets at this zombie.
        result = run(root / "zombie", "--wog", WORLD, "--start", START, "--profile", "rebirth",
                     "--zplace", "Seq04_BuckDoor_D,-8,25.1,-0.09,90",
                     "--input", "90 .;1 E;60 LMB;60 .", "--mounted", "--melee",
                     "--zombie", "Seq04_BuckDoor_D", "--every", "10")
        assert re.search(r"\b60\s+1\.000 mounted visual DA9006BB skinned 1 at -1\.323,27\.719,-0\.088", result), \
            "mounted gun has no placed skin before interaction"
        for hit, hp in enumerate((260, 170, 80, 0), 1):
            assert re.search(rf"zombie .* hit {hit} .*dmg 90\.0000 hp {hp}\.000\b", result), \
                f"mounted bullet {hit} did not apply damage to the zombie"
        points = re.findall(r"paf to - type 0x101 dmg 90\.0000 .*pos ([^ ]+)", result)
        assert any(float(point.split(",")[0]) < -15 for point in points), \
            "wall impacts lost their world hit position"
        print("ok  mounted gun: initial skin placement, four bullet hits kill, wall hit positions")

        # Remove attackers so they cannot interrupt aiming. The barrel receives only gunfire.
        result = run(root / "barrel", "--wog", WORLD, "--start", START, "--profile", "rebirth",
                     "--zpaf", "0x100032,1000,6,6,0.1,0.05,20",
                     "--input", "90 .;1 E;30 .;1 . 600,30;30 .;80 LMB;180 .",
                     "--mounted", "--melee", "--destructibles", "--explosions", "--every", "60")
        assert re.search(r"paf to PFB_GPE_BarrelExplosive.*type 0x101 dmg 90\.0000", result), \
            "mounted bullet did not hit the barrel"
        assert re.search(r"destructible .*\(95D00F4D\).*hp 0\.000/90\.0 .*destroyed 1", result), \
            "mounted bullet did not destroy the barrel"
        assert "explosion Effect_Zone_Explosion_RedBarrel.obj" in result, "barrel explosion did not start"
        print("ok  mounted gun: bullet damage destroys barrel and starts its explosion")
        mounted(root / "persistence")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError, StopIteration) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
