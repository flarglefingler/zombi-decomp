#!/usr/bin/env python3
"""The loot screen dropped by a zombie's attack slot, and the kneel that stays (docs/gameplay/loot.md 10).

`AppInventory::lootList` (0x101FD4B0) closes the loot screen the frame a zombie holds the player's grabber or
puncher slot, and it does so with `0x102ACC70(0, 0)`: no container, so the container is never closed and the exit
callback never starts. The player's use (behaviour 0x34) waits on the generic action 0x1000008, a loop that only the
exit callback's use ends, so what ends the kneel is the attack itself: its hit starts the third-person hit
(behaviour 7), which aborts the use (`loot_body_punched`). If the blow never lands, nothing does.

The case: the supermarket's hanged corpse (head cut at 6 s) is looted at 6.9 s with the cold crawler woken beside it;
the crawler's prepare takes the puncher slot 0.75 s into the loot (the screen goes, `loot list: the player is
PUNCHED`), and a `--zpaf` kills it at 8.3 s, before its blow connects (the slot is free again, `puncher -`). The player
has full health, no screen, the prompt of the minimap's tab and the kneel, for as long as the run goes (known bug 257);
with `ZD_LOOT_STALL_GUARD=1` (a deviation of ours) the screen's going off closes the container and the exit's
use ends the kneel a frame later.
"""
import os
from pathlib import Path
import re
import tempfile

from check_hanged_loot import hanged, rows, player_behaviours, check_closed


# The attack's whole timeline is the gamecode's random table and the zombie's own clocks: fixed as the other corpse
# checks fix them
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"

KILL_AT = 8.3  # s: after the crawler's prepare took the slot (frame 492, 8.18 s), before its blow (9.17 s)
CRAWLER = ("--zapply", "Spawn_Mission_02CrawlerCold", "--zpaf", f"0x100032,1000,2,6,{KILL_AT},0.5,1")


def trace(log):
    return [line for line in log.splitlines() if line.startswith("loot-trace")]


def stall_case(folder, guard):
    os.environ["ZD_LOOT_TRACE"] = "1"
    if guard:
        os.environ["ZD_LOOT_STALL_GUARD"] = "1"
    else:
        os.environ.pop("ZD_LOOT_STALL_GUARD", None)
    try:
        # E at 6.9 s (frame 414); 25 s of waiting; Tab at the end, which a stuck kneel can't use
        return hanged(folder, "414 .;3 E;1500 .;1 Tab;120 .", extra=CRAWLER)
    finally:
        del os.environ["ZD_LOOT_TRACE"]
        os.environ.pop("ZD_LOOT_STALL_GUARD", None)


def main():
    with tempfile.TemporaryDirectory(prefix="zd-loot-slot-stall-") as scratch:
        folder = Path(scratch)

        # The DLL's own behaviour: the screen goes at the crawler's prepare and the kneel stays to the end
        log = stall_case(folder / "faithful", guard=False)
        lines = trace(log)
        text = "\n".join(lines)
        assert "loot begin ACCEPTED" in text and "inventory looting STARTS" in text, "the loot never started"
        assert "loot list: the player is PUNCHED" in text, "the crawler's prepare didn't take the puncher slot"
        assert re.search(r"zpaf type 0x100032 dmg 1000.0 wt 2 part 6", log), "the crawler wasn't killed"
        assert "inventory goes off while looting: the container stays open" in text, "the screen didn't go off looting"
        assert "interaction 0x34 EXIT" not in text, "the kneel ended: the DLL's own stall isn't reproduced"
        waiting = [l for l in lines if "interaction 0x34 waiting" in l]
        clock = re.search(r" t=([\d.]+) ", waiting[-1]) if waiting else None
        assert clock and float(clock.group(1)) > 25.0 and "generic 0x1000008" in waiting[-1], \
            f"the kneel isn't waiting at the end of the run: {waiting[-1:]}"
        last = player_behaviours(log)[-1][1]
        assert "34" in last, f"the player's behaviours at the end: {last}"
        # the closing Tab (frame 1917) does nothing for a player in the use: the backpack never starts
        assert not any("43" in b for f, b in player_behaviours(log) if f >= 1917), "the Tab opened the backpack"
        print("ok  the DLL's stall: the crawler's prepare closes the screen (PUNCHED), its death leaves the kneel "
              f"(0x34 still waiting at t={clock.group(1)}, no exit, no screen)")

        # The guard: the screen going off closes the container, the exit's use ends the kneel
        log = stall_case(folder / "guard", guard=True)
        lines = trace(log)
        text = "\n".join(lines)
        assert "loot list: the player is PUNCHED" in text
        assert "inventory goes off while looting: ZD_LOOT_STALL_GUARD closes the container" in text
        assert "the container is closed by the game player (the exit follows)" in text
        exits = [l for l in lines if "interaction 0x34 EXIT" in l]
        assert len(exits) == 2 and "aborted 0 state 2" in exits[-1], f"the kneel didn't end: {exits}"
        free = [(f, b) for f, b in player_behaviours(log) if 560 < f < 1900]
        assert free and free[-1][1] == ["3C", "12"], f"the player's behaviours ended {free[-1:]}"
        # and the player is free: the closing Tab (frame 1917) opens the backpack (behaviour 0x43), which a stuck
        # kneel (the run above) can't do
        assert any("43" in b for f, b in player_behaviours(log) if f >= 1917), "the Tab didn't open the backpack"
        print("ok  ZD_LOOT_STALL_GUARD=1: the same run's screen going off closes the container, the exit's use plays "
              "and ends the kneel (behaviours back to [3C 12], Tab opens the backpack)")

        # The guard changes nothing else: the corpse looted and closed with Tab
        os.environ["ZD_LOOT_STALL_GUARD"] = "1"
        try:
            log = hanged(folder / "plain", "414 .;3 E;130 .;1 Tab;300 .")
        finally:
            del os.environ["ZD_LOOT_STALL_GUARD"]
        check_closed(log, "the guard on, no crawler")
        print("ok  with the guard on an ordinary loot opens and closes as before")


if __name__ == "__main__":
    main()
