#!/usr/bin/env python3
"""M10's moving spotlight and lens-flare hierarchy, through the shipped approach script."""

import math
from pathlib import Path
import re
import tempfile

from check_saves import run


# Mission_Helico_Script's M10 branch (E42008F6): SCR_Helico_SetTarget's waypoints in order, the bits it waits on
# (LD_ZDE_Helico_Start from the catacombs exit's SEQ_Zombie_Traitor, Landing, BeforeTour, GoTour and End from
# SEQ_HelicoCheckpoint, WP_Helico_12 and 14 from M10_Evac's Spawn_Evac_Tower) set at 3 s as those sequencers would, and
# SCR_Helico_PosSet(WP_Helico_10) between the approach's WP_Helico_09 and the tour
M10_BITS = ("LD_ZDE_Helico_Start", "LD_ZDE_Helico_Landing", "LD_ZDE_BeforeTour", "LD_ZDE_Helico_GoTour",
            "LD_ZDE_Helico_End", "WP_Helico_12", "WP_Helico_14")
M10_ROUTE = ("WP_Helico_00a", "WP_Helico_01", "WP_Helico_02", "WP_Helico_02b", "WP_Helico_02c", "WP_Helico_03",
             "WP_Helico_09", "WP_Helico_10", "WP_Helico_10a", "WP_Helico_11", "WP_Helico_12", "WP_Helico_13",
             "WP_Helico_14")
REACH = 5.0  # SCR_Helico_ReachTarget's distance (Helico_LIB.efl); the aircraft is sampled every 15 frames


def tracks(log, prefix):
    out = {}
    pattern = (rf"^\s*(\d+)\s+[\d.]+ object-state ({prefix}\S*)\.obj copy \d+ applied (\d) rendered (\d) "
               r"at ([-\d.]+),([-\d.]+),([-\d.]+)")
    for found in re.finditer(pattern, log, re.M):
        out.setdefault(found[2], []).append((int(found[1]), int(found[3]), int(found[4]),
                                              tuple(float(found[i]) for i in (5, 6, 7))))
    return out


def check_route():
    """The M10 flight: hidden until LD_ZDE_Helico_Start, shown with its rotor kit at WP_Helico_00 (not at its parked
    placement, the landing's), then through every waypoint Mission_Helico_Script targets, in order, to WP_Helico_14."""
    bits = [arg for name in M10_BITS for arg in ("--custom-bits", f"{name},1,0,3")]
    with tempfile.TemporaryDirectory(prefix="zombi-helicopter-route-") as temporary:
        log = run(Path(temporary), "--wog", "M10_TowerCastleInteriortoTowerEXT", "--start", "-238.28,-49.87,-20,90",
                  "--mission", "activate,10,8,0", *bits, "--input", "3000 .", "--object-state", "Helico",
                  "--sound-sources", "--every", "15")
    helico = tracks(log, "Helico")["Helico"]
    waypoints = tracks(log, "WP_Helico_")
    hidden = [(a, r) for frame, a, r, _ in helico if 30 <= frame < 180]
    assert hidden and all(state == (0, 0) for state in hidden), "the helicopter showed before LD_ZDE_Helico_Start"
    first_on = min(frame for frame, a, r, _ in helico if frame >= 180 and a and r)
    assert first_on - 180 <= 30, f"the helicopter showed {first_on - 180} frames after the bit"
    kit = [int(m[1]) for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ ambient source kit Helico\.obj GPE_Helicopter_Lp\.set", log, re.M)]
    started = min(frame for frame in kit if frame >= 170)
    assert started <= first_on, f"the rotor kit started at frame {started}, after the aircraft showed ({first_on})"
    at_first = next(p for frame, a, r, p in helico if frame == first_on)
    assert math.dist(at_first, waypoints["WP_Helico_00"][0][3]) < 12, f"showed at {at_first}, not at WP_Helico_00"
    frame_of = first_on
    for name in M10_ROUTE:
        node = waypoints[name][0][3]
        hit = next((frame for frame, a, r, p in helico if frame >= frame_of and math.dist(p, node) < REACH + 4), None)
        assert hit is not None, f"the helicopter never came within {REACH + 4} m of {name} {node} after frame {frame_of}"
        frame_of = hit
    return first_on, frame_of - first_on


def main():
    first_on, flown = check_route()
    print(f"ok  M10 helicopter: hidden until LD_ZDE_Helico_Start, shown with its rotor kit at frame {first_on} at WP_Helico_00, "
          f"flown through {len(M10_ROUTE)} waypoints in order in {flown} frames")
    with tempfile.TemporaryDirectory(prefix="zombi-helicopter-") as temporary:
        log = run(Path(temporary), "--wog", "M10_TowerCastleInteriortoTowerEXT",
                  "--start", "-238.28,-49.87,-20,90", "--mission", "activate,10,8,0",
                  "--teleport", "2,-220,-59,-16.8,90", "--zpaf", "0x100,5000,1,6,2.25,0.2,25",
                  "--input", "540 .", "--placement", ".obj", "--lights", "--every", "60")
    placed = {}
    lights = {}
    frame = 0
    for line in log.splitlines():
        tick = re.match(r"\s*(\d+)\s+\d+\.\d+ ", line)
        if tick:
            frame = int(tick[1])
        match = re.search(r"placement (\S+) \(([0-9A-F]{8})\) at ([-\d.]+),([-\d.]+),([-\d.]+)", line)
        if match:
            placed[frame, int(match[2], 16)] = tuple(float(match[i]) for i in (3, 4, 5))
        match = re.search(r"light 11000581 Spot_Helico.obj multiplier \S+ at ([-\d.]+),([-\d.]+),([-\d.]+)", line)
        if match:
            lights.setdefault(frame, []).append(tuple(float(match[i]) for i in (1, 2, 3)))
    for frame in (300, 360, 420, 480, 540):
        spot = placed[frame, 0x11000581]
        flare = placed[frame, 0xE4200E34]
        assert abs(math.dist(spot, flare) - 0.10056) < 0.001, (frame, spot, flare)
        assert len(lights[frame]) == 2, (frame, lights.get(frame))
        assert all(math.dist(light, spot) < 0.002 for light in lights[frame]), (frame, lights[frame], spot)
    assert math.dist(placed[300, 0xE4200E34], placed[540, 0xE4200E34]) > 20
    print("ok  M10 spotlight's two live lights follow its moving hierarchy matrix")
    print("ok  flare stays at its authored 0.10056 m offset while moving over 20 m with the aircraft")


if __name__ == "__main__":
    main()
