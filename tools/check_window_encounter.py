#!/usr/bin/env python3
"""M11's authored window jump, landing pause, then pursuit."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-window-encounter-") as temporary:
        log = run(Path(temporary), "--wog", "M11_GasStationSAS2toGasStation",
                  "--start", "-100.909,102.564,0.240,1.5", "--input", "60 .;300 w;240 .",
                  "--zombie", "SPW_Zombie_Window", "--every", "20")
    rows = [(int(frame), float(height), int(action), float(health))
            for frame, height, action, health in re.findall(
                r"^\s*(\d+)\s+\S+ zombie SPW_Zombie_Window\(\$AFD\).obj st 0 at "
                r"[^,]+,[^,]+,(\S+) .*? act (\d+) .*? hp (\S+)", log, re.M)]
    assert any(action == 624 and height > 4 for _, height, action, _ in rows), rows
    assert any(action == 624 and height < 0.5 for _, height, action, _ in rows), rows
    assert all(action == 625 and health == 350 for frame, _, action, health in rows if 280 <= frame <= 480), rows
    assert any(frame >= 520 and action not in (624, 625) and health == 350
               for frame, _, action, health in rows), rows
    assert re.search(r"brain SPW_Zombie_Window.* st 0x5 beh 0x1D", log), "did not resume pursuit"
    print("ok  spawner phases play window jump 624 through the airborne arc and landing")
    print("ok  landing/get-up pause 625 completes before the living zombie pursues the player")


if __name__ == "__main__":
    main()
