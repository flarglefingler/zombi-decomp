#!/usr/bin/env python3
"""The Front Swamp SAS1's missing floor at (-191.5, -64.5, -6.55) (docs/player.md, Collision, "The SAS1 passage").

Playtest finding: in `M09M10_FrontSwamptoFrontSwampSAS1` a player teleported to (-191.5, -64.5, -6.55)
falls through the world, and `LD_Sas1_ExteriorBeach_Thames` has no triangle there. The data says the
spot is not in the room at all, the way the original's collision is built:

- `LD_Sas1_ExteriorBeach_Thames.PC.geo` (the level's whole collision around the airlock) holds 204
  triangles, all of which the engine loads; they close the passage that joins the airlock to the beach
  (a floor at z -6.567 between y -67.8 and -65.8, a ceiling at -3.11, walls on both sides) and no
  triangle's footprint covers (-191.5, -64.5);
- the passage's north wall is the plane y = -65.798 (the Thames object's triangles and
  `ToL_SAS1_Room02.obj`'s wall, a vertical face with normal -y), so the spot is 1.3 m inside the rock
  behind it; the other collision around (the airlock's doors, `ToL_SAS1_Room01` and `ToL_SAS1_Room02`'s
  floors, the level art's group 7 meshes) does not reach it either;
- the other collision objects near it in the data (`LD_Back` at z -10.6, the `($E42)` doors) belong to
  another level's worlds, not to this state's.

So the retail player there has nothing to stand on either. The check asks the engine's own ray casts
(all groups, mask 0xFFFFFFFF) for the floor at the spot, the passage's floor a metre and a half south
of it, and the wall between them.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M09M10_FrontSwamptoFrontSwampSAS1"


def hits(log):
    """(origin, [(object, point)]) for every ray, in the order they were asked"""
    out = []
    for line in log.splitlines():
        m = re.search(r"^\s*\d+\s+\S+ ray from (\S+?),(\S+?),(\S+?) delta", line)
        if m:
            out.append(((float(m[1]), float(m[2]), float(m[3])), []))
            continue
        m = re.search(r"ray hit \d+ dist \S+ at (\S+?),(\S+?),(\S+?) normal (\S+?),(\S+?),(\S+?) obj (\S+) kind", line)
        if m and out:
            out[-1][1].append((m[7], tuple(float(m[i]) for i in range(1, 7))))
    return out


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-sas1-") as temporary:
        log = run(Path(temporary), "--wog", WOG, "--input", "10 .", "--every", "100",
                  # straight down through the spot, from the player's head height
                  "--ray", "5,-191.5,-64.5,-5.5,0,0,-10,0xFFFFFFFF,4",
                  # the passage's floor 1.5 m south of it, and the ramp up to the airlock's room
                  "--ray", "5,-190,-66.5,-5.5,0,0,-10,0xFFFFFFFF,1",
                  "--ray", "5,-192,-66,-5.5,0,0,-10,0xFFFFFFFF,1",
                  # from the passage north through the spot: the wall stops the ray at y -65.798
                  "--ray", "5,-191.5,-66.5,-5.5,0,3,0,0xFFFFFFFF,1")
    rays = hits(log)
    assert len(rays) == 4, rays
    spot, floor, ramp, wall = rays
    assert spot[1] == [], f"the spot has ground: {spot}"
    obj, at = floor[1][0]
    assert obj.startswith("ToL_SAS1_Room") and abs(at[2] + 6.5665) < 0.01 and at[5] > 0.99, floor
    obj, at = ramp[1][0]
    assert obj == "LD_Sas1_ExteriorBeach_Thames.obj" and abs(at[2] + 6.4652) < 0.01, ramp
    obj, at = wall[1][0]
    assert obj.startswith("ToL_SAS1_Room") and abs(at[1] + 65.7995) < 0.01 and at[4] < -0.99, wall
    print("ok  (-191.5, -64.5): no collision under it in any group; the passage's floor 1.5 m south is "
          "ToL_SAS1_Room's (z -6.5665), its north wall (the room art's, y -65.7995) is between")


if __name__ == "__main__":
    main()
