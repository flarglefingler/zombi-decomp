#!/usr/bin/env python3
"""The supermarket's hanged corpse: head cut, rope release, the scare, then the loot screen opens and closes.

M02's `Spawn_Mission_Hanged` is a dead hanging corpse (stance 2, a rope `m_Constraint`) whose scare
animation (`Exec_PlayAnimation` 0x100024, behaviour 0x51) starts when the player enters the zone
`LD_ZDE_WakeHunged`. A live report had the player looting it right after cutting it down and staying in
the loot animation (behaviour 0x34) with no screen. Each case here cuts the head (`--opaf`, the same
paf `corpse_attachments` sends the subway's hanged man), loots at once in a different way and checks
that the screen opens (`loot inventory looting 1 count 2`), that Tab closes it and that the player's
behaviours go back to the stamina refill and the walk or wait ([3C 12]) with no interaction (0x34) left.
"""
import os
from pathlib import Path
import re
import tempfile

from check_saves import run


# A shot's spread, the zombie's look and the arms' idle fidgets draw from the gamecode's random table
# (docs/engine.md): the cases need a fixed run of draws, as the other corpse checks do.
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"

BODY = "Chav_Third_Z_F_Reg.obj"  # the body `--local-second 0` gives the spawner


def hanged(folder, inputs, teleport="6.1,194.5,192.2,2.2,90", cut=6.0, extra=()):
    """The supermarket's interior, the hanged corpse applied, its head cut at `cut`, the player teleported."""
    return run(folder, "--wog", "M02_SupermarketEXTtoSupermarketIN", "--start", "186.5,193.6,2.2,0",
               "--local-second", "0", "--zapply", "Spawn_Mission_Hanged",
               "--give-item", "520,1,1", "--give-item", "532,1,2",
               "--opaf", f"{BODY},0x100032,1000,2,{cut},6", "--teleport", teleport,
               "--corpse-attachments", "--corpse-behaviours", "--every", "15", "--loot", "Zombie_Actor",
               "--interact", "--drc", "--gore", *extra, "--input", inputs)


def rows(log, pattern):
    return [(int(m.group(1)), m) for m in re.finditer(rf"^\s*(\d+)\s+[\d.]+ {pattern}$", log, re.M)]


def player_behaviours(log):
    """(frame, behaviours) of every `interact prompt` row, the interaction's list as printed."""
    return [(frame, m.group(2).split()) for frame, m in rows(log, r'interact prompt ".*?" beh \[([0-9A-F ps]*)\]')]


def opened(log):
    return [frame for frame, _ in rows(log, r"loot inventory looting 1 count [1-9].*")]


def closed(log):
    return [frame for frame, _ in rows(log, r"loot inventory looting 0 count .*")]


def check_closed(log, what):
    assert re.search(r"gore cut 07C159A2", log), f"{what}: the head was not cut"
    assert any(row.endswith("rope 0") for row in re.findall(r"attachments .*", log)), f"{what}: the rope stayed"
    shown = opened(log)
    assert shown, f"{what}: the loot screen never opened (the player's behaviours {player_behaviours(log)[-6:]})"
    ended = [frame for frame in closed(log) if frame > shown[0]]
    assert ended, f"{what}: the loot screen never closed"
    # The rows print when the list changes: the interaction (0x34) must be gone within 3 s of the close
    # and the last list must be the stamina refill and the wait.
    after = [(frame, b) for frame, b in player_behaviours(log) if frame > ended[0]]
    assert after, f"{what}: no behaviour change after the close"
    gone = [frame for frame, b in after if "34" not in b and "34p" not in b]
    assert gone and gone[0] <= ended[0] + 180, f"{what}: the loot animation stayed {after[-3:]}"
    assert after[-1][1] == ["3C", "12"], f"{what}: the player's behaviours ended {after[-1][1]}"
    return shown[0], ended[0]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-hanged-loot-") as scratch:
        folder = Path(scratch)

        log = hanged(folder / "now", "382 .;3 E;130 .;1 Tab;300 .")
        shown, ended = check_closed(log, "at once")
        assert "loot inventory looting 1 count 2 entries 101:3/20 208:1/1" in log
        assert any(b == ["02", "51"] or b == ["02", "09", "51p"] for _, b in
                   [(f, m.group(2).split()) for f, m in rows(log, r"corpse-beh \S+ beh \[([0-9A-F ps]*)\] brain \S+")]), \
            "the scare (behaviour 0x51) never started"
        print(f"ok  loot at once: head cut, rope released, the scare plays; the screen opens (frame {shown}) and "
              f"Tab closes it (frame {ended})")

        log = hanged(folder / "walk", "380 .;30 W;3 W+E;1 W;130 .;1 Tab;300 .", teleport="6.1,194.5,191.2,2.2,90")
        check_closed(log, "walking in")
        assert any("18s" in " ".join(b) or "18s" in b for _, b in player_behaviours(log)), "the walk wasn't suspended"
        print("ok  loot while walking (the walk 0x18 suspended): the screen opens and closes")

        log = hanged(folder / "outside", "381 .;3 E;130 .;1 Tab;300 .", teleport="6.1,194.5,190.6,2.2,90")
        check_closed(log, "from outside the zone")
        start = [f for f, b in player_behaviours(log) if "34p" in b or "34" in b][0]
        scare = [f for f, m in rows(log, r"corpse-beh \S+ beh \[([0-9A-F ps]*)\] brain \S+") if "51" in m.group(2)][0]
        assert start <= scare + 120
        print("ok  loot from outside the zone: the walk-in places the player inside it and the scare starts as the "
              "interaction begins; the screen opens and closes")

        log = hanged(folder / "take", "382 .;3 E;130 .;3 E;20 .;3 E;20 .;3 E;20 .;3 E;60 .;1 Tab;300 .", extra=("--inventory",))
        check_closed(log, "taking every item")
        assert re.search(r"loot inventory looting 1 count 0 entries", log[log.index("208:1/1"):]), "the items stayed"
        print("ok  taking the items with E empties the corpse; Tab closes the screen")


if __name__ == "__main__":
    main()
