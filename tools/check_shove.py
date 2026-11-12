#!/usr/bin/env python3
"""Shove two live Subway zombies after relocating and reversing the player's facing."""

import os
from pathlib import Path
import re
import tempfile

from check_saves import run


def encounter(folder, weapon):
    # Seed 8. The second roamer has to be standing near its spawn when the player is put behind it (5 s): the
    # first-person puppet's base reset (0x10276570, the base puppet's, which its vtable names) gave the arms one
    # more action at the start (38), so the generator is stepped once more (PuppetActions::pick), and with the
    # earlier seed 4 the second roamer wandered up to the ledge at (-2.73,-7.69,56.50) by 5 s, out of the shove's
    # reach (seeds 0 to 3, 5 to 7, 9, 11, 14 and 17 fail too; 8, 10, 12, 13, 15 and 16 pass all four weapons)
    equipped = ("--give", weapon) if weapon else ()
    log = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
              "--start", "3.99,3.3,55.5,270", "--local-second", "8", *equipped,
              "--teleport", "5,-1.756,-10.4,55.5,90",
              "--input", "122 .;5 LMB;253 .;5 LMB;100 .",
              "--every", "10", "--melee", "--zombie", "Roaming")

    # 0x100676F0: the second attack must sweep towards the second zombie, rather than
    # retaining the first encounter's direction. Both targets must receive 0x10065AF0's
    # zero-damage push, then actually enter 0x10260650's hit reaction (behaviour 7).
    pushes = re.findall(r"^\s*\d+\s+([\d.]+) paf to .* type 0x8000 dmg ([\d.]+) "
                        r"imp ([\d.]+).* dir ([-\d.]+),([-\d.]+),([-\d.]+) wt (\d+) ", log, re.M)
    assert any(float(row[0]) < 5 for row in pushes), "first zombie did not receive the shove"
    later = [tuple(map(float, row)) for row in pushes if float(row[0]) > 5]
    assert later, "second zombie ignored the shove after relocation and turn"
    assert all(damage == 0 and impulse == 65 and y > 0.99 and weapon_type == 9
               for _, damage, impulse, x, y, z, weapon_type in later), later
    sweeps = re.findall(r"^\s*\d+\s+([\d.]+) sweep .* dir ([-\d.]+),([-\d.]+),([-\d.]+) ", log, re.M)
    assert any(float(time) > 5 and float(y) > 0.99 for time, x, y, z in sweeps), \
        "second shove swept behind the player"
    for index in ("00", "01"):
        name = rf"LD_Spawner_Scripted_Roaming_{index}\.obj"
        assert re.search(rf"zombie {name} hits 1 last dmg 0\.0000 .* hp 350\.000/350\.0", log), \
            f"Roaming_{index} did not receive exactly one nonlethal shove"
        assert re.search(rf"brain {name} .* beh .*\[07\]", log), \
            f"Roaming_{index} did not stagger"


# The outcome rides on a fixed run of the gamecode's random draws (a shot's spread, which zombie
# spawns, a roamer's timings): the arms' idle variation would draw from it (docs/engine.md).
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"


def main():
    with tempfile.TemporaryDirectory(prefix="zd-shove-check-") as scratch:
        folder = Path(scratch)
        for label, weapon in (("unarmed", None), ("pistol", "WPN_HandGunBrowningMP_Entity"),
                              ("bat", "WPN_BaseballBat_Entity"), ("grenade", "WPN_GrenadeHand_Entity")):
            encounter(folder / label, weapon)
            print(f"ok  {label}: both zombies receive a shove and stagger after moving and turning")


if __name__ == "__main__":
    main()
