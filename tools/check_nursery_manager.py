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


if __name__ == "__main__":
    main()
