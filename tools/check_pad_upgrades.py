#!/usr/bin/env python3
"""The Prepper pad's upgrade levels (docs/gameplay/pad_upgrades.md): who gets which, and what it persists.

The pad's level (0..5, the game player's +0x45C, 0x1019A070) is the one upgrade track; its debug menu names
the steps (0x10124BE0): 1 basic sonar, 2 basic scanner, 3 auto sonar + improved scanner, 4 decipher black
light, 5 door hacking + high-range scanner. The other cases check the steps one at a time (front_opening_
generator 0 -> 2, bunker_progression 2 -> 3, tower_decipher 3 -> 4); this one checks what they leave out:

  - gates: the same scan (M02's Prepper door, a type-0x52 hack) at levels 0..5: no scanner below 2 (and, at
    0, no application at all: 0x102AA510), the hack armed and carried out from 2 up (the device of level 5
    reads only card-lock doors, so the level 5 hack is the same);
  - persistence: each level 1..5 is slept into the Safe House's bed, the save holds the player's DRC_Level
    and the quest items' pad (0x208, its count the level), and a fresh process continuing it has the level
    and the scanner it allows (0x1019A420 puts the saved level back without telling the applications; the
    scanner's own asks it every frame);
  - decipher (level 4): Dee's letters in the notebook are the plain pages below 4 and the black-light ones from it;
  - the door hacking device (level 5), the way M11 gives it: the real pickup in the Gas Station
    (PFB_Pick_Quest_DRC_UpgradeHackDoor, a 520: +1 from 4, 0x10249EC0) validates objective 4 and shows the
    scanner tutorial; the card-lock door GPE_Door_MetalGridCardLock (a type 0x16 scanner pickable) is then
    scanned for the device's 5 s (0x101DAFF0) and its locks go off (0x101DB2D0, 0x10155F40), which
    validates objective 5 (Test_DoorIsUnlocked); at level 4 the same scan leaves the door locked.

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""
from pathlib import Path
import re
import tempfile

from check_saves import child, read_save, run, value

SUPERMARKET = ["--wog", "M02_SupermarketSAS1", "--teleport", "0.3,-130.0,61.0,-4.2,90",
               "--input", "60 .;40 c;3 c 0,-10;257 c;600 .", "--every", "120", "--scanner", "--doors", "--dialogs"]
SAFE_HOUSE = ["--wog", "M09_SafeHouseRoomSASS", "--profile", "rebirth"]
GAS_STATION = "M11_GasStationSAS2toGasStation"
CARD_DOOR = "GPE_Door_MetalGridCardLock.obj"


def quest_pad(save):
    """The pad's entry in the saved quest items: (type 0x208, count) or None"""
    quest = child(child(save, "player"), "questItemsState")
    for entry in child(quest, "items").children:
        if value(entry, "type") == 0x208:
            return value(entry, "count")
    return None


def gates(folder):
    for level in range(6):
        log = run(folder / f"gate{level}", *SUPERMARKET, "--drc-level", f"{level},10")
        opened = "scanner opened" in log
        armed = "GPE_Door_PrepperDoor($EFD).obj hack armed" in log
        hacked = "GPE_Door_PrepperDoor($EFD).obj hacked" in log
        assert opened == (level >= 2), f"level {level}: the scanner {'opened' if opened else 'did not open'}"
        assert armed == hacked == (level >= 2), f"level {level}: hack armed {armed}, carried out {hacked}"
    print("ok  gates: no scanner at 0 and 1, the Prepper door's hack armed and carried out at 2..5")


def persistence(folder):
    for level in range(1, 6):
        where = folder / f"save{level}"
        slept = run(where, *SAFE_HOUSE, "--drc-level", f"{level},10", "--bed-use", "WP_LD_Trigg_REST,5",
                    "--input", "900 .", "--drc", "--flow", "--every", "300")
        assert "save: slept at a bed" in slept, f"level {level}: the bed did not save"
        profile = read_save(where, "ZombiU_data_0", 2)
        assert value(child(profile, "player"), "DRC_Level") == level, f"level {level}: DRC_Level not saved"
        assert quest_pad(profile) == level, f"level {level}: the quest items' pad {quest_pad(profile)}"
        resumed = run(where, "--continue", "0", "--input", "700 .;100 c;90 .", "--every", "300", "--drc", "--scanner")
        assert re.search(rf"drc ready 1 current \d+ level {level} ", resumed), f"level {level}: not restored"
        # (The Safe House's M01 sequencer holds the pad (520) and its objective: with a level of 1 its silent
        # validation runs ExecDRCUpgrade 2 a second in, 0x1001E300, so the scanner is asked for from 2 up)
        assert ("scanner opened" in resumed) == (level >= 1), f"level {level}: the continued scanner"
    print("ok  persistence: levels 1..5 saved (DRC_Level and the quest items' pad count) and continued, "
          "the continued scanner opens")


