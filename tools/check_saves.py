#!/usr/bin/env python3
"""Game-flow package 8: isolated Safe House bed/save/continue checks.

Uses the user's installed Data, stores save files under a temporary directory, and never
adds game data to the repository. Run after building ZOMBI.app.
"""

import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

from zombi.reflection import parse_node


ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI
WOG = "M01M02_SafeHouseRoomSASS"


def child(node, name):
    field = node.get(name)
    assert field is not None, f"save field missing: {name}"
    return field.children[0] if field.type == 0x20 and not field.is_array and field.children else field


def value(node, name):
    return child(node, name).value


def run(folder, *args, succeeds=True):
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT,
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
                            text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if (result.returncode == 0) != succeeds:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}\n{result.stdout[-2500:]}")
    return result.stdout


def read_save(folder, name, version):
    data = (folder / name).read_bytes()
    magic, checksum, actual_version, size = struct.unpack_from("<4I", data)
    assert magic == 0x464D5453 and actual_version == version and size == len(data) - 16
    words = struct.unpack_from(f"<{size // 4}I", data, 16) if size >= 4 else ()
    assert checksum == sum(words) & 0xFFFFFFFF, f"{name}: checksum"
    # 0xBB34A0: class kind 1, no field attributes. Resource roots use kind 2;
    # the former host writer incorrectly reused that descriptor for save records.
    assert struct.unpack_from("<I", data, 20)[0] == 0x420, f"{name}: save root descriptor"
    node, end = parse_node(data, 16)
    assert end == len(data), f"{name}: reflection payload length"
    return node


