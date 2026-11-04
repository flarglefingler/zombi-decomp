#!/usr/bin/env python3
"""Check both PC grab counters and which one uses a Virucide dose."""

import re
from pathlib import Path
import tempfile

from check_saves import run


def counter(folder, crawler):
    # A shin hit turns the same shipped roamer into a crawler. Its counter
    # window opens later, after the crawl to the player and the paired entry.
    hit = ("--zpaf", "0x100,150,1,1,2,0.5,1") if crawler else ()
    before_press = 1060 if crawler else 525
    return run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
               "--start", "3.99,5,55.5,-90", "--give-item", "507,1,1", *hit,
               "--input", f"{before_press} .;1 LMB;510 .", "--every", "15",
               "--zombie", "Roaming_00", "--melee", "--drc", "--hud")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-grab-counter-") as temp:
        folder = Path(temp)
        for crawler, prompt in ((False, "USE VIRUCIDE SHOT"), (True, "COUNTER")):
            log = counter(folder / prompt.lower().replace(" ", "-"), crawler)
            assert f'displayActiveText2Event("1", "{prompt}"' in log
            assert re.search(r"zombie .*Roaming_00.* st 1 at", log), "counter did not kill the zombie"
            assert "dead 1 heart" not in log, "counter killed the player"
            assert "quest 0:507/1" in log, "injector fixture did not load"
            assert ("quest 0:507/0" in log) != crawler, "incorrect Virucide dose consumption"
            print(f"ok  {prompt}: player survives and zombie dies. Injector dose {'kept' if crawler else 'used'}.")


if __name__ == "__main__":
    main()
