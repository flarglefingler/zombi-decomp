#!/usr/bin/env python3
"""Uninfected survivor: actual loot drag, area return and saved record retirement."""
from pathlib import Path
import shutil
import tempfile

from check_saves import child, read_save, run, value


def corpse_record(folder):
    player = child(read_save(folder, "ZombiU_data_0", 2), "player")
    zombie = child(player, "lastZombie")
    items = [(value(item, "type"), value(item, "count"))
             for item in child(child(zombie, "inventory"), "items").children]
    return value(child(zombie, "world"), "m_value"), items, value(zombie, "m_IsInfected")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-survivor-corpse-") as scratch:
        folder = Path(scratch)
        seed = folder / "seed"
        death = run(seed, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                    "--start", "-11,-14.278,60.92,180", "--give-item", "532,1,1",
                    "--give-item", "520,1,1", "--give-item", "202,1,1,1",
                    "--paf", "0x200,1000,2", "--paf-count", "1",
                    "--input", "500 .;2 Enter;1500 .", "--flow")
        assert "recorded (not infected: a body)" in death
        assert corpse_record(seed) == (1, [(202, 1)], False)

        looted = folder / "looted"
        shutil.copytree(seed, looted)
        log = run(looted, "--continue", "0", "--teleport", "21,-11,-12.9,60.92,270",
                  "--input", "1260 .;1 . 0,270;90 .;3 E;160 .;5 pointer=0.431,0.522;"
                  "10 LMB pointer=0.431,0.522;10 LMB pointer=0.30,0.48;2 pointer=0.30,0.48;"
                  "60 .;1 Tab;180 .;1300 .",
                  "--area-change", "M02_SupermarketSAS1toSupermarketEXT,5,36",
                  "--area-change", "M01M02_SafeHouseRoomSASS,1,41",
                  "--bed-use", "WP_LD_Trigg_REST,46", "--flow", "--player-zombie",
                  "--loot", "Zombie_Actor", "--inventory", "--every", "120")
        assert "loot inventory looting 1 count 1 entries 202:1/1" in log
        assert "loot inventory looting 1 count 0 entries" in log
        assert "3:202 1/1" in log, "real loot drag did not put the medkit in the backpack"
        assert log.count("player zombie spawned at") == 1, "looted survivor spawned again after returning"
        assert "save: slept at a bed" in log
        assert corpse_record(looted)[:2] == (0, [])
        print("ok  uninfected corpse: real loot drag; no duplicate on area return; bed saves the retired map and inventory")

        continued = run(looted, "--continue", "0", "--input", "600 .", "--flow", "--inventory")
        assert "save: continued slot 0" in continued and "no previous survivor in this map" in continued
        assert "player zombie spawned at" not in continued and "3:202 1/1" in continued
        print("ok  quit/continue: one recovered medkit remains; no former-survivor body is recreated")

        untouched = folder / "untouched"
        shutil.copytree(seed, untouched)
        control = run(untouched, "--continue", "0", "--bed-use", "WP_LD_Trigg_REST,26",
                      "--input", "1800 .", "--flow")
        assert "save: slept at a bed" in control and corpse_record(untouched) == (1, [(202, 1)], False)
        print("ok  untouched corpse: spawning and saving alone retain the death record and its loot")

        damaged = folder / "damaged"
        shutil.copytree(seed, damaged)
        hit = run(damaged, "--continue", "0", "--teleport", "21,-11,-12.9,60.92,270",
                  "--opaf", "Casual_Third_H_M_Reg_TEST.obj,0x101,1,1,23,0",
                  "--bed-use", "WP_LD_Trigg_REST,26", "--input", "1800 .", "--flow", "--melee")
        assert "opaf Casual_Third_H_M_Reg_TEST.obj" in hit and "(not sent)" not in hit
        assert "save: slept at a bed" in hit
        assert corpse_record(damaged)[:2] == (0, []), corpse_record(damaged)
        print("ok  damaging an already-dead survivor retires the record through the DLL's PAF callbacks")


if __name__ == "__main__":
    main()
