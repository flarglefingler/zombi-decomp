#!/usr/bin/env python3
"""M10's moving spotlight and lens-flare hierarchy, through the shipped approach script."""

import math
from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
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
