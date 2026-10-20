#!/usr/bin/env python3
"""Held flame and loop: equip, put away, re-equip, throw (DLL 1005CDA0 / 100502C0)."""
import re
import tempfile
from pathlib import Path
from check_saves import run, WOG


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-molotov-held-") as temporary:
        log = run(Path(temporary), "--wog", WOG, "--profile", "rebirth", "--give-item", "82,1",
                  "--input", "60 .;1 WheelDown;120 .;1 WheelDown;120 .;1 WheelDown;120 .;45 RMB;2 RMB+LMB;180 .",
                  "--every", "30", "--particles", "MolotovOnFire", "--sound", "--melee",
                  "--sound-watch", "Wea_Def_Molotov_InHand_Fire_Lp.set")
        def particle(frame):
            rows = re.findall(rf"^\s*{frame}\s+\S+ particle (.*)$", log, re.M)
            assert len(rows) == 1, (frame, rows)
            return rows[0]
        def sound(frame, count):
            assert re.search(rf"^\s*{frame}\s+\S+ sound watch .* live {count}$", log, re.M), (frame, count)
        for frame in (180, 390):
            assert "apply 1 render 1 registered 1" in particle(frame), particle(frame)
            assert "rate 7.000 scale 1.000" in particle(frame)
            sound(frame, 1)
        for frame in (270, 600):
            assert "render 0 registered 0" in particle(frame), particle(frame)
            sound(frame, 0)
        assert "shots 1" in log, "Molotov was not thrown"
        print("ok  held Molotov uses authored 7/s flame and one in-hand fire loop")
        print("ok  unequip hides the flame and stops its loop; re-equip restores both")
        print("ok  throw hides the held flame and stops its loop")

        log = run(Path(temporary), "--wog", WOG, "--profile", "rebirth", "--give-item", "82,1",
                  "--drc-level", "2,10", "--input",
                  "60 .;1 WheelDown;180 .;180 c;180 .;1 WheelDown;120 .;1 WheelDown;180 .",
                  "--every", "30", "--particles", "MolotovOnFire", "--drc",
                  "--sound-watch", "Wea_Def_Molotov_InHand_Fire_Lp.set")
        assert "current 18 level 2" in log, "scanner did not open"
        for frame in (180, 540, 840):
            row = particle(frame)
            assert "apply 1 render 1 registered 1" in row, (frame, row)
            assert re.search(r"live [1-9]", row), (frame, row)
            sound(frame, 1)
        assert "render 0 registered 0" in particle(360)
        print("ok  scanner handback and subsequent re-equip restore live flame and one fire loop")


if __name__ == "__main__":
    main()
