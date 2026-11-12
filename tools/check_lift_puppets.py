#!/usr/bin/env python3
"""A parked puppet of the player's keeps its place in its father's space (OBJ_PosSetCut, 0x6D0730).

The player's puppets are swapped (docs/player.md): the backpack and every loot bring out the third person's,
which the placement (`Puppet::placeObject`) puts at the actor with `OBJ_PosSetCut`. Standing in Ravens Flat's lift
car makes the puppet in use the car's child (the DYN's ground report on the COB with modifier flag 0x20000,
docs/formats/physics.md 2.4), and the one parked keeps the car as its father when the other comes out. The exe's
`OBJ_PosSetCut` sets the matrix through 0x62F880(m, 1, 1) like every position set, which keeps a child's local in
its father's space; the engine wrote the translation into the matrix alone, the child's local stayed where the
puppet was last placed, and the next object pass put the puppet back at it: the player who had opened the
backpack (or looted a body) in the car, walked out and opened it again in the hall came out of the swap in the car,
where the first one was done (reported on a live build: looting a zombie outside the lift took the player back
into the car at the first corpse, whose doors had closed behind them).

The run: the lift ridden to floor 15, the shaft zombies killed, the backpack opened and closed in the car (Tab,
twice), the player walked out into the hall (W), the backpack opened again. The player must stay in the hall.
"""

import os
from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M08_RavensFlatSASStoRavensFlat"
# nav_moving_lift's run (the player into the car at 6 s, the lift called at frames 100 and 462), the shaft zombies
# killed as they come into the car (38 s on), then at frame 2,700 the backpack opened and closed, 150 frames of W
# out of the car's door (the car's at y 53.6, the hall beyond it), and the backpack opened again at 3,300
ARGS = ("--wog", WOG, "--start", "128.152,52.45,-9,90", "--teleport", "6,128.5,54.3,-9,210",
        "--teleport", "8.5,129.19,55.69,-9,270", "--give-item", "520,1,1", "--give-item", "532,1,2",
        "--zpaf", "0x100032,10000,6,6,38,1,4", "--interact", "--drc", "--every", "30",
        "--object-state", "Casual_Third_H,Casual_First",
        "--input", "100 .;2 E;360 .;2 E;1860 .;376 .;1 Tab;120 .;1 Tab;120 .;150 W;120 .;1 Tab;120 .;1 Tab;120 .")

os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-lift-puppets-") as temporary:
        log = run(Path(temporary) / "lift", *ARGS)
    feet = {int(f): (float(y), float(z)) for f, y, z in re.findall(
        r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+\S+\s+\S+\s+(\S+)\s+(\S+)\s", log, re.M)}
    third = {int(f): float(y) for f, y in re.findall(
        r"^\s*(\d+)\s+\S+ object-state Casual_Third_H\S* copy \d+ applied \d \S+ \S+ at [^,]+,([^,]+),", log, re.M)}
    father = {int(f) for f in re.findall(r"^\s*(\d+)\s+\S+ object-father Casual_Third_H\S* father GHE_Asc_Base_Motion_0", log, re.M)}
    # the car at floor 15 (z 15.0), the player in it before the walk (y 55.69 at its back) and in the hall after
    assert feet[2640][0] > 55.0 and feet[2640][1] > 14.9, feet[2640]
    assert feet[3240][0] < 50.0 and feet[3240][1] > 14.9, f"the player didn't walk out of the car: {feet[3240]}"
    # the third person's puppet was the car's child in the car and stays so while parked (it is not applied)
    assert 2880 in father and 3240 in father, "the parked third-person puppet wasn't the lift car's child"
    # the backpack opened in the hall: the puppet comes out of the swap at the player, the player stays
    assert third[3300] < 50.0, f"the third person's puppet came out in the car: y {third[3300]}"
    for frame in range(3300, 3451, 30):
        y, z = feet[frame]
        assert y < 50.0 and z > 14.9, f"frame {frame}: the player was taken back into the lift: y {y} z {z}"
    print("ok  the backpack opened in the hall after one in the lift car: the third person's puppet is placed at "
          "the player, who stays in the hall")


if __name__ == "__main__":
    main()
