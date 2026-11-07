#!/usr/bin/env python3
"""Player fatal-fall bookkeeping without the death screen; isolated saves/config."""

from pathlib import Path
import re
import tempfile

from check_death import character
from check_saves import child, read_save, run, value


def main():
    with tempfile.TemporaryDirectory(prefix="zd-fatal-fall-") as temporary:
        folder = Path(temporary)
        log = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                  "--start", "10000,10000,60,0", "--input", "300 .", "--every", "15",
                  "--flow", "--anim", "--melee")
        assert "anim act 10 " in log, "fatal-fall action did not play"
        assert "rebirth: player state replaced from the universe's template" in log
        assert log.count("save: snapshot in memory") == 1, "fallback recorded the death more than once"
        assert "flow event 0x15 posted" not in log and "flow enter 0x1b" not in log, "normal death screen started"
        assert re.search(r"melee hp 100\.0.* dead 0 ", log), "fallback changed live actor health"
        profile = child(read_save(folder, "ZombiU_data_0", 2), "player")
        assert value(child(profile, "stats"), "deaths") == 1
        assert character(child(child(profile, "state"), "character")) == (12, 2, 19)
        assert not value(child(profile, "lastZombie"), "m_IsInfected"), "fall recorded an infected survivor"
        print("ok  fatal fall: action 10, one death/new survivor saved, no death-screen event or health write")

        continued = run(folder, "--continue", "0", "--input", "600 .", "--flow", "--inventory")
        assert "save: continued slot 0" in continued
        assert "0:503 99/99 1:6 -1/-1 2:1 6/13" in continued
        print("ok  quit/continue after falling loads the next survivor's rebirth equipment")

        safe = run(folder / "control", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                   "--start", "3.99,9,57.5,270", "--input", "180 .", "--flow")
        assert "save: snapshot in memory" not in safe, "short drop incorrectly ended the life"
        print("ok  a short landing does not enter the fatal-fall fallback")


if __name__ == "__main__":
    main()
