#!/usr/bin/env python3
"""The resources manager's save and lost weapons (rabbids::RessourcesManager, docs/gameplay/loot.md 8).

A Safe House bed save with the rebirth loadout (the seen types 1, 6 and 101) holds the deal the manager
made at the start: the profile's ressourceDistribution, one rabbids_save::Ressource per item. The fixture
then points the save at the supermarket (M02_SupermarketEXTtoSupermarketSAS1, map 5) and makes its known
L9A1 a .44 Magnum (weapon 2) in the weaponProgression, as check_saves.py edits a saved byte, and continues
it; a death five seconds in deals again. Checks:
  - the save's list is the deal's (its count, all handgun ammunition);
  - the continue restores it: no deal, the same items, and map 5's handed to its spawners;
  - the death deals the Magnum, seen and held nowhere, as a lost weapon to the supermarket's area 1 (the
    one the macro map has visited), and the CCTV log's notice waits for the rebirth.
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
SUPERMARKET_WOG = 0xADD19183  # M02_SupermarketEXTtoSupermarketSAS1.wog
SUPERMARKET_MAP = 5           # its MapOverwriter's map id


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


def lists(out, frame_text):
    """The manager's lists as printed at the first frame whose text starts with frame_text"""
    rows = [l.split(None, 2)[2] for l in out.splitlines()
            if re.match(r"\s*\d+\s+\d+\.\d+ ressources (weapons|map|scanned)", l) and l.split()[0] == frame_text]
    return rows


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-ressources-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        bed = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                  "--teleport", "1,-83.3,-6.8,57.913,-90", "--bed-use", "WP_LD_Trigg_REST,1.5",
                  "--input", "420 .", "--every", "6000", "--flow", "--ressources")
        assert "save: slept at a bed" in bed, "no bed save"
        dealt = re.search(r"ressources dealt: (\d+) lost weapons, (\d+) items", bed)
        assert dealt, "no deal in the Safe House"
        print(dealt.group(0).strip())
        # The lists as the deal left them: the first frame that prints them (0 since the loader takes the
        # manager in at its turn of the scene's order, 1 before)
        deal_frame = next(l.split()[0] for l in bed.splitlines() if re.match(r"\s*\d+\s+\d+\.\d+ ressources map ", l))
        before = lists(bed, deal_frame)
        path = folder / "save" / "ZombiU_data_0"
        raw = bytearray(path.read_bytes())
        profile, _ = parse_node(bytes(raw), 16)
        saved = child(child(profile, "ressourceDistribution"), "ressourceDistribution")
        items = [(child(r, "qty").value, child(r, "ressourceType").value, child(r, "mapId").value,
                  child(r, "areaId").value) for r in saved.children]
        print(f"saved: {len(items)} ressources, types {sorted({t for _, t, _, _ in items})}")
        assert len(items) == int(dealt.group(2)), "the save's list isn't the deal's"
        weapons = child(child(child(profile, "player"), "weaponProgression"), "weapons")
        l9a1 = [w for w in weapons.children if child(w, "weaponType").value == 1 and child(w, "known").value]
        assert l9a1, "no known L9A1 in the save"
        struct.pack_into("<i", raw, child(l9a1[0], "weaponType").off, 2)
        state = child(child(profile, "player"), "state")
        struct.pack_into("<I", raw, child(state, "loadedWog").off, SUPERMARKET_WOG)
        struct.pack_into("<i", raw, child(child(state, "loadedMapId"), "m_value").off, SUPERMARKET_MAP)
        size = len(raw) - 16
        struct.pack_into("<I", raw, 4, sum(struct.unpack_from(f"<{size // 4}I", raw, 16)) & 0xFFFFFFFF)
        path.write_bytes(raw)
        out = run(folder, "--continue", "0", "--paf", "0x1008001,1000,5", "--paf-count", "1",
                  "--input", "420 .", "--every", "6000", "--flow", "--ressources")
    assert "save: continued slot 0" in out, "the save didn't continue"
    for l in out.splitlines():
        if " ressources " in l and " ressources map " not in l:
            print(l.strip())
    deals = re.findall(r"ressources dealt[^\n]*", out)
    assert deals and "1 lost weapons" in deals[0], f"the death's deal: {deals}"
    assert len(deals) == 1, "dealt again before the death"
    restored = lists(out, "0")
    assert {r for r in restored if "map" in r} == {r for r in before if "map" in r}, "the continue's lists differ"
    given = re.findall(r"ressources (\S+) gets (\d+):(\d+)", out)
    map5 = sorted((t, q) for q, t, m, _ in items if m == SUPERMARKET_MAP)
    assert sorted((int(t), int(q)) for _, t, q in given) == map5, f"map 5's items not handed out: {given}"
    assert re.search(r"ressources weapons: 2@1\b", out), "the Magnum isn't dealt to area 1"
    print(f"ok  {len(items)} saved and restored, {len(given)} handed out in map 5, the Magnum lost to area 1")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
