#!/usr/bin/env python3
"""A bigger backpack's add doesn't capture the save's quest items (APPQuestItems' add, 0x10210870; known bug
196, docs/gameplay/inventory.md 9.1).

The lost items' case (check_lost_items.py): a rebirth-loadout start in the Safe House's airlock with the
Prepper pad, the little backpack (0x214) and a mission item is killed two seconds in; the reborn survivor is
given the medium backpack (0x215) at frame 1700 and then takes the mission items' bag. The add of a bigger
backpack returns right after initQuestItemEvent, without the save's capture (0x101C00E0), so the bag's
restore (0x101BCB10 -> 0x101BE550 -> 0x102111E0) rereads the save's backPackItem, the little one. Checks:
  - the quest items' backpack entry (18) is the medium backpack after its add;
  - after the bag is taken (the lost record found, the mission item back in entry 15) it is the little one
    again.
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
DEATH = (-11.0, -14.278, 60.92)


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"zd_player exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-backpack-capture-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        start = ",".join(f"{v}" for v in DEATH) + ",180"
        out = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--profile", "rebirth", "--start", start,
                  "--give-item", "520,1,20", "--give-item", "532,1,25", "--give-item", "505,1,30",
                  "--give-item", "533,1,1700", "--paf", "0x1008001,1000,2", "--paf-count", "1",
                  "--teleport", "30,-11,-13.0,60.92,-90", "--input", "500 .;2 Enter;1300 .;20 . 0,12;30 E;150 .",
                  "--every", "6000", "--flow", "--drc", "--pickups", "LostMission")
    found = re.search(r"(\d+) flow save: lost record 0 found, 1 mission items back", out)
    assert found, "the bag wasn't taken back"
    rows = [(int(f), q) for f, q in re.findall(r"(\d+) +[\d.]+ drc ready 1 [^|]*\| quest(.*)$", out, re.M)]
    given = [(f, q) for f, q in rows if " 18:533/1" in q and f < int(found.group(1))]
    after = [(f, q) for f, q in rows if f >= int(found.group(1))]
    print(f"after the medium backpack: frame {given[0][0] if given else None}:{given[0][1] if given else ''}")
    print(f"after the bag: frame {after[0][0] if after else None}:{after[0][1] if after else ''}")
    assert given, "the medium backpack isn't the backpack's entry"
    assert after and " 15:505/1" in after[0][1] and " 18:532/1" in after[0][1], \
        "the bag's restore doesn't bring the save's little backpack back"
    print("ok  the medium backpack's add left the save's little one, which the bag's restore brought back")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