def main():
    assert ZOMBI.is_file(), f"build ZOMBI.app first: {ZOMBI}"
    assert DATA.is_dir(), f"shipped Data missing: {DATA}"
    with tempfile.TemporaryDirectory(prefix="zd-save-check-") as tmp:
        folder = Path(tmp)
        first = run(folder, "--wog", WOG, "--start", "-77.5,11.156,57.922,0",
                    "--profile", "rebirth", "--input", "90 .;2 E;64 .;20 . 0,26;30 .;40 E;420 .",
                    "--give-item", "532,1,228", "--drc",
                    "--teleport", "2.6,12.23,-12.30,55.5,0",
                    "--teleport", "4.5,-83.3,-6.8,57.913,-90",
                    "--bed-use", "WP_LD_Trigg_REST,5", "--flow", "--interact", "--inventory", "--doors")
        assert "bed use WP_LD_Trigg_REST: done" in first
        assert "save: snapshot in memory" in first and "save: slept at a bed" in first
        assert re.search(r"inventory .*101 5/20", first), "ammunition pickup did not change inventory"
        assert "18:532/1" in first, "backpack pickup did not reach quest application"

        profile = read_save(folder, "ZombiU_data_0", 2)
        info = read_save(folder, "ZombiU_info_0", 2)
        global_node = read_save(folder, "ZombiU_global", 8)
        assert profile.hash and info.hash and global_node.hash
        # 0x101C7450's linked registrations are written in reverse by 0xBB34A0.
        assert info.children[0].hash == child(info, "reserved2").hash
        assert info.children[-1].hash == child(info, "version").hash
        assert child(info, "score").type == 6, "ProfileInfo.score is a u32"
        options = child(global_node, "options")
        assert child(options, "keyBindings").count == 165, "PC fixed key-binding storage"
        characters = child(child(profile, "playerManager"), "characters")
        assert characters.type == 0x20, "CharacterSave must be a struct vector"
        state = child(child(profile, "player"), "state")
        assert value(state, "health") == 100.0
        inventory_items = child(child(state, "inventoryLayout"), "items").children
        assert any(value(item, "type") in (0x1F6, 0x1F7) and value(item, "count") == 99
                   for item in inventory_items), "bed did not refill the saved torch"
        assert value(state, "loadedWog") != 0
        assert value(child(state, "loadedMapId"), "m_value") == 1
        worlds = child(profile, "worlds")
        assert worlds.count == 1
        world = worlds.children[0]
        assert child(world, "sequencerLDComplete").count >= 1
        pickups = child(world, "pickableObjects")
        assert any(value(p, "taken") for p in pickups.children), "taken pickup not saved"
        doors = child(world, "doors")
        assert any(value(d, "state") == 2 for d in doors.children), "open door not saved"
        missions = child(child(profile, "missionProgression"), "missions")
        assert missions.count >= 1, "mission progression not saved"
        backpack = child(child(child(profile, "player"), "questItemsState"), "backPackItem")
        assert value(backpack, "type") == 532 and value(backpack, "count") == 1
        # the items seen and the weapons' perks (0x1019A5C0): 0x70 weapon states, the rebirth loadout's
        # pistol (1) and its ammunition (101, seen with it and picked up) known
        weapons = child(child(child(profile, "player"), "weaponProgression"), "weapons")
        assert weapons.count == 0x70, "weapon progression not saved"
        known = {value(w, "weaponType") for w in weapons.children if value(w, "known")}
        assert 1 in known and 101 in known, f"items seen not saved: {sorted(known)}"
        # The GamePad's macro map's record (rabbids_save::MacromapState, 0x10214E90): the Safe House
        # (level 0) visited and, slept at its bed (0x100F5150 -> 0x10215A10(20)), its shelter; the
        # summary's visitedLevelParts, a bit per visited level (0x101BF100)
        macromap = child(child(profile, "player"), "macromapState")
        parts = [v for v, _ in child(macromap, "visibleLevelParts").elements()]
        shelters = [v for v, _ in child(macromap, "visibleShelter").elements()]
        assert len(parts) == 20 and parts[0] == 1, f"macro map's visited levels not saved: {parts}"
        assert len(shelters) == 20 and shelters[0] == 1, f"macro map's shelters not saved: {shelters}"
        assert value(macromap, "currentShelter") == 0, "macro map's shelter not saved"
        assert value(info, "visitedLevelParts") & 1, "profile summary's visited level parts"

        resumed = run(folder, "--continue", "0", "--start", "12.23,-12.30,55.5,0",
                      "--input", "20 . 0,26;30 .;40 E;30 .", "--interact", "--inventory", "--drc", "--flow", "--doors",
                      "--macro-map")
        assert "save: continued slot 0" in resumed
        assert re.search(r"macro map .*visited 00001 sewers [0-9A-F]+ shelters 00001 shelter 0 ", resumed), \
            "macro map's state not restored (0x101BE380 -> 0x10214A30)"
        assert re.search(r"inventory .*101 5/20", resumed), "inventory not restored"
        assert "PICK UP" not in resumed, "taken pickup returned after continue"
        assert "18:532/1" in resumed, "backpack not restored"
        assert re.search(r"GPE_Door_MetalClassicBlue.*state 12", resumed), "open door not restored"
        print("ok  bed, STMF headers, door, inventory, pickup, sequence records, the macro map and continue")

        # A completed sequence loaded from a profile must take 0x10248CA0's restore path
        # at init, before the normal script updates. This fixture changes only its saved
        # completion byte and recomputes 0xBC3420's STMF checksum.
        sequence_folder = folder / "sequence"
        sequence_folder.mkdir()
        for original in folder.glob("ZombiU_*"):
            shutil.copy(original, sequence_folder / original.name)
        # Safe House M01's walkthrough sequencer, keyed by its level object. The door-first
        # route records other sequencers ahead of it, so select by ownerKey rather than order.
        record = next(r for r in child(world, "sequencerLDComplete").children
                      if value(child(r, "aiRef"), "ownerKey") == 0x51114874)
        completion = child(record, "complete")
        raw = bytearray((sequence_folder / "ZombiU_data_0").read_bytes())
        assert raw[completion.off] == 0
        raw[completion.off] = 1
        size = len(raw) - 16
        words = struct.unpack_from(f"<{size // 4}I", raw, 16)
        struct.pack_into("<I", raw, 4, sum(words) & 0xFFFFFFFF)
        (sequence_folder / "ZombiU_data_0").write_bytes(raw)
        replay = run(sequence_folder, "--continue", "0", "--input", "3 .", "--seq")
        assert "B0 seq SEQ_Walkthrough_Mission_01.obj all complete" in replay, "sequence did not restore at init"
        print("ok  saved sequencer completion replayed at init")

        # A late area change starts after the initial eight-second health gauge has faded.
        hud = run(folder / "hud", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                  "--start", "-34.17,-50.4,60.9,270",
                  "--input", "500 .;2 E;240 .;2 Enter;60 .", "--every", "500", "--flow", "--hud")
        hidden = hud.find("dps_healthBar.visible = 0")
        arrived = hud.rfind("flow enter 0x14")
        shown = hud.rfind("dps_healthBar.visible = 1")
        assert 0 <= hidden < arrived < shown, "health gauge did not return after area change"
        print("ok  health gauge returns after a late area change")

        # A valid guest copy on disk is still off limits to an offline campaign.
        guest_copy = folder / "ZombiU_data_2"
        guest_copy.write_bytes((folder / "ZombiU_data_0").read_bytes())
        run(folder, "--continue", "2", "--input", "3 .", succeeds=False)
        assert guest_copy.read_bytes() == (folder / "ZombiU_data_0").read_bytes()
        print("ok  single-player cannot continue from the co-op guest slot")

        # Files with a bad checksum must fail before a profile or a level is loaded.
        corrupt = folder / "corrupt"
        corrupt.mkdir()
        raw = bytearray((folder / "ZombiU_data_0").read_bytes())
        raw[20] ^= 1  # 0xBC3420 sums complete 32-bit words; trailing bytes are ignored
        (corrupt / "ZombiU_data_0").write_bytes(raw)
        bad = run(corrupt, "--continue", "0", succeeds=False)
        assert not bad
        print("ok  corrupt STMF rejected")

        # A saved loot container (m_Save, 0x101BFBD0 at the close, 0x101BE180 at the init): the
        # Safe House badge locker taken empty, a bed save, and the locker still empty after a
        # fresh-process continue.
        loot = folder / "loot"
        looted = run(loot, "--wog", WOG, "--profile", "rebirth", "--give-item", "532,1",
                     "--teleport", "0.5,4.318,-20.2,60.932,-90",
                     "--input", "60 .;6 E;200 .;6 E;100 .;2 Tab;240 .;600 .",
                     "--teleport", "8,-83.3,-6.8,57.913,-90", "--bed-use", "WP_LD_Trigg_REST,8.5",
                     "--loot", "CasierHaut", "--flow", "--drc")
        assert "save: slept at a bed" in looted
        assert re.search(r"loot GPE_Loot2_CasierHaut_Base.*looted 0 items$", looted, re.M), "badge not taken"
        world = child(read_save(loot, "ZombiU_data_0", 2), "worlds").children[0]
        records = child(world, "lootInventories").children
        locker = [r for r in records if value(child(r, "aiRef"), "ownerKey") == 0xDAD02071]
        assert locker and not child(child(locker[0], "inventory"), "items").children, "empty locker not saved"
        resumed = run(loot, "--continue", "0", "--input", "30 .", "--loot", "CasierHaut", "--flow", "--drc")
        assert "save: continued slot 0" in resumed
        assert not re.search(r"loot GPE_Loot2_CasierHaut_Base.* items 523:1", resumed), "locker refilled after continue"
        print("ok  a looted container stays empty after a save and continue")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
