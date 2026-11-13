#!/usr/bin/env python3
"""The wet weapon follows the weapon in use (docs/gameplay/weather.md 2, Wetness end to end).

The DLL's weapon switch dries the weapon it puts away while the actor's wet flag is set (the take-out
0x100E6170 and the lowering 0x100E62B0 call 0x100E1EF0(0)) and wets the one it equips (0x100E5E00 calls
0x100E1EF0(1)), so a weapon is never wet in the holster. Without that a bat that was in the hands when
it rained stayed wet when the pistol was taken out, and was still wet and spawning the rain's
particles when it was drawn again below the Front Gates manhole, where it doesn't rain.

A run in Front Gates (the SAS shelter's state, which streams the underground): the bat in hand, heavy
rain from 3 s with the player put outside at 2 s; the pistol taken out at 10 s; the player teleported
into the tunnels at 18 s and 22 s (the streamed Underground states, covered by 24 s); the bat taken
out again at 35 s. `--weather` prints the active rain layers of the first-person arms and of the
weapon in hand (`weather fps rain layers arms n/m weapon n/m`) and `--melee` the weapon's name.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, HEADLESS, ZOMBI


BAT, PISTOL = "WPN_BaseballBat_Entity.obj", "WPN_HandGunBrowningMP_Entity.obj"


def rows(output):
    """(frame, weapon, arms active, weapon layers active, weapon layers) at each --every row."""
    result, weapon = {}, None
    for line in output.splitlines():
        if match := re.search(r"melee .* weapon (\S+) st ", line):
            weapon = match[1]
        elif match := re.match(r"\s*(\d+)\s+[\d.]+ weather fps rain layers arms (\d+)/(\d+) weapon (\d+)/(\d+)", line):
            result[int(match[1])] = (weapon, int(match[2]), int(match[4]), int(match[5]))
    return result


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-weather-weapon-") as temp:
        folder = Path(temp)
        run = subprocess.run(
            [*HEADLESS, str(DATA), "--wog", "M04M05_FrontGatesSASshelter", "--profile", "rebirth",
             "--weather-set", "2,3", "--weather", "--melee", "--flow",
             "--teleport", "2,10,20,0,180",
             "--teleport", "18,-35.3,18.7,0,180",
             "--teleport", "22,-65.55,29.35,-5.06,180",
             "--input", "600 .;1 WheelDown;1500 .;1 WheelUp;1100 .", "--every", "120"],
            env={**os.environ, "ZD_SAVE_DIR": str(folder / "saves"), "ZD_CONFIG_DIR": str(folder / "config")},
            text=True, errors="replace", capture_output=True, check=True)
    seen = rows(run.stdout)
    for frame in (240, 360, 480, 600):  # the bat outside in heavy rain
        weapon, arms, wet, total = seen[frame]
        assert weapon == BAT and arms > 0 and wet > 0, (frame, seen[frame])
    for frame in (840, 960, 1080, 1200, 1320):  # the pistol taken out in the rain is wet
        weapon, arms, wet, total = seen[frame]
        assert weapon == PISTOL and arms > 0 and wet > 0, (frame, seen[frame])
    for frame in (1440, 1560, 1800, 2040):  # underground (covered): the pistol dry
        weapon, arms, wet, total = seen[frame]
        assert weapon == PISTOL and arms == 0 and wet == 0 and total > 0, (frame, seen[frame])
    for frame in (2280, 2400, 2640, 3000):  # the bat drawn again underground: dry, the wet it had gone
        weapon, arms, wet, total = seen[frame]
        assert weapon == BAT and arms == 0 and wet == 0 and total > 0, (frame, seen[frame])
    print("ok  rain: a weapon taken out in the rain is wet, the one put away dry, none wet underground")


if __name__ == "__main__":
    main()
