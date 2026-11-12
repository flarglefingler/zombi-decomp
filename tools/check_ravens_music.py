#!/usr/bin/env python3
"""Ravens Flat: the nightclub's music is clear in the dance room and muffled outside it.

M08_RavensFlatSASStoRavensFlat, the second apartment's radio (SND_Mus_Rad_NightClub_02, applied by the radio's
switch, here by --obj-apply). Its sound kit is placed by a localizer of mode 4 (mu_LocalizerMode, 0x80B8B0) over the
four speakers of the dance room (SND_Mus_Rad_NightClub_HP1..HP4): from every update of the kit's player (0x6E0240)
the sound is put on the line from the micro to the speakers' weighted mean at the distance of the nearest speaker
(0x6E10C0, 0x6E1CF0), so inside the room it is a few metres away wherever the listener stands. The kit's object stands
at the room's west wall, which is where the engine used to put the sound: 8 to 16 m from the listener, a low-pass of
6 kHz at the room's centre and 1.5 kHz at its east end. Outside the room (the bedroom, the hall) the area's mix
(RavensFlat_SmallRoom_Dry_TeufFilt.smx, a 900 Hz low-pass on bus 14) muffles it, as it always did.
"""

import os
import re
import subprocess
import tempfile
from pathlib import Path

from zombi_app import HEADLESS

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
WOG = "M08_RavensFlatSASStoRavensFlat"
SET = "Mus_Rad_M08_NightClub_FGrably_02.set"
KIT_OBJECT = "SND_Mus_Rad_NightClub_02"

# (name, feet x, y, z, clear): the dance room's floor is at z 14.73; the bedroom east of it (its floor 0.35 m lower)
# and the hall north of it are the Teuf filter's areas
PLACES = [
    ("dance room, west", 110.0, 40.0, 14.8, True),
    ("dance room, centre", 116.5, 41.5, 14.8, True),
    ("dance room, near the speakers", 121.5, 43.0, 14.8, True),
    ("dance room, east end", 122.0, 40.5, 14.8, True),
    ("bedroom", 127.0, 40.0, 14.4, False),
    ("hall", 115.0, 52.0, 14.8, False),
]


def voice(folder, x, y, z):
    """(level in mB, low-pass in Hz) of the radio's voice after it has played for a while at that spot."""
    result = subprocess.run(
        [*HEADLESS, str(DATA), "--wog", WOG, "--start", f"{x},{y},{z},0", "--obj-apply", f"{KIT_OBJECT},1,0.5",
         "--input", "150 .", "--every", "150", "--sound", "--sound-sources", "--sound-watch", SET],
        cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
        text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    rows = re.findall(r"sound watched voice \S+: \S+ (-?\d+) mB bus \d+:-?\d+ user -?\d+ low-pass (\d+) Hz",
                      result.stdout)
    assert rows, f"the radio never played at {x},{y},{z}"
    level, cutoff = rows[-1]
    return int(level), int(cutoff)


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-ravens-music-") as temporary:
        results = {}
        for name, x, y, z, clear in PLACES:
            level, cutoff = voice(Path(temporary) / name.replace(" ", "_").replace(",", ""), x, y, z)
            results[name] = (level, cutoff)
            print(f"{name}: {level} mB, low-pass {cutoff} Hz")
            if clear:
                assert cutoff > 10000, (name, level, cutoff)
            else:
                assert cutoff <= 900, (name, level, cutoff)
    print("ok  ravens flat music: clear everywhere in the dance room, 900 Hz outside it")


if __name__ == "__main__":
    main()
