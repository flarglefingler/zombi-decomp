#!/usr/bin/env python3
"""The shot's release latch (docs/gameplay/firearms.md 3, OT-0260).

The pad's move input (0x100EEBC0) calls 0x100DD0E0 when the stick is at 0.8 or more and pushed past RunYmaxValue
(the keyboard's W makes one): once the puppet's signal list 6012 (0x177C) has been live and is not now, it
starts behaviour 0x21 (the continuous attack's release), once per latch; each gun shot's start (0x100F27DE)
clears the latch. The Remington 870's shot (action 40) carries list 6012 for about 0.55 s, and it isn't a
continuous attack, so nothing else starts 0x21 for it. Two shots, the aim held and W held through both windows:

 - behaviour 0x21 appears once after each shot's window ends (twice in all);
 - the same shots without W never start it.

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import re
import tempfile

from check_data_census import zombi

ARGS = ["--wog", "M01M02_SafeHouseRoomSASS", "--give", "WPN_ShotGun01_Entity,6,20", "--every", "1", "--melee", "--input"]
WALK = "60 .;30 RMB;2 RMB+LMB;3 RMB;2 RMB+W;200 RMB+W;60 .;2 RMB+LMB;1 RMB+LMB+W;200 RMB+W;60 ."
STAND = WALK.replace("+W", "")


def releases(out):
    """The number of times behaviour 0x21 appears in the player's list after being absent."""
    count, present = 0, False
    for m in re.finditer(r"^\s+melee hp .* beh \[([0-9A-F ]*?)s?\] ", out, re.M):
        now = "21" in re.findall(r"[0-9A-F]+", m[1])
        if now and not present:
            count += 1
        present = now
    return count


def main():
    with tempfile.TemporaryDirectory(prefix="zd-shot-release-") as scratch:
        walking, _ = zombi(Path(scratch) / "w", *ARGS, WALK)
        standing, _ = zombi(Path(scratch) / "s", *ARGS, STAND)
    assert releases(walking) == 2, f"with W held: {releases(walking)} releases"
    assert releases(standing) == 0, f"without W: {releases(standing)} releases"
    print("ok  the release (0x21) starts once per shot's signal 6012 window with the stick forward, never without")


if __name__ == "__main__":
    main()
