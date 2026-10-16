#!/usr/bin/env python3
"""The weapons' handling skills and the HUD's weapon level notice (rabbids::APPWeaponLevel,
docs/gameplay/weapon_level.md).

A rebirth-loadout start in the Safe House's room with the Prepper pad and the bug-out bag sleeps in the bed;
the bed's save holds the player state's xp (rabbids_save::PlayerXP's weaponsXP, six zeros). The fixture
gives the handguns 4 kills, as check_saves.py edits a saved word, and continues with the Browning in hand.
Checks:
  - the save's weaponsXP is the six categories' kills (0);
  - after the continue, the HUD's notices: without a weapon in use (0, 1, the level kept: 0, then 4 once
    lowered, kind 0), then the Browning's handguns at level 1 (1, 0, 1, 0: the level kept was the lowered
    state's 4, not below 1; a level is gained only by kills while the weapon is out, a kill's credit);
  - the backpack opened (Tab) and the carousel turned to the skills (V four times: "5 - MY SKILLS"): the
    six categories' lines (updateWeaponLevelEvent), the handguns at level 1, the others at 0, each with its
    kills to the next level and step_Almost 1.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

from zombi.reflection import parse_node

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))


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


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-weapon-level-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        out = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                  "--give-item", "520,1,20", "--give-item", "532,1,25",
                  "--teleport", "1,-83.3,-6.8,57.913,-90", "--bed-use", "WP_LD_Trigg_REST,1.5",
                  "--input", "420 .", "--every", "6000", "--flow")
        assert "save: slept at a bed" in out, "no bed save"
        path = folder / "save" / "ZombiU_data_0"
        raw = bytearray(path.read_bytes())
        profile, _ = parse_node(bytes(raw), 16)
        xp = child(child(child(child(profile, "player"), "state"), "xp"), "weaponsXP")
        saved = [v for v, _ in xp.elements()]
        print(f"saved weaponsXP: {saved}")
        assert saved == [0] * 6, "the save's xp isn't the six categories' zeros"
        struct.pack_into("<I", raw, xp.elements()[0][1], 4)
        size = len(raw) - 16
        struct.pack_into("<I", raw, 4, sum(struct.unpack_from(f"<{size // 4}I", raw, 16)) & 0xFFFFFFFF)
        path.write_bytes(raw)
        out = run(folder, "--continue", "0", "--give", "WPN_HandGunBrowningMP_Entity",
                  "--input", "700 .;1 Tab;100 .;1 V;60 .;1 V;60 .;1 V;60 .;1 V;90 .", "--every", "6000", "--hud")
    assert "save: continued slot 0" in out, "the save didn't continue"
    notices = re.findall(r'(\d+) +[\d.]+ hud 2 displayHUDWeaponLevelEvent\("(\d)", "(\d+)", "(\d+)", "(\d)"\)', out)
    print("notices: " + ", ".join(f"{s},{c},{l},{k} at {f}" for f, s, c, l, k in notices))
    assert [n[1:] for n in notices] == [("0", "1", "0", "0"), ("0", "1", "4", "0"), ("1", "0", "1", "0")], \
        "the notices aren't the lowered state's and the handguns' level 1"
    titles = re.findall(r'hud 2 CarouselSetIconEvent\([^)]*"(\d+ - [^"]*)"\)', out)
    assert titles and titles[-1] == "5 - MY SKILLS", f"the carousel isn't on the skills: {titles[-1:]}"
    lines = re.findall(r'hud 2 updateWeaponLevelEvent\("(\d)", "([^"]*)", "(\d)", "(\d+)", "(-?\d+)", "(\d+)"\)', out)
    print("lines: " + ", ".join(f"{n} {name} level {lv} next {p}" for n, name, _, lv, p, _ in lines))
    assert [n for n, *_ in lines] == [str(i) for i in range(6)], "not the six categories"
    assert lines[0][3] == "1" and all(l[3] == "0" for l in lines[1:]), "the levels aren't the save's"
    assert all(l[2] == l[0] and l[5] == "1" for l in lines), "the lines' index or step_Almost"
    print("ok  the save's xp, the handguns' level 1 on the HUD's notice, the six categories' lines")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
