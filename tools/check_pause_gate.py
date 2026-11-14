#!/usr/bin/env python3
"""The pause key's gate: Esc closes an open backpack instead of pausing (DLL 0x1019EFF0 -> 0x102AA5C0).

The game flow's play update counts Esc (keyboard slot 0) and a pad's Start only while the GamePad manager's gate
holds: the current application's entry has an m_Group of 2 or more (the minimap's, the normal play) or is type
0x12 / 0x13. The backpack's applications are group 1, so with the carousel open Esc closes it (0x102AD320) and the
pause waits for the next press. Run in the Safe House with the backpack: Tab opens the carousel, the first Esc closes
it without a pause, the second pauses.

With no application current (-1: the manager's frame 1, before it is ready) the DLL reads the word in front of the
table, the application list's allocator slot (+0x40), which the zeroed instance leaves 0 (docs/deviations.md T117,
open-traces OT-0379): the gate is false. ZD_LOOT_TRACE's DRC line prints it ("current -1 ... may-pause 0") and, with the
minimap current, "may-pause 1". Isolated save folders; nothing is written into the repository."""
import os
from pathlib import Path
import re
import tempfile

from check_saves import run


def frames(log, pattern):
    return [int(m[1]) for m in re.finditer(rf"^\s*(\d+)\s+[\d.]+ {pattern}", log, re.M)]


def main():
    os.environ["ZD_LOOT_TRACE"] = "1"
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
    gate = [(int(m[1]), int(m[2]), int(m[3])) for m in re.finditer(
        r"^loot-trace f=(\d+) .* drc [^:]*: ready \d current (-?\d+) .* may-pause (\d)\b", log, re.M)]
    nothing = [g for g in gate if g[1] == -1]
    minimap = [g for g in gate if g[1] >= 0]
    assert nothing and all(g[2] == 0 for g in nothing), f"the gate with no application current: {nothing[:3]}"
    assert minimap and any(g[2] == 1 for g in minimap), f"the gate with an application current: {minimap[:3]}"
    print(f"ok  with no application current (frame {nothing[0][0]}) the gate is false; with one current it holds "
          f"(frame {minimap[0][0]})")


if __name__ == "__main__":
    main()
