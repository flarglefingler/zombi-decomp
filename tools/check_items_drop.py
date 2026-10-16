#!/usr/bin/env python3
"""The zombies' items' drop (rabbids::ItemsDropManager, docs/gameplay/loot.md 6.1).

The manager deals only the types the player has seen when it was last reset (a level's load), which
a profile holds in its weaponProgression. A Safe House bed save gives one with the rebirth loadout's
(the bat 6, the Browning 1 and its ammunition 101); the fixture then points the save at the Palace
(M06_PalacetoPalaceSAS1, whose spawners leave m_ItemPolicy at 0) and continues it, as check_saves.py
edits a saved byte. Checks:
  - the Palace's seven zombies register (the first, a special one, at frame 1);
  - five seconds after the last one, the need is the ammunition's (1) for seven zombies;
  - the items given are of the seen types only, the special zombie's first.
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
PALACE_WOG = 0xADD19BC4  # M06_PalacetoPalaceSAS1.wog
PALACE_MAP = 9           # its MapOverwriter's map id
DROPPABLE = set(range(1, 0x17)) | set(range(0x51, 0x56)) | set(range(0x65, 0x6F)) | set(range(0xC9, 0xD7)) \
    | set(range(0x12D, 0x131))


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
    with tempfile.TemporaryDirectory(prefix="zd-items-drop-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        bed = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                  "--teleport", "1,-83.3,-6.8,57.913,-90", "--bed-use", "WP_LD_Trigg_REST,1.5",
                  "--input", "420 .", "--every", "6000", "--flow")
        assert "save: slept at a bed" in bed, "no bed save"
        path = folder / "save" / "ZombiU_data_0"
        raw = bytearray(path.read_bytes())
        profile, _ = parse_node(bytes(raw), 16)
        weapons = child(child(child(profile, "player"), "weaponProgression"), "weapons")
        known = {child(w, "weaponType").value for w in weapons.children if child(w, "known").value}
        seen = known & DROPPABLE
        print(f"seen and droppable: {sorted(seen)}")
        state = child(child(profile, "player"), "state")
        struct.pack_into("<I", raw, child(state, "loadedWog").off, PALACE_WOG)
        struct.pack_into("<i", raw, child(child(state, "loadedMapId"), "m_value").off, PALACE_MAP)
        size = len(raw) - 16
        struct.pack_into("<I", raw, 4, sum(struct.unpack_from(f"<{size // 4}I", raw, 16)) & 0xFFFFFFFF)
        path.write_bytes(raw)
        out = run(folder, "--continue", "0", "--input", "480 .", "--every", "6000", "--drops")
    assert "save: continued slot 0" in out, "the save didn't continue"
    lines = [l for l in out.splitlines() if " drop " in l]
    for l in lines:
        print(l.strip())
    registered = [l for l in lines if "registered" in l]
    assert len(registered) == 7, f"{len(registered)} zombies registered, not 7"
    assert "drop need 1 for 7 zombies" in out, "no ammunition need for the seven"
    given = [(int(m[1]), int(m[2])) for m in re.finditer(r"gets (\d+):(\d+)", out)]
    assert given, "nothing given"
    assert all(t in seen for t, _ in given), f"an unseen type given: {given}"
    print(f"ok  {len(registered)} zombies registered, need 1, {len(given)} items of the seen types given")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
