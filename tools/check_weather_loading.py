#!/usr/bin/env python3
"""Rain kit lifetime from an indoor start through Front Gates streaming."""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, HEADLESS, ZOMBI


def main():
    with tempfile.TemporaryDirectory(prefix="zd-weather-loading-") as temp:
        folder = Path(temp)
        run = subprocess.run(
            [*HEADLESS, str(DATA), "--wog", "M04M05_FrontGatesSASshelter",
             "--give", "WPN_HandGunBrowningMP_Entity,13,30",
             "--weather-set", "2,1", "--weather", "--flow",
             "--teleport", "2,10,20,0,180",
             "--teleport", "18,-35.3,18.7,0,180",
             "--teleport", "22,-65.55,29.35,-5.06,180",
             "--input", "1800 .", "--every", "120"],
            env={**os.environ, "ZD_SAVE_DIR": str(folder / "saves"),
                 "ZD_CONFIG_DIR": str(folder / "config")},
            text=True, capture_output=True, check=True)
        weather = {}
        wet = {}
        for line in run.stdout.splitlines():
            if match := re.match(r"\s*(\d+)\s+[\d.]+ weather present .*", line):
                weather[int(match[1])] = line
            if match := re.match(
                    r"\s*(\d+)\s+[\d.]+ weather fps rain layers arms (\d+)/(\d+) weapon (\d+)/(\d+)", line):
                wet[int(match[1])] = tuple(map(int, match.groups()[1:]))
        serials = {int(re.search(r" cam (\d+)/", line)[1]) for line in weather.values()}
        assert len(serials) == 1 and 0 not in serials, serials
        for frame in (600, 960, 1200):
            row = weather[frame]
            assert "target 2" in row and "covered 0" in row, row
            assert re.search(r" cam \d+/1/4/3 ", row), row
            assert wet[frame][0] > 0 and wet[frame][2] > 0, wet[frame]
        for frame in (1440, 1800):
            row = weather[frame]
            assert "target 2" in row and "covered 1" in row, row
            arms, arms_total, weapon, weapon_total = wet[frame]
            assert arms == weapon == 0 and arms_total > 0 and weapon_total > 0, wet[frame]
        assert re.search(r" cam \d+/0/0/3 .* lens 0$", weather[1800]), weather[1800]
        for world in ("M04M05_FrontGatestoFrontUnderground", "M04M05_FrontUndergroundtoFrontGates"):
            assert f"loading {world}.wog loaded" in run.stdout, world
        assert "area change" not in run.stdout
        swamp = subprocess.run(
            [*HEADLESS, str(DATA), "--wog", "M04M05_FrontSwampSASS",
             "--weather-set", "2,0", "--weather", "--flow",
             "--teleport", "2,-86.38,-66.91,-0.35,0",
             "--teleport", "6,10,20,0,180",
             "--input", "900 .", "--every", "180"],
            env={**os.environ, "ZD_SAVE_DIR": str(folder / "swamp-saves"),
                 "ZD_CONFIG_DIR": str(folder / "config")},
            text=True, capture_output=True, check=True)
        assert "loading M04M05_FrontSwamptoFrontGates.wog loaded" in swamp.stdout
        swamp_rows = [line for line in swamp.stdout.splitlines() if "weather present" in line]
        swamp_serials = {int(re.search(r" cam (\d+)/", line)[1]) for line in swamp_rows}
        assert len(swamp_serials) == 1 and 0 not in swamp_serials, swamp_serials
        assert "covered 0" in swamp_rows[-1]
        assert re.search(r" cam \d+/1/4/3 .* lens 10$", swamp_rows[-1]), swamp_rows[-1]
    print("ok  rain: shelter start owns a live cone retained through two underground streaming commits")
    print("ok  rain: exposed cone and FPS wet layers activate; underground arms/weapon dry while weather stays heavy")
    print("ok  rain: Swamp shelter to Front Gates retains the live cone and activates its four layers")


if __name__ == "__main__":
    main()