def device(folder):
    flow = ["--wog", GAS_STATION, "--start", "-297.7,101.5,0.15,180", "--mission", "activate,11,4,0",
            "--teleport", "3.4,-87.5,150.3,0.15,90",
            # E on the pickup (looking down at it), the view back up, then the scanner on the door's reader
            "--input", "60 .;1 . 0,60;20 .;3 E;5 .;1 . 0,-60;100 .;40 c;3 c 0,20;450 c;60 .",
            "--every", "60", "--scanner", "--doors", "--drc", "--missions", "--seq", "--interact", "--hud"]
    log = run(folder / "device", *flow, "--drc-level", "4,10")
    assert re.search(r'sel PFB_Pick_Quest_DRC_UpgradeHackDoor\.obj', log), "the hack pickup is not selectable"
    assert re.search(r"drc ready 1 current \d+ level 5 .* quest 0:520/5", log), "the pickup did not raise the pad to 5"
    objective4 = re.search(r"^\s*(\d+) mission 11 objective 4 validated", log, re.M)
    tutorial = re.search(r'^\s*(\d+)\s+[\d.]+ hud 4 DisplayTutoWindowEvent\("1", "([^"]+)"\)', log, re.M)
    assert objective4 and tutorial and objective4[1] == tutorial[1], "objective 4 / the tutorial are not at the pickup"
    focus = re.search(rf"^\s*(\d+) scanner focus {re.escape(CARD_DOOR)} \(type 0x16", log, re.M)
    done = re.search(rf"^\s*(\d+) scanner {re.escape(CARD_DOOR)} \(type 0x16\) state 5", log, re.M)
    assert focus and done, "the card-lock door was not focused and analysed"
    duration = int(done[1]) - int(focus[1])
    assert 295 <= duration <= 320, f"the device's scan took {duration} frames, not 5 s"
    off = re.search(rf"^\s*(\d+)\s+[\d.]+ door lock {re.escape(CARD_DOOR)} 0 type 7 active 0 on 0 ", log, re.M)
    assert off and off[1] == done[1], "the door's lock did not go off with the scan"
    objective5 = re.search(r"^\s*(\d+) mission 11 objective 5 validated", log, re.M)
    assert objective5 and int(objective5[1]) - int(done[1]) <= 2, "objective 5 (Hack the door) was not validated"
    hidden = re.search(r'^\s*(\d+)\s+[\d.]+ hud 4 DisplayTutoWindowEvent\("0", ""\)', log[tutorial.end():], re.M)
    assert hidden and 475 <= int(hidden[1]) - int(tutorial[1]) <= 485, "the tutorial did not last 8 s"
    print(f"ok  level 5: the Gas Station pickup raises the pad to 5, objective 4 and the scanner tutorial; the card"
          f" door scanned for {duration} frames, its lock off, objective 5 validated")

    # Level 4 (the pickup not taken): the same door is analysed as a blocker, its lock stays on
    start = ["--wog", GAS_STATION, "--start", "-87.5,150.3,0.15,90", "--input", "60 .;40 c;3 c 0,20;450 c",
             "--every", "60", "--scanner", "--doors"]
    for level, unlocked in ((4, False), (5, True)):
        scan = run(folder / f"door{level}", *start, "--drc-level", f"{level},10")
        locks = re.findall(rf"door lock {re.escape(CARD_DOOR)} 0 type 7 active (\d) on (\d) ", scan)
        assert locks and (locks[-1] == ("0", "0")) == unlocked, f"level {level}: the card door's lock {locks[-1:]}"
    print("ok  the card door stays locked at level 4 and opens to the device at 5")


def decipher(folder):
    """Level 4's black light in the notebook: Dee's letters are read as "dee_<n>" below it, "dee_<n>b" from it"""
    for level, suffix in ((3, ""), (4, "b")):
        log = run(folder / f"dee{level}", "--wog", "M09_SafeHouseRoomSASS", "--profile", "rebirth",
                  "--give-item", "608,1,20,1", "--give-item", "609,1,25,1", "--give-item", "532,1,5",
                  "--drc-level", f"{level},10", "--input", "700 .;1 Tab;100 .;1 C;60 .;1 C;60 .", "--every", "6000",
                  "--hud")
        pages = [p for p in re.findall(r'hud 1 addNotebookPagesEvent\("([^"]*)"\)', log) if p]
        assert pages == ["start", f"dee_0{suffix}", "dee_0illu", f"dee_1{suffix}", "dee_1illu", "end"], \
            f"level {level}: the notebook's pages {pages}"
    print("ok  decipher: Dee's letters are the plain pages at level 3 and the black-light ones (dee_<n>b) at 4")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-pad-upgrades-") as scratch:
        folder = Path(scratch)
        gates(folder)
        persistence(folder)
        decipher(folder)
        device(folder)


if __name__ == "__main__":
    main()
