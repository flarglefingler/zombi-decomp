#!/usr/bin/env python3
"""The dialogues the gamecode starts by itself (docs/gameplay/flow/dialogues.md 8), isolated state.

  - the first time an item is seen the Prepper comments (PlayerItemDiscovery.txd, priority 1), once; the
    flag is the save's weaponProgression, so a continued game stays silent; a second comment while one
    plays is refused (the manager is single-voice);
  - the former survivor's loot handover skips the pistol's first-time line once (0x10097CD7);
  - an objective's activation asks for its voice line (0x102E60A0);
  - a level change ends the voice playing (0x101A0C00 -> 0x10298CC0).
"""

from pathlib import Path
import re
import tempfile

import check_saves
from check_saves import child, read_save, value

def run(folder, *args):
    folder.mkdir(parents=True, exist_ok=True)
    return check_saves.run(folder, *args)


WOG = "M01M02_SafeHouseRoomSASS"
START = ("--start", "-77.5,11.156,57.922,0", "--profile", "rebirth")
SA80_LINE = "AI_WEAPAMMO_ASSLT_SA80_01_05_PREP_DRC_0011987.oli plays (priority 1)"
SA80_RANK = "dialog rank 49 refused"


def first_time(root):
    first = run(root / "first", "--wog", WOG, *START, "--give-item", "20,1,60", "--give-item", "11,1,90",
                "--give-item", "20,1,120", "--bed-use", "WP_LD_Trigg_REST,4", "--input", "600 .",
                "--every", "900", "--flow", "--dialogs", "--sound")
    assert first.count(SA80_LINE) == 1, "the SA80's first-time line did not play exactly once"
    assert "dialog rank 71 refused (priority 1)" in first, "a second line over the first was not refused"
    assert SA80_RANK not in first, "the second SA80 pickup tried to comment again"
    print("ok  first pickup: the Prepper's SA80 line plays once; the second pickup is silent, a line "
          "over a line of the same priority is refused")

    assert "slept at a bed" in first
    weapons = child(child(child(read_save(root / "first", "ZombiU_data_0", 2), "player"),
                          "weaponProgression"), "weapons").children
    assert any(value(w, "weaponType") == 20 and value(w, "known") for w in weapons), "the SA80 isn't known in the save"
    print("ok  the item is known in the save's weaponProgression")

    again = run(root / "first", "--continue", "0", "--give-item", "20,1,60", "--give-item", "12,1,300",
                "--input", "600 .", "--every", "900", "--flow", "--dialogs", "--sound")
    assert "save: continued slot 0" in again
    assert "SA80" not in again and SA80_RANK not in again, "the continued game commented on a known item"
    assert "dialog rank 70 refused (priority 1)" in again, "a new item's line was not asked for after the continue"
    print("ok  continue: the known SA80 stays silent, a new item (MP5) asks for its line")


def john_doe(root):
    args = ("--wog", WOG, "--start", "-43.95,-8.5,58.024,180", "--zpaf", "0x100032,10000,6,6,1,.1,1",
            "--loot-zombie", "3", "--input", "600 .", "--every", "600", "--dialogs", "--sound")
    out = run(root / "doe", *args)
    handed = re.search(r"player zombie loot handed over (\d+)", out)
    assert handed and int(handed.group(1)) > 0, "John Doe's loot was not handed over"
    assert "dialog rank 143 skipped once" in out, "the pistol's first-time line was not skipped"
    assert "VO_RETAKES_RTK2_04" not in out, "the pistol's first-time line played"
    print("ok  John Doe's handover: the pistol's line (rank 143) is skipped once, nothing else is said for it")

    pistol = run(root / "pistol", "--wog", WOG, "--start", "-43.95,-8.5,58.024,180", "--give-item", "1,1,60",
                 "--input", "300 .", "--every", "600", "--dialogs", "--sound")
    assert "VO_RETAKES_RTK2_04" in pistol or "dialog rank 143 refused" in pistol, "an ordinary pistol pickup asks for no line"
    assert "skipped once" not in pistol
    print("ok  an ordinary first pistol pickup asks for the same line, unskipped")


def objective_voice(root):
    out = run(root / "voice", "--wog", "M10_TowerBeachtoTowerSAS1", "--mission", "activate,22,1,2",
              "--mission", "activate,2,1,3", "--input", "300 .", "--every", "300", "--dialogs", "--missions")
    assert re.search(r"dialog AI_MB_GAMESCOM_01_02_TXDRC_0015081\.oli plays \(priority 0\): Find the Code\.", out), \
        "mission 22's objective voice line (rank 423) was not asked for"
    print("ok  objective 22/1 asks for its voice line (a line without a voice; the other ranks hold no entry)")


def level_change(root):
    out = run(root / "level", "--wog", WOG, "--opening", "--area-change", "M02_SupermarketSAS1toSupermarketEXT,15,6",
              "--input", "700 .", "--every", "700", "--dialogs", "--sound", "--flow")
    start = re.search(r"^\s*(\d+) dialog VO_ACT2_M04_WORL_02_PREP_SAF_0006870\.oli plays", out, re.M)
    over = re.search(r"^\s*(\d+) dialog VO_ACT2_M04_WORL_02_PREP_SAF_0006870\.oli over", out, re.M)
    change = re.search(r"^\s*(\d+) flow level change", out, re.M)
    assert start and over and change, "the opening's line or the level change is missing"
    assert int(over.group(1)) <= int(change.group(1)) + 2, "the level change did not end the voice"
    assert int(over.group(1)) - int(start.group(1)) < 400, "the line ran to its natural end"
    print(f"ok  level change at frame {change.group(1)} ends the line that began at {start.group(1)} "
          f"(over at {over.group(1)})")


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-dialogue-sources-") as scratch:
        root = Path(scratch)
        first_time(root)
        john_doe(root)
        objective_voice(root)
        level_change(root)


if __name__ == "__main__":
    main()
