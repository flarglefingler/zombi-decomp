#!/usr/bin/env python3
"""Ravens Flat's authored lift: moving projections/paths, shaft drops and area return."""

import os
from pathlib import Path
import re
import tempfile

from check_saves import run


WOG = "M08_RavensFlatSASStoRavensFlat"
ARGS = ("--wog", WOG, "--start", "128.152,52.45,-9,90",
        "--teleport", "6,128.5,54.3,-9,210", "--teleport", "8.5,129.19,55.69,-9,270",
        "--nav-actors")


def projections(log):
    rows = [(int(frame), int(layer), float(height), int(hit), float(projected))
            for frame, layer, height, hit, projected in re.findall(
                r"^\s*(\d+)\s+\S+ nav actor 31349 mesh \S+ layer ([06]) kind 1 frame "
                r"[^,]+,[^,]+,(\S+) project ([01]) at [^,]+,[^,]+,(\S+)", log, re.M)]
    assert rows, "both actor-bound navmeshes were discarded"
    for _, layer, height, hit, projected in rows:
        assert hit == 1, "moving triangle projection failed"
        assert abs(projected - height - (0.2 if layer == 0 else 0.3)) < 0.0003, rows
    paths = re.findall(r"nav actor path 31349 result (\d+) point [01] at [^,]+,[^,]+,(\S+) "
                       r"up 0.0000,0.0000,1.0000 noactor ([01])", log)
    assert len(paths) == 2 * len(rows), "missing moving ABI path points"
    for i, (_, _, _, _, projected) in enumerate(rows):
        for result, height, noactor in paths[2 * i:2 * i + 2]:
            assert result == "0" and noactor == "0" and abs(float(height) - projected) < 0.0003, paths
    return rows


# The outcome rides on a fixed run of the gamecode's random draws (a shot's spread, which zombie
# spawns, a roamer's timings): the arms' idle variation would draw from it (docs/engine.md).
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-moving-nav-") as temporary:
        folder = Path(temporary)
        log = run(folder / "lift", *ARGS, "--input", "100 .;2 E;360 .;2 E;2060 .",
                  "--zombie", "AscShaft_A1", "--every", "20")  # under the shortest fall loop (59 frames)
        rows = projections(log)
        for layer in (0, 6):
            heights = [height for _, current, height, _, _ in rows if current == layer]
            assert abs(min(heights) + 9.125) < 0.001 and abs(max(heights) - 14.875) < 0.001, heights
        for name in ("4", "5"):
            zombies = [(int(frame), float(height), int(action))
                       for frame, height, action in re.findall(
                           rf"^\s*(\d+)\s+\S+ zombie AI_ZombSpawner_AscShaft_A1_{name}\.obj st 0 at "
                           r"[^,]+,[^,]+,(\S+) .*? act (\d+)", log, re.M)]
            # The drop plays one of the kit's three variants (a 516, 517 or 518 start, then the fall loop 512, 513 or
            # 514: the draw rides on the gamecode's random stream, which a landing's stop timer
            # (signal list 1003, rabbids/puppet/puppet_signals.cpp) also takes from), then the landing. Until the
            # survivor puppet's draws moved (2026-11-14) the runs drew 516/512 and 518/514 only, and this check listed
            # those two loops; tools/check_lift_arrival.py always took all three.
            fall = [frame for frame, _, action in zombies if action in (512, 513, 514)]
            landing = [frame for frame, _, action in zombies if action == 515]
            assert fall and landing and min(fall) < min(landing), zombies
            # A zombie that grounds on the car (its COB has the modifier flag 0x20000) becomes the car
            # object's child and rides it: to floor 15 (15.0) inside the car, or, one that came to
            # rest on the car's top frame, to the car's top (17.63)
            assert any(frame >= 2220 and height > 14.99 for frame, height, _ in zombies), zombies
        print("ok  lift actor 31349: layers 0/6, projections and ABI paths rise 24 metres")
        print("ok  shaft zombies play the drop (512 to 514) and landing 515, then ride the lift to floor 15 or the car's top")

        returned = run(folder / "return", *ARGS, "--input", "100 .;2 E;360 .;2 E;2356 .",
                       "--area-change", "M01M02_SafeHouseRoomSASS,1,34",
                       "--area-change", f"{WOG},7,38", "--every", "120")
        changes = re.findall(r"^\s*\d+\s+\S+ area change \S+ map \d+: (.*)$", returned, re.M)
        assert changes == ["done", "done"], changes
        assert "Actor already registered" not in returned, "old NMOB survived unloading"
        rows = projections(returned)
        assert not any(2160 <= frame <= 2280 for frame, *_ in rows), "actor survived in the Safe House"
        assert {layer for frame, layer, *_ in rows if frame >= 2400} == {0, 6}, "return lost moving meshes"
        print("ok  area exit removes the navigation actor; return registers both moving meshes again")


if __name__ == "__main__":
    main()
