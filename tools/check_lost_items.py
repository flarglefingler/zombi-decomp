#!/usr/bin/env python3
"""The mission items a death loses, and their bag (docs/gameplay/flow/death.md 4.1).

A rebirth-loadout start in the Safe House's airlock is given the Prepper pad, the bug-out bag and a mission
item (0x1F9, which the quest items' application holds among its three mission items) and is killed two
seconds in. Checks:
  - the death keeps the item in a lost record at the death's position (rule bit 5), and the save the death
    asks for holds it (questItemsState.lostItems: items, world 1, position, id 0) with no mission items;
  - after the rebirth's load the bag (item 0x204, its maximum the record's id) is laid near that position;
  - the generic objective "Recover previous survivor's mission items" is added after the rebirth;
  - the minimap's objective markers other than the generic one are hidden while the record exists and the
    active mission holds the generic objective (rabbids::MiniMap_Objective::hiddenByLostItems: the save manager's
    +0xBF8 with the mission's +0x26, 0x101E9F10), while the record exists (the minimap updates only with the pad raised);
  - the player taken to it picks it up: the record is found, the item is a mission item again and the
    generic objective is done.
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
from zombi_app import HEADLESS, ZOMBI
DEATH = (-11.0, -14.278, 60.92)


def child(node, name):
    field = node.get(name)
    assert field is not None, f"save field missing: {name}"
    return field.children[0] if field.type == 0x20 and not field.is_array and field.children else field


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def quest(path):
    profile, _ = parse_node(path.read_bytes(), 16)
    state = child(child(profile, "player"), "questItemsState")
    missions = [child(q, "type").value for q in child(state, "missionItems").children]
    lost = []
    for r in child(state, "lostItems").children:
        items = [child(q, "type").value for q in child(r, "items").children]
        lost.append((items, child(child(r, "world"), "m_value").value, child(r, "id").value))
    return missions, lost


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-lost-items-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        start = ",".join(f"{v}" for v in DEATH) + ",180"
        out = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--profile", "rebirth", "--start", start,
                  "--give-item", "520,1,20", "--give-item", "532,1,25", "--give-item", "505,1,30",
                  "--paf", "0x1008001,1000,2", "--paf-count", "1", "--teleport", "30,-11,-13.0,60.92,-90",
                  "--input", "500 .;2 Enter;1300 .;20 . 0,12;30 E;150 .", "--every", "6000", "--flow", "--missions",
                  "--pickups", "LostMission", "--minimap")
        missions, lost = quest(folder / "save" / "ZombiU_data_0")
    lines = out.splitlines()
    keep = [l.strip() for l in lines if " save: " in l or "Recover previous" in l
            or ("LostMission" in l and ("gone" in l or " 1/0 " in l))]
    for l in keep[:4] + keep[-6:]:
        print(l)
    lost_line = re.search(r"save: (\d+) mission items lost, record (\d+) at ([-\d.]+) ([-\d.]+) ([-\d.]+) in map (\d+)", out)
    assert lost_line and lost_line.group(1) == "1" and lost_line.group(6) == "1", "no lost record at the death"
    print(f"saved at the death: mission items {missions}, lost {lost}")
    assert not missions and lost == [([0x1F9], 1, 0)], "the death's save doesn't hold the record"
    bags = [re.search(r"at ([-\d.]+),([-\d.]+),([-\d.]+) .*type 516 count 1/0 ", l) for l in lines if " pickup PFB_Pick_Quest_LostMissionItems" in l]
    bags = [m for m in bags if m]
    assert bags, "no bag after the rebirth"
    bx, by, _ = (float(v) for v in bags[0].groups())
    assert abs(bx - DEATH[0]) < 1e-3 and abs(by - DEATH[1]) < 1e-3, "the bag isn't at the death's position"
    assert re.search(r"displayRecapObjectiveEvent on \"Recover previous survivor", out), "no generic objective"
    found = re.search(r"(\d+) flow save: lost record 0 found, 1 mission items back", out)
    assert found, "the bag wasn't taken back"
    assert re.search(r"displayRecapObjectiveEvent validate \"Recover previous survivor", out), "the generic objective isn't done"
    hidden = [int(m.group(1)) for m in re.finditer(r"^ *(\d+) +minimap objective \S+ hidden by the lost items", out, re.M)]
    assert hidden, "no minimap objective hidden by the lost items"
    # (the minimap only updates while the pad is raised: the objectives hide after the death's record, before the bag's pickup)
    assert all(int(found.group(1)) > f > 123 for f in hidden), "an objective hid outside the lost record's time"
    print(f"minimap objectives hidden by the lost items at frames {hidden}")
    print(f"ok  the mission item lost and saved, its bag at {bx:.3f},{by:.3f}, taken back at frame {found.group(1)}")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
