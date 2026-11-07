#!/usr/bin/env python3
"""The shipped Nursery manager's corpse search and scare, with isolated saves/config."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zd-nursery-manager-") as scratch:
        log = run(Path(scratch), "--wog", "M12_NurserySAS1toNursery",
                  "--start", "38.714,178.232,-20.097,176",
                  "--zplace", "Nursery_,3000,3000,0,0",
                  "--zplace", "Nurse.obj,37.2,178.3,-20.097,0", "--zapply", "Nurse.obj",
                  "--zpaf", "0x100032,10000,6,6,0.2,0.1,1", "--drc-level", "4,10",
                  "--input", "420 .;2 E;230 .;260 c;180 .", "--every", "15",
                  "--anim", "--scanner", "--zombie", "Nurse.obj", "--interact", "--melee", "--sound", "--view")
        assert 'interact prompt "LOOT"' in log
        assert re.search(r"zombie SPW_Zombie_Nurse\.obj act 584 .*beh \[02\]", log), "BOUH did not start"
        assert "Zmb_Nrs_N1_Vox_Booh_Scream_Expire_Tv.set" in log, "scare sound did not play"
        assert re.search(r"zombie SPW_Zombie_Nurse\.obj act -1 .*brain 0xFFFFFFFF", log), "death never finished"
        assert "scanner opened" in log and "scanner closed" in log, "scanner could not reopen after the scare"
        assert not re.search(r"melee hp .* dead 1 ", log), "player died during the fixture"
        assert re.search(r"interact prompt .*beh \[3C 12\]", log), "movement did not return"
        print("ok  Nursery manager: search plays BOUH 584 and its scream, finishes death, releases the camera and scanner")

        scanned = run(Path(scratch) / "scanner", "--wog", "M12_NurserySAS1toNursery",
                      "--start", "38.714,178.232,-20.097,194",
                      "--zplace", "Nursery_,3000,3000,0,0",
                      "--zplace", "Nurse.obj,37.2,178.3,-20.097,0", "--zapply", "Nurse.obj",
                      "--zpaf", "0x100032,10000,6,6,0.2,0.1,1", "--drc-level", "4,10",
                      "--input", "420 .;1 . 0,270;300 c+LMB;180 .", "--every", "15",
                      "--anim", "--scanner", "--zombie", "Nurse.obj", "--melee", "--sound")
        assert "scanner focus Zombie_Actor.obj" in scanned, "fixture missed the corpse"
        assert re.search(r"zombie SPW_Zombie_Nurse\.obj act 584 .*beh \[02\]", scanned)
        assert "Zmb_Nrs_N1_Vox_Booh_Scream_Expire_Tv.set" in scanned
        assert re.search(r"zombie SPW_Zombie_Nurse\.obj act -1 .*brain 0xFFFFFFFF", scanned)
        assert "anim act 353 " in scanned and "1A201643:" in scanned, "first-person Scanner_Scary did not play"
        assert "scanner closed" in scanned and not re.search(r"melee hp .* dead 1 ", scanned)
        # 0x10273DD0 reads a global bone frame. During action 353 the camera
        # must stay in the lab with the corpse, rather than near world origin.
        rows = re.findall(r"^\s*(\d+)\s+[\d.]+\s+14\s+2\s+[\d.]+\s+"
                          r"[-\d.]+\s+[-\d.]+\s+[-\d.]+\s+"
                          r"([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)", scanned, re.M)
        scare_views = [(float(x), float(y), float(z)) for frame, x, y, z in rows if 480 <= int(frame) <= 600]
        assert scare_views and all(30 < x < 45 and 170 < y < 185 and -22 < z < -15
                                   for x, y, z in scare_views), scare_views
        print("ok  Nursery manager: scanner starts BOUH, its world-space camera stays in the lab, and control returns")

        fight = run(Path(scratch) / "senses", "--wog", "M12_NurserySAS1toNursery",
                    "--start", "38.714,178.232,-20.097,176",
                    "--zplace", "Nursery_,3000,3000,0,0",
                    "--zplace", "Nurse.obj,37.2,178.3,-20.097,0", "--zapply", "Nurse.obj",
                    "--input", "360 .", "--every", "60", "--zombie", "Nurse.obj", "--melee")
        assert re.search(r"brain SPW_Zombie_Nurse\.obj .*tgt PC_Actor\.obj .*det 0x100", fight)
        assert re.search(r"melee hp (?:70|50)\.000/100\.0 dead 0", fight), "manager never attacked"
        print("ok  Nursery manager: without a forced hit or omniscience, detects the nearby player and deals damage")


if __name__ == "__main__":
    main()
