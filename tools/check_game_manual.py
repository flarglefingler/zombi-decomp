#!/usr/bin/env python3
"""The game manual's book and its summary (rabbids::APPGameManual, docs/gameplay/game_manual.md).

A rebirth-loadout start in the Safe House's room is given the Prepper pad and the bug-out bag, opens the
backpack (Tab) and turns the carousel to the game manual (C). Checks:
  - the book: "start" and a blank page, then the four sections after the controls (the survival rules'
    11 pages, the Prepper pad's 2, the backpack's 7, the Safe House's 5), each page its template's frame
    and its title from the application's text, a blank page after a section that leaves the count odd,
    then a blank page and "end": 32 pages, 31 printed (zd_player's --hud doesn't print an event the same
    as its player's last: the Safe House's blank page and the last one are one line);
  - the summary's four titles, then two empty ones, the first entry selected (frame 2);
  - E opens the first section on page 2, D turns to page 4 at the flip speed, R goes back to the summary;
    S four times stops on the fourth section (the fifth entry has no pages), E opens it on page 24.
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
INPUT = "120 .;1 Tab;100 .;1 C;60 .;1 E;120 .;1 D;60 .;1 R;90 .;1 S;30 .;1 S;30 .;1 S;30 .;1 S;30 .;1 E;90 ."


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"zd_player exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-game-manual-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        out = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                  "--give-item", "520,1,20", "--give-item", "532,1,25", "--input", INPUT, "--every", "6000", "--hud")
    pages = [m.split('", "', 2)[:2] for m in re.findall(r'hud 1 addGuidebookPagesEvent\("(.*)"\)$', out, re.M)]
    frames = [p[0] for p in pages]
    titled = [p for p in pages if len(p) > 1 and p[1]]
    print(f"pages: {len(pages)}, {len(titled)} with a title; frames: {' '.join(frames)}")
    assert len(pages) == 31 and frames[:2] == ["start", "guidpage_base"] and frames[-1] == "end", "the book isn't the data's"
    assert len(titled) == 25, "the sections' pages aren't the 25 acquired"
    blanks = [i for i, p in enumerate(pages) if p[0] == "guidpage_base" and not (len(p) > 1 and p[1])]
    print(f"blank pages at {blanks}")
    assert blanks == [1, 13, 23, 29], "the blank pages aren't where the counts are odd"
    summary = re.search(r"hud 1 setSummaryEntriesEvent\((.*)\)$", out, re.M)
    titles = re.findall(r'"([^"]*)"', summary.group(1)) if summary else []
    print(f"summary: {len([t for t in titles if t])} titles, then {titles[4:]}")
    assert len(titles) == 6 and all(titles[:4]) and titles[4:] == ["", ""], "the summary isn't the four sections'"
    assert re.search(r"hud 1 dps_notebook_entry_1\.frame = 2", out), "the first entry isn't selected"
    gotos = re.findall(r"(\d+) +[\d.]+ hud 1 gotoPageNotebookEvent\(\"(\d+)\", \"([\d.]+)\"\)", out)
    print("pages asked: " + ", ".join(f"{p} at {s} (frame {f})" for f, p, s in gotos))
    assert [(p, s) for _, p, s in gotos] == [("2", "1.00"), ("4", "3.50"), ("0", "1.00"), ("24", "1.00")], \
        "the pages asked aren't the summary's, the flip's and the back key's"
    print("ok  the book's 32 pages, the summary, a section opened, a page turned, back, the last section opened")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
