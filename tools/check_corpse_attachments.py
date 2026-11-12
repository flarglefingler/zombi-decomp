#!/usr/bin/env python3
"""Real crossbow impact and loot drag; hanging corpse's head-hit rope cleanup."""
import os
from pathlib import Path
import re
import tempfile

from check_saves import run


# The outcome rides on a fixed run of the gamecode's random draws (a shot's spread, which zombie
# spawns, a roamer's timings): the arms' idle variation would draw from it (docs/engine.md).
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"


def main():
    with tempfile.TemporaryDirectory(prefix="zd-corpse-attachments-") as scratch:
        folder = Path(scratch)
        # The player is put 1.4 m from where the corpse settles (3.27,1.98 before 2026-11-11, 4.04,0.76 since the
        # first-person puppet's base reset shifted the shot's draws by one: tools/check_crossbow_head.py)
        log = run(folder / "bolt", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                  "--start", "3.99,6.3,55.5,270", "--local-second", "0",
                  "--give", "WPN_Crossbow_Entity,1,9", "--give-item", "520,1,1",
                  "--give-item", "532,1,2", "--teleport", "3.8,4.17,2.18,55.46,270",
                  "--input", "60 .;14 RMB 0,1;26 RMB;2 RMB+LMB;130 .;1 . 0,90;90 .;3 E;260 .;"
                  "5 pointer=0.431,0.522;10 LMB pointer=0.431,0.522;10 LMB pointer=0.30,0.48;"
                  "2 pointer=0.30,0.48;120 .", "--corpse-attachments", "--loot", "Zombie_Actor",
                  "--melee", "--every", "10")
        assert "bullet impact Projectile_Arrow.obj" in log
        rows = [line for line in log.splitlines() if "attachments " in line and "bolts 1" in line]
        assert rows and "live 1 rendered 1 loot 1" in rows[0], rows[:1]
        assert "live 0 rendered 0 loot 0" in rows[-1], rows[-1:]
        assert "loot inventory looting 1 count 1 entries 104:1/8" in log
        assert "loot inventory looting 1 count 0 entries" in log[log.index("104:1/8"):]
        print("ok  crossbow: real impact retained; corpse follows its bolt; backpack drag destroys the visual and removes the round")

        rope = run(folder / "rope", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                   "--start", "-38.4,-28.2,63.95,180", "--corpse-attachments",
                   "--opaf", "Casual_Third_Z_M_Reg_TEST.obj,0x100032,1000,2,5,6",
                   "--input", "420 .", "--every", "30", "--gore")
        rows = [line for line in rope.splitlines() if "attachments " in line and "hanging 1" in line]
        assert rows and rows[0].endswith("rope 1") and rows[-1].endswith("rope 0"), rows
        assert re.search(r"gore .*cut.*07C159A2", rope, re.I), "head cut did not execute"
        print("ok  hanging corpse: head cut disables the constraint, hides the rope and clears its neck follower")


if __name__ == "__main__":
    main()
