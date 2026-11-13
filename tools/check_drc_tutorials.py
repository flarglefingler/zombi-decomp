#!/usr/bin/env python3
"""The GamePad tutorials' states the inventory writes (docs/gameplay/flow/tutorials.md 3, OT-0281).

The DRC manager keeps five GamePad tutorials' states (`+0x6C4..+0x6D4`, the `--drc` line's `tutorials` column,
printed while any is not 0). The data's Exec_DisplayDRCTutorial calls name slots 2 and 4 only; the inventory's
own writes move slots 1 (the inventory's tutorial, TV tutorial 11) and 4 (the badge's, TV tutorial 14), whose
TV tutorials have no text (m_oasisId -1: showing one only counts it in the save):

  open+drag  Tab opens the inventory: slot 1 goes to 2 (0x101FFB30), 3 in the manager's update (0x102AE110); an
             entry dragged onto a slot makes it 5 (0x101FD700), 6 once its TV tutorial is shown
  badge      looting the locker whose first entry is the badge (0x20B): slot 4 goes to 2, 3; a press that lands
             on no slot makes it 4, 1; taking the badge (0x101F31E0) puts it on the TV (5, 6); the sequencer's
             Exec_DisplayDRCTutorial of the badge going (m_visible 0) sets 5 again, then 6

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import re
import tempfile

from check_data_census import zombi

# tools/regress.sh's inventory_drag (shortened) and inventory_drag_loot
DRAG = ["--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--give-item", "520,1,30", "--give-item", "532,1,40",
        "--give-item", "101,20,50", "--input",
        "200 .;1 Tab;100 pointer=0.431,0.522;10 LMB pointer=0.431,0.522;10 LMB pointer=0.530,0.608;3 pointer=0.530,0.608;"
        "20 pointer=0.480,0.608;10 LMB pointer=0.480,0.608;10 LMB pointer=0.480,0.522;3 pointer=0.480,0.522;"
        "20 pointer=0.480,0.522;60 .;1 Tab;60 .",
        "--every", "6000", "--mouse", "--drc"]
BADGE = ["--wog", "M01M02_SafeHouseRoomSASS", "--give-item", "532,1", "--teleport", "0.5,4.318,-20.2,60.932,-90", "--input",
         "60 .;6 E;150 .;5 pointer=0.431,0.522;10 LMB pointer=0.431,0.522;10 LMB pointer=0.30,0.48;2 pointer=0.30,0.48;"
         "30 pointer=0.30,0.48", "--every", "6000", "--loot", "CasierHaut", "--drc", "--mouse", "--inventory"]


def slot(out, n):
    """The distinct consecutive states of slot n over the `--drc` lines (0 before the column shows)."""
    values = []
    for m in re.finditer(r"^\s*\d+\s+[\d.]+\s+drc (.*)$", out, re.M):
        t = re.search(r"tutorials (\d+) (\d+) (\d+) (\d+) (\d+)", m[1])
        v = int(t[n + 1]) if t else 0
        if not values or values[-1] != v:
            values.append(v)
    return values


def others_still(out, keep):
    """True when no slot but `keep` ever left 0."""
    for m in re.finditer(r"tutorials (\d+) (\d+) (\d+) (\d+) (\d+)", out):
        if any(int(m[i + 1]) for i in range(5) if i != keep):
            return False
    return True


def main():
    with tempfile.TemporaryDirectory(prefix="zd-drc-tutorials-") as scratch:
        drag, _ = zombi(Path(scratch) / "drag", *DRAG)
        badge, _ = zombi(Path(scratch) / "badge", *BADGE)
    got = slot(drag, 1)
    assert got == [0, 3, 6], f"the inventory's slot: {got}"
    assert others_still(drag, 1), "another slot moved in the drag run"
    print(f"ok  inventory open and drag: slot 1 {got}")
    got = slot(badge, 4)
    assert got == [0, 2, 3, 1, 6, 5, 6], f"the badge's slot: {got}"
    assert others_still(badge, 4), "another slot moved in the badge run"
    print(f"ok  badge locker, press off the slots, pick-up, the sequencer's hide: slot 4 {got}")


if __name__ == "__main__":
    main()
