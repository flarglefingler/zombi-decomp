#!/usr/bin/env python3
"""Real crossbow impact and loot drag; hanging corpse's head-hit rope cleanup."""
import os
from pathlib import Path
import re
import tempfile

from check_saves import run
from check_crossbow_head import found_headshot, settled


# The outcome rides on a fixed run of the gamecode's random draws (a shot's spread, which zombie
# spawns, a roamer's timings): the arms' idle variation would draw from it (docs/engine.md).
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"


def main():
    with tempfile.TemporaryDirectory(prefix="zd-corpse-attachments-") as scratch:
        folder = Path(scratch)
        # The player is put 1.84 m on from where the head comes to rest and 0.27 m aside, which allows the drag (the point
        # (4.17,2.18) when the head rested at (3.9048,0.3405)). The rest is the headshot's outcome and moves with the run's
        # draws (3.27,1.98 before 2026-11-11, 4.04,0.76 after the first-person puppet's base reset, 4.17,2.18, and
        # 6.01,4.63 since the survivor puppet's draws moved with SetupPuppets' order, 2026-11-14): the seed is the
        # crossbow check's (the first whose shot is a lethal headshot, tools/check_crossbow_head.py) and the head is that
        # run's settled arrow
        seed, probe_log, _ = found_headshot(folder / "probe")
        head = [float(v) for v in settled(probe_log).split(",")]
        stand = f"{head[0] + 0.27:.2f},{head[1] + 1.84:.2f},55.46"
        log = run(folder / "bolt", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                  "--start", "3.99,6.3,55.5,270", "--local-second", str(seed),
                  "--give", "WPN_Crossbow_Entity,1,9", "--give-item", "520,1,1",
                  "--give-item", "532,1,2", "--teleport", f"3.8,{stand},270",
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

        # The hanged corpse's body is the draw of its spawner (Casual_Third_Z_M_Reg_TEST.obj until 2026-11-14,
        # Casual_Third_Z_F_Reg($38D).obj after the survivor puppet's draws moved), and --opaf names its target by object
        # name: a first run, without the cut, finds it
        found = re.search(r"attachments (\S+) bolts \d+ live \d+ rendered \d+ loot \d+ hanging 1",
                          run(folder / "rope_probe", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                              "--start", "-38.4,-28.2,63.95,180", "--corpse-attachments", "--input", "30 .",
                              "--every", "30"))
        assert found, "the hanged corpse's body wasn't found"
        rope = run(folder / "rope", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                   "--start", "-38.4,-28.2,63.95,180", "--corpse-attachments",
                   "--opaf", f"{found.group(1)},0x100032,1000,2,5,6",
                   "--input", "420 .", "--every", "30", "--gore")
        rows = [line for line in rope.splitlines() if "attachments " in line and "hanging 1" in line]
        assert rows and rows[0].endswith("rope 1") and rows[-1].endswith("rope 0"), rows
        assert re.search(r"gore .*cut.*07C159A2", rope, re.I), "head cut did not execute"
        print("ok  hanging corpse: head cut disables the constraint, hides the rope and clears its neck follower")


if __name__ == "__main__":
    main()
