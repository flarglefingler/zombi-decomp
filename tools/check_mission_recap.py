#!/usr/bin/env python3
"""The mission recap (rabbids::MissionRecap, docs/gameplay/mission_recap.md).

A rebirth-loadout start in the Safe House's room with the Prepper pad and the bug-out bag sleeps in the bed;
the save continued, the mission GET PREPARED is active with its objective "Activate the generator." and the
done "Take your Prepper Pad". The backpack opened (Tab) and the carousel turned to the recap (V twice:
"3 - MY MISSIONS"). Checks, on FIRe's player 2:
  - at the readiness switchMissionTypeEvent("1", "PRIMARY MISSIONS", "");
  - the active mission's item (AddMissionRecapItemEvent "missionItem_0", "1", its name), selected
    (selectRecapItemEvent "0");
  - its objectives' lines, last first: the active one not done ("0"), the done one ("1");
  - updateMissionDescriptionEvent with the name, the objectives' text (" " and each line with a line
    feed), the mission's description and "1";
  - the recap's element (the HUD's GamePad part's dps_missionRecap) shown by the DRC manager while the recap
    is current, hidden again when C turns the carousel back to "2 - MY GEAR".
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


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"zd_player exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-mission-recap-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        out = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                  "--give-item", "520,1,20", "--give-item", "532,1,25",
                  "--teleport", "1,-83.3,-6.8,57.913,-90", "--bed-use", "WP_LD_Trigg_REST,1.5",
                  "--input", "420 .", "--every", "6000", "--flow")
        assert "save: slept at a bed" in out, "no bed save"
        out = run(folder, "--continue", "0", "--input", "700 .;1 Tab;100 .;1 V;60 .;1 V;90 .;1 C;60 .",
                  "--every", "6000", "--hud", "--missions")
    assert "save: continued slot 0" in out, "the save didn't continue"
    assert re.search(r'hud 2 switchMissionTypeEvent\("1", "PRIMARY MISSIONS", ""\)', out), "no mission type"
    titles = re.findall(r'hud 2 CarouselSetIconEvent\([^)]*"(\d+ - [^"]*)"\)', out)
    assert "3 - MY MISSIONS" in titles and titles[-1] == "2 - MY GEAR", f"the carousel's titles: {titles[-3:]}"
    # The DRC manager's show of the current application's elements (0x102AF880): the recap's is the
    # HUD's GamePad part's dps_missionRecap, shown while it's current and hidden when the carousel moves on
    shown = [(int(f), v) for f, v in re.findall(r"(\d+) +[\d.]+ hud 2 dps_missionRecap\.visible = (\d)", out)]
    print(f"dps_missionRecap visible: {shown}")
    assert [v for _, v in shown] == ["0", "1", "0"], "the recap's element isn't shown on the recap and hidden after"
    item = re.search(r'(\d+) +[\d.]+ hud 2 AddMissionRecapItemEvent\("missionItem_0", "1", "([^"]*)"\)', out)
    assert item, "no mission item"
    print(f"frame {item.group(1)}: mission item 0 {item.group(2)!r}")
    assert re.search(r'hud 2 selectRecapItemEvent\("0"\)', out), "the item isn't selected"
    lines = re.findall(r'hud 2 updateRecapObjectiveDescriptionEvent\("(\d+)", "([^"]*)", "(\d)"\)', out)
    print(f"objective lines: {lines}")
    assert [(n, done) for n, _, done in lines] == [("0", "0"), ("1", "1")], "the objectives' lines"
    desc = re.search(r'hud 2 updateMissionDescriptionEvent\("([^"]*)", "([^"]*)", "([^"]*)", "1"\)', out, re.S)
    assert desc, "no description"
    name, text, description = desc.groups()
    print(f"description: name {name!r}, text {text!r}, its description {len(description)} characters")
    assert name == item.group(2), "the description's name isn't the item's"
    assert text == " " + "".join(t + "\n" for _, t, _ in lines), "the objectives' text isn't the lines'"
    assert description, "no mission description"
    print("ok  the active mission's item, its objectives' lines and description")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
