#!/usr/bin/env python3
"""The pause key's gate: Esc closes an open backpack instead of pausing (DLL 0x1019EFF0 -> 0x102AA5C0).

The game flow's play update counts Esc (keyboard slot 0) and a pad's Start only while the GamePad manager's gate
holds: the current application's entry has an m_Group of 2 or more (the minimap's, the normal play) or is type
0x12 / 0x13. The backpack's applications are group 1, so with the carousel open Esc closes it (0x102AD320) and the
pause waits for the next press. Run in the Safe House with the backpack: Tab opens the carousel, the first Esc closes
it without a pause, the second pauses. Isolated save folders; nothing is written into the repository."""
from pathlib import Path
import re
import tempfile

from check_saves import run


def frames(log, pattern):
    return [int(m[1]) for m in re.finditer(rf"^\s*(\d+)\s+[\d.]+ {pattern}", log, re.M)]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-pause-gate-") as tmp:
        log = run(Path(tmp), "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--give-item", "520,1,20",
                  "--give-item", "532,1,25", "--input", "120 .;1 Tab;100 .;1 Esc;60 .;1 Esc;60 .", "--flow", "--hud",
                  "--every", "1000")
    opened = [f for f in frames(log, r"hud 2 dps_carousel\.visible = 1")]
    closed = [f for f in frames(log, r"hud 2 dps_carousel\.visible = 0") if f > 0]
    paused = [int(m[1]) for m in re.finditer(r"^\s*(\d+) flow enter 0x15 \(event 0xd\)", log, re.M)]
    # Tab at frame 121 opens the carousel; the Esc at 222 closes it and the pause is not asked; the Esc at 282 pauses
    assert opened and 120 < opened[0] <= 130, opened
    assert closed and 220 <= closed[0] <= 226, f"the first Esc left the carousel open: {closed}"
    assert paused and len(paused) == 1 and paused[0] > 270, f"the pause came at {paused}: the first Esc paused too"
    print(f"ok  the backpack opens at frame {opened[0]}; Esc closes it at frame {closed[0]} with no pause; "
          f"the next Esc pauses at frame {paused[0]}")


if __name__ == "__main__":
    main()
