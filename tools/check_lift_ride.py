#!/usr/bin/env python3
"""A character on a moving COB with modifier flag 0x20000 becomes its object's child (0x7BE260).

Ravens Flat's lift car (`GHE_Asc_Base_Motion_0`, `0x20000` in its .coi: one of two in the game, with
the Nursery's secret door) carries the player up its 24 m rise as a child of its object: the player's
feet keep the same height over the car's floor (0.125 m, the car's origin to its floor plus the
DYN's skin) to a thousandth through the whole ride. Without the parenting the car's floor pushed the
player up through ordinary contacts and the player lagged it by a frame of its travel (0.033 m, so
0.093 m over the floor), and a lift going down let the player fall behind it.
"""

import os
from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M08_RavensFlatSASStoRavensFlat"
# The same run as nav_moving_lift's: the player moved into the car at 6 s, the lift called at frame
# 100, the player's call at frame 462; the log every 20 frames has the player's row (column 8 its
# height) and the lift's navigation actor (31349) frame
ARGS = ("--wog", WOG, "--start", "128.152,52.45,-9,90", "--teleport", "6,128.5,54.3,-9,210", "--nav-actors")

os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-lift-ride-") as temporary:
        log = run(Path(temporary) / "lift", *ARGS, "--input", "100 .;2 E;360 .;2 E;1760 .", "--every", "20")
        car = {int(f): float(z) for f, z in re.findall(
            r"^\s*(\d+)\s+\S+ nav actor 31349 mesh 74EAB8F147DD6C43 layer 0 kind 1 frame [^,]+,[^,]+,(\S+)", log, re.M)}
        player = {int(f): float(z) for f, z in re.findall(
            r"^\s*(\d+)\s+\S+\s+14\s+0\s+\S+\s+\S+\s+\S+\s+(\S+)", log, re.M)}
        ride = [(frame, player[frame] - car[frame]) for frame in sorted(car) if frame in player and 1500 <= frame <= 2200]
        assert len(ride) >= 30, f"the player's ride isn't in the log: {len(ride)} rows"
        heights = [z for _, z in ride]
        assert abs(max(car.values()) - min(car.values()) - 24.0) < 0.01, "the lift did not make its 24 m rise"
        assert max(heights) - min(heights) < 0.001, f"the player's height over the car varies: {ride}"
        assert abs(sum(heights) / len(heights) - 0.1259) < 0.0015, f"the player is not on the car's floor: {heights[:3]}"
        print(f"ok  the player rides the lift as its child: {len(ride)} rows, {min(heights):.4f} to {max(heights):.4f} m over the car")


if __name__ == "__main__":
    main()
