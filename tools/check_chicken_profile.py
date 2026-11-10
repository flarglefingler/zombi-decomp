#!/usr/bin/env python3
"""A Chicken profile's difficulty persists through save and continue (docs/gameplay/flow/saves.md 3).

The save manager's profile holds `easyMode` ("Chicken", Profile +5) and `survivorMode`; the game flow's
bytes the zombies' health reads (`BunnyActor 0x100994A0`: x m_Health_EasyCoef in Easy) are those. A
Chicken game sleeps at a bed, its profile and summary carry the flag, and a continue restores it; a
Normal game's never does. Isolated save folders; the headless mode's --easy is the front end's Chicken
choice (0x101BE870) as a test switch.
"""

from pathlib import Path
import re
import tempfile

from check_saves import WOG, read_save, run, value

BED = ("--wog", WOG, "--start", "-77.5,11.156,57.922,0", "--profile", "rebirth",
       "--input", "90 .;2 E;64 .;20 . 0,26;30 .;40 E;420 .",
       "--teleport", "2.6,12.23,-12.30,55.5,0", "--teleport", "4.5,-83.3,-6.8,57.913,-90",
       "--bed-use", "WP_LD_Trigg_REST,5", "--flow")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-chicken-") as tmp:
        normal, chicken = Path(tmp) / "normal", Path(tmp) / "chicken"
        normal.mkdir()
        chicken.mkdir()
        log = run(normal, *BED)
        assert "save: slept at a bed" in log and "save: difficulty" not in log
        assert not value(read_save(normal, "ZombiU_data_0", 2), "easyMode")
        assert not value(read_save(normal, "ZombiU_info_0", 2), "easyMode")
        resumed = run(normal, "--continue", "0", "--start", "12.23,-12.30,55.5,0", "--input", "60 .")
        assert "save: continued slot 0" in resumed and "save: difficulty" not in resumed

        log = run(chicken, *BED, "--easy")
        assert "save: difficulty Chicken (easyMode)" in log, "the Chicken choice didn't reach the profile"
        assert "save: slept at a bed" in log
        assert value(read_save(chicken, "ZombiU_data_0", 2), "easyMode"), "the profile lost easyMode"
        assert value(read_save(chicken, "ZombiU_info_0", 2), "easyMode"), "the summary lost easyMode"
        assert not value(read_save(chicken, "ZombiU_data_0", 2), "survivorMode")
        resumed = run(chicken, "--continue", "0", "--start", "12.23,-12.30,55.5,0", "--input", "60 .")
        assert "save: continued slot 0" in resumed
        assert "save: difficulty Chicken (easyMode)" in resumed, "the continue didn't restore the difficulty"
        # The zombies' health: 350 in Normal, x m_Health_EasyCoef (0.5) in Chicken
        hp = {}
        for name, extra in (("normal", ()), ("chicken", ("--easy",))):
            folder = Path(tmp) / ("hp_" + name)
            folder.mkdir()
            out = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "7,-7,55.5,-90",
                      "--input", "120 .", "--every", "60", "--zombie", "Roaming_00", *extra)
            hp[name] = set(re.findall(r"zombie LD_Spawner_Scripted_Roaming_00.obj st 0 at .*? hp (\S+)", out))
        assert hp == {"normal": {"350.0"}, "chicken": {"175.0"}}, hp
    print("ok  a Chicken game's zombies have 175 health, a Normal game's 350")
    print("ok  a Chicken game's profile and summary carry easyMode after its bed save; a Normal game's don't")
    print("ok  continuing the Chicken slot restores the difficulty (the save manager's casual flag)")


if __name__ == "__main__":
    main()
