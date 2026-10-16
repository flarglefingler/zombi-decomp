#!/usr/bin/env python3
"""The notebook's newspaper, saved and read again (rabbids::APPNotebook, docs/gameplay/notebook.md).

A rebirth-loadout start in the Safe House's room is given the Prepper pad and the bug-out bag, taken to the
newspaper by the safe (PFB_Pick_Collectible_Newpaper01, whose m_PickedUpExecTriggers' Exec_AddNewNotebookPage
asks for page 14), picks it up and sleeps in the bed. Checks:
  - the pickup's loot log line is the newspapers' (menu text file 7, rank 0x1B, kind 7);
  - the bed's save holds the page in the profile's notebook (m_newspapersList: m_PageId 14 of the pages'
    enumeration 0x6E001435, acquired), the other lists empty;
  - the save continued, the pad raised and the carousel taken to the notebook: its pages are the start, the
    newspaper's "news_0" and the end, the summary shows the newspapers alone; the summary's entry confirmed
    turns to page 2, the page confirmed opens its popup with the newspaper's text (the object's text file 0,
    in pieces of at most 254 characters) and the next confirm closes it.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from zombi.reflection import parse_node

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
LISTS = ("m_letterDeeList", "m_newspapersList", "m_queenLettersList", "m_prophecyNotesList",
         "m_survivorNotesList", "m_variousItemsList")
PAGE_ENUM = 0x6E001435


def child(node, name):
    field = node.get(name)
    assert field is not None, f"save field missing: {name}"
    return field.children[0] if field.type == 0x20 and not field.is_array and field.children else field


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"zd_player exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def notebook(path):
    profile, _ = parse_node(path.read_bytes(), 16)
    book = child(profile, "notebook")
    lists = []
    for name in LISTS:
        pages = []
        for page in child(book, name).children:
            pid = child(page, "m_PageId")
            pages.append((child(pid, "m_value").value, child(pid, "m_enumKey").value,
                          bool(child(page, "m_Pageacquired").value)))
        lists.append(pages)
    return lists


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-notebook-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        out = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                  "--give-item", "520,1,20", "--give-item", "532,1,25",
                  "--teleport", "1,-25.914,-22.0,60.93,90", "--teleport", "2.5,-83.3,-6.8,57.913,-90",
                  "--bed-use", "WP_LD_Trigg_REST,3", "--input", "62 .;20 . 0,15;10 .;30 E;600 .",
                  "--every", "6000", "--flow", "--hud")
        loot = re.search(r"(\d+) +[\d.]+ hud 4 AddLogLootEvent\(\"logLootLine_\d\", \"7\", \"Newspapers\", \"1\", \"0\"\)", out)
        assert loot, "no newspapers' loot log line"
        print(f"frame {loot.group(1)}: the newspapers' loot log line")
        assert "save: slept at a bed" in out, "no bed save"
        lists = notebook(folder / "save" / "ZombiU_data_0")
        print("saved: " + ", ".join(f"{name} " + str([(v, f"0x{k:08X}", a) for v, k, a in pages])
                                     for name, pages in zip(LISTS, lists) if pages))
        assert lists[1] == [(14, PAGE_ENUM, True)], "the save's newspapers aren't page 14"
        assert not any(lists[i] for i in (0, 2, 3, 4, 5)), "another list holds a page"
        out = run(folder, "--continue", "0", "--input",
                  "420 .;1 Tab;100 .;1 C;60 .;1 C;60 .;1 E;120 .;1 E;120 .;1 E;60 .", "--every", "6000", "--hud")
    assert "save: continued slot 0" in out, "the save didn't continue"
    pages = re.findall(r"hud 1 addNotebookPagesEvent\(\"([^\"]*)\"\)", out)
    print(f"pages: {pages}")
    assert [p for p in pages if p] == ["start", "news_0", "end"], "the notebook's pages aren't the newspaper's"
    # (The carousel passes the game manual first, which sends its own summary to the same movie: the
    # notebook's is the one after its pages)
    after = out[out.rfind('hud 1 addNotebookPagesEvent("end")'):]
    summary = re.search(r"hud 1 setSummaryEntriesEvent\((.*)\)$", after, re.M)
    print(f"summary: {summary.group(1) if summary else None}")
    assert summary and summary.group(1) == '"", "NEWSPAPERS", "", "", "", ""', "the summary isn't the newspapers'"
    goto = re.search(r"(\d+) +[\d.]+ hud 1 gotoPageNotebookEvent\(\"2\", \"1.00\"\)", out)
    assert goto, "the summary's entry didn't turn to page 2"
    pieces = re.findall(r"hud 1 AddPopupTextContentEvent\(\"1\", \"", out)
    shown = re.search(r"(\d+) +[\d.]+ hud 1 DisplayPopupNotebookEvent\(\"1\"\)", out)
    closed = re.search(r"(\d+) +[\d.]+ hud 1 DisplayPopupNotebookEvent\(\"0\"\)", out)
    assert pieces and shown, "the page's popup didn't open with its text"
    assert closed and int(closed.group(1)) > int(shown.group(1)), "the popup didn't close"
    print(f"ok  page 14 saved and restored; turned at frame {goto.group(1)}, its text in {len(pieces)} pieces "
          f"shown at frame {shown.group(1)}, closed at {closed.group(1)}")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
