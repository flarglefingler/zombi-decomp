#!/usr/bin/env python3
"""The quest items' screen ("MY GEAR", rabbids::APPQuestItems, docs/gameplay/quest_items.md).

A rebirth-loadout start in the Safe House's room is given the Prepper pad, the bug-out bag and a mission
item (0x1F9), opens the backpack (Tab) and turns the carousel to the quest items (V: "2 - MY GEAR"), then
moves the selection right (D) and back (A) and down (S). Checks, on FIRe's player 2:
  - the readiness's initQuestItemEvent (the inventory application's slots line, "", the backpack's
    picture 1) and the 19 slots emptied (setQuestItemEvent "0", each slot, the empty icon 1, "");
  - the pad's entry in slot 0 (its icon 80, its count the pad's level), the backpack's line again with
    its 14 slots, the mission item in slot 15 (the documents' first);
  - the screen: slot 0 selected (frame 2, the others 1) with the pad's information (its icon, title and
    description), D to slot 1 (an empty slot: PLACEHOLDER), A back to 0, S to slot 5.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
INPUT = "120 .;1 Tab;100 .;1 V;90 .;1 D;40 .;1 A;40 .;1 S;40 ."


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"zd_player exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-quest-items-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        out = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                  "--give-item", "520,1,20", "--give-item", "532,1,25", "--give-item", "505,1,30",
                  "--input", INPUT, "--every", "6000", "--hud")
    inits = re.findall(r'hud 2 initQuestItemEvent\("([^"]*)", "", "(\d)"\)', out)
    print(f"initQuestItemEvent: {inits}")
    assert len(inits) == 2 and inits[0][1] == "1" and inits[1][1] == "1", "the backpack's lines"
    assert inits[0][0].endswith(" 10") and inits[1][0].endswith(" 14"), "the slots' counts"
    items = re.findall(r'(\d+) +[\d.]+ hud 2 setQuestItemEvent\("(\d)", "(\d+)", "(\d+)", "([^"]*)"\)', out)
    cleared = [s for f, first, s, icon, c in items if f == "0" and first == "0" and icon == "1" and c == ""]
    assert cleared == [str(i) for i in range(19)], "the 19 slots aren't emptied at the readiness"
    later = [(first, s, icon, c) for f, first, s, icon, c in items if f != "0"]
    print(f"items: {later}")
    assert ("1", "0", "80", "1") in later and ("1", "15", "38", "") in later, "the pad's and the mission item's entries"
    titles = re.findall(r'hud 2 CarouselSetIconEvent\([^)]*"(\d+ - [^"]*)"\)', out)
    assert titles and titles[-1] == "2 - MY GEAR", f"the carousel isn't on the quest items: {titles[-1:]}"
    selected = re.findall(r"(\d+) +[\d.]+ hud 2 dps_quest_slot_(\d+)\.frame = 2", out)
    print(f"selected: {[(int(f), int(s)) for f, s in selected]}")
    assert [int(s) for _, s in selected] == [0, 1, 0, 5], "the selection's moves"
    infos = re.findall(r'hud 2 displayQuestItemInfoEvent\("1", "(\d+)", "([^"]*)", "', out)
    print(f"information: {infos}")
    assert infos[0][0] == "80" and infos[0][1] and infos[1] == ("0", "PLACEHOLDER TITLE"), "the information"
    print("ok  the backpack's line, the slots' items, the selection and the information")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
