#!/usr/bin/env python3
"""Ravens Flat's lift after the live window's arrival: the car's navigation survives the loader's slices.

The window (and `ZD_ASYNC_LOADING=1` in the headless mode) loads an area change in slices: the new worlds'
navigation is loaded first, then the level's objects are initialised a few milliseconds at a time, the lift
car's NMOB registering its actor (`nav::zd_NmobModifier::enterWorld`, 0x76C700) when its object's turn comes.
The host's NAV Attach (`PlayerSession::frameRun`) used to run on the first frame after the navigation was
loaded: it drops every actor-bound mesh whose actor isn't registered (`navigation::EditorImplementation::
isValid`), and with the car's two meshes went every link to them. The shaft zombies (`AscShaft_A1_4`, `_5`,
omniscient, spawned on the shaft's floors above the car as the player rides up) had no path to the player:
they ran straight off the ledge with no drop animation, fell on the car, landed, and stood on its roof, which
the headless checks (`nav_moving_lift`, a start in the state itself, no slices) never saw.

Here the player arrives from the Safe House through the sliced loader, rides the lift and the checks are
`nav_moving_lift`'s: the car's meshes are there and rise 24 m, and both shaft zombies play the drop (a 516 to
518 start, a 512 to 514 fall loop) and the landing 515, then ride the roof and take the drop into the car.
"""

import os
from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M08_RavensFlatSASStoRavensFlat"
# The arrival takes about 1,250 frames on an idle machine (the init slices are 5 ms of wall clock each): the
# lift is first called at frame 3,600. The player is put into the car 3,860 frames in, as nav_moving_lift's
# (frame 360 there), the lift called again 3,962 frames in (462 there)
ARGS = ("--wog", "M01M02_SafeHouseRoomSASS", "--start", "-77.5,11.156,57.922,0",
        "--area-change", f"{WOG},7,2",
        "--teleport", "64.34,128.5,54.3,-9,210", "--teleport", "66.84,129.19,55.69,-9,270",
        "--nav-actors", "--input", "3600 .;2 E;360 .;2 E;2060 .", "--zombie", "AscShaft_A1", "--every", "20")

os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"


def main():
    os.environ["ZD_ASYNC_LOADING"] = "1"
    try:
        with tempfile.TemporaryDirectory(prefix="zombi-lift-arrival-") as temporary:
            log = run(Path(temporary) / "arrival", *ARGS)
    finally:
        del os.environ["ZD_ASYNC_LOADING"]
    rows = [(int(frame), int(layer), float(height)) for frame, layer, height in re.findall(
        r"^\s*(\d+)\s+\S+ nav actor 31349 mesh \S+ layer ([06]) kind 1 frame [^,]+,[^,]+,(\S+) project 1 ", log, re.M)]
    assert rows, "the lift car's navigation meshes were discarded by the loader's slices"
    for layer in (0, 6):
        # (the rows printed while the slices still run have the actor's frame at the origin: the NMOB hasn't
        # placed it yet)
        heights = [height for frame, current, height in rows if current == layer and frame > 3700]
        assert heights, f"layer {layer}: no moving mesh after the arrival"
        assert abs(min(heights) + 9.125) < 0.001 and abs(max(heights) - 14.875) < 0.001, (layer, min(heights), max(heights))
    car = {frame: height for frame, layer, height in rows if layer == 0}
    reached = []
    for name in ("4", "5"):
        zombies = [(int(frame), float(height), int(action))
                   for frame, height, action in re.findall(
                       rf"^\s*(\d+)\s+\S+ zombie AI_ZombSpawner_AscShaft_A1_{name}\.obj st 0 at "
                       r"[^,]+,[^,]+,(\S+) .*? act (\d+)", log, re.M)]
        start = [frame for frame, _, action in zombies if action in (516, 517, 518)]
        fall = [frame for frame, _, action in zombies if action in (512, 513, 514)]
        landing = [frame for frame, _, action in zombies if action == 515]
        assert start and fall and landing, f"zombie {name} never played the drop: {[a for _, _, a in zombies][:40]}"
        assert min(start) < min(fall) < min(landing), (name, min(start), min(fall), min(landing))
        # the second drop, from the car's roof into the car: a fall loop that begins after the first landing
        second = [frame for frame in fall if frame > min(landing) + 120]
        # inside the car: the height over the car's origin is its floor's (0.125 m), not the roof's (2.75 m)
        inside = any(frame in car and 0.0 <= height - car[frame] < 0.6 and frame > min(landing) + 300
                     for frame, height, _ in zombies)
        reached.append((name, bool(second), inside))
    assert any(second for _, second, _ in reached), f"no zombie took the drop from the roof into the car: {reached}"
    assert any(inside for _, _, inside in reached), f"no zombie reached the car's floor: {reached}"
    print(f"ok  the sliced loader keeps the lift car's meshes: both layers rise 24 m")  # the row count varies with the slices' load timing: not printed
    print("ok  the shaft zombies drop to the car (start 516 to 518, fall 512 to 514, landing 515), then drop from its roof into it")


if __name__ == "__main__":
    main()
