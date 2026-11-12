#!/usr/bin/env python3
"""The Front Swamp SAS1's footsteps (docs/player.md, Footsteps, "A floor with no surface"; known-bugs.md #244).

Playtest report: walking in `M09M10_FrontSwamptoFrontSwampSAS1` (the state's start is the SAS1 room's
west end, feet -199.962 -63.035 -6.313; the report's spot is -195.102 -63.315 -6.313) the footsteps are
not concrete's. What the data and the gamecode make of it, the way the original does:

- the footstep's surface is `rabbids::GMatManager`'s ground ray (0x102A9050), 0.8 m above the feet to
  0.7 m under them, default mask 0x52801 (the level art's render meshes, group 7), first hit's
  sound id (physics::Interface hit vt+0xC: the hit body's `.mat` element -> `.mta` +0x20);
- the SAS1 room's own floor (`ToL_SAS1_Room01.obj`, element `ToL_SAS1_Floorsbeton.mta`) carries
  sound id 0 (Generique, "no surface"), the next room's (`ToL_SAS1_Room02.obj`, `ToL_SAS1_Floor.mta`)
  id 4 (Concrete); the dirt patches lying on Room01's floor (`ToL_SAS1_Drt_GroundDirt.obj` and
  its like, id 2) are meshes of group 7 too and are hit first where they lie;
- `Puppet::surfaceSoundPlay` (0x10274760) keeps the puppet's previous surface (+0x1F4) when the ray's
  id is under 1, so after the first step on a gravel patch every step on the id-0 floor is gravel's.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M09M10_FrontSwamptoFrontSwampSAS1"


def rays(log):
    """(frame, from-xy, object, sound id) for every ray's first hit"""
    out, origin = [], None
    for line in log.splitlines():
        m = re.search(r"^\s*(\d+)\s+\S+ ray from (\S+?),(\S+?),", line)
        if m:
            origin = (int(m[1]), float(m[2]), float(m[3]))
            continue
        m = re.search(r"ray hit 0 .* obj (\S+) kind \d+ part \d+ sound (\d+) gmat", line)
        if m and origin:
            out.append((origin, m[1], int(m[2])))
            origin = None
    return out


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-swamp-fs-") as temporary:
        folder = Path(temporary)
        # The report's spot, and Room02's floor, straight down through the footstep's segment
        spot = run(folder, "--wog", WOG, "--start", "-195.102,-63.315,-6.313,0", "--input", "60 .", "--every", "60",
                   "--ray", "50,-195.102,-63.315,-5.513,0,0,-1.5,0x52801,1",
                   "--ray", "50,-190,-66.8,-5.513,0,0,-1.5,0x52801,1",
                   "--ray", "50,-199.1,-63.035,-5.513,0,0,-1.5,0x52801,1")
        # The state's own start, walking east through Room01: the steps, and the ray under three of them
        walk = run(folder, "--wog", WOG, "--input", "30 .;300 W", "--every", "10", "--sound",
                   "--ray", "88,-197.6,-63.035,-5.513,0,0,-1.5,0x52801,1",
                   "--ray", "116,-196.2,-63.035,-5.513,0,0,-1.5,0x52801,1",
                   "--ray", "144,-194.9,-63.035,-5.513,0,0,-1.5,0x52801,1")
    (_, spot_obj, spot_id), (_, room02_obj, room02_id), (_, patch_obj, patch_id) = rays(spot)
    assert (spot_obj, spot_id) == ("ToL_SAS1_Room01.obj", 0), (spot_obj, spot_id)
    assert (room02_obj, room02_id) == ("ToL_SAS1_Room02.obj", 4), (room02_obj, room02_id)
    assert patch_obj.startswith("ToL_SAS1_Drt_") and patch_id == 2, (patch_obj, patch_id)
    print("ok  the report's spot: the ground ray hits ToL_SAS1_Room01.obj, sound id 0 (no surface); "
          "Room02's floor is id 4 (Concrete); a dirt patch on Room01's floor is id 2 (Gravel)")

    steps = [(int(f), int(m)) for f, m in re.findall(r"^\s*(\d+)\s+\S+ sound PC_Fs_\S+ .*Material (\d+) ", walk, re.M)]
    assert len(steps) >= 4, steps
    assert all(m == 2 for _, m in steps), steps
    under = {origin[0]: (obj, sound) for origin, obj, sound in rays(walk)}
    # Frames 88 and 144 step on the id-0 floor, frame 116 on a dirt patch
    assert under[88] == ("ToL_SAS1_Room01.obj", 0) and under[144] == ("ToL_SAS1_Room01.obj", 0), under
    assert under[116][1] == 2, under
    assert {f for f, _ in steps} >= {88, 116, 144}, steps
    print("ok  walking east from the state's start every step is Gravel (Material 2), also the ones on the id-0 floor "
          "(frames 88 and 144): the puppet keeps its previous surface when the ray finds none")


if __name__ == "__main__":
    main()
