#!/usr/bin/env python3
"""Game-flow package 8: isolated Safe House bed/save/continue checks.

Uses the user's installed Data, stores save files under a temporary directory, and never
adds game data to the repository. Run after building zd_player.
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
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
WOG = "M01M02_SafeHouseRoomSASS"


def child(node, name):
    field = node.get(name)
    assert field is not None, f"save field missing: {name}"
    return field.children[0] if field.type == 0x20 and not field.is_array and field.children else field


def value(node, name):
    return child(node, name).value


def run(folder, *args, succeeds=True):
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT,
                            env={**os.environ, "ZD_SAVE_DIR": str(folder)},
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if (result.returncode == 0) != succeeds:
        raise AssertionError(f"zd_player exit {result.returncode}: {result.stderr[-2500:]}\n{result.stdout[-2500:]}")
    return result.stdout


def read_save(folder, name, version):
    data = (folder / name).read_bytes()
    magic, checksum, actual_version, size = struct.unpack_from("<4I", data)
    assert magic == 0x464D5453 and actual_version == version and size == len(data) - 16
    words = struct.unpack_from(f"<{size // 4}I", data, 16) if size >= 4 else ()
    assert checksum == sum(words) & 0xFFFFFFFF, f"{name}: checksum"
    node, end = parse_node(data, 16)
    assert end == len(data), f"{name}: reflection payload length"
    return node


def main():
    assert PLAYER.is_file(), f"build zd_player first: {PLAYER}"
    assert DATA.is_dir(), f"shipped Data missing: {DATA}"
    with tempfile.TemporaryDirectory(prefix="zd-save-check-") as tmp:
        folder = Path(tmp)
        first = run(folder, "--wog", WOG, "--start", "12.23,-12.30,55.5,0",
                    "--profile", "rebirth", "--input", "20 . 0,26;30 .;40 E;420 .",
                    "--give-item", "532,1,80", "--drc",
                    "--teleport", "2.5,-83.3,-6.8,57.913,-90",
                    "--bed-use", "WP_LD_Trigg_REST,3", "--flow", "--interact", "--inventory")
        assert "bed use WP_LD_Trigg_REST: done" in first
        assert "save: snapshot in memory" in first and "save: slept at a bed" in first
        assert re.search(r"inventory .*101 5/20", first), "ammunition pickup did not change inventory"
        assert "18:532/1" in first, "backpack pickup did not reach quest application"

        profile = read_save(folder, "ZombiU_data_0", 2)
        info = read_save(folder, "ZombiU_info_0", 2)
        global_node = read_save(folder, "ZombiU_global", 8)
        assert profile.hash and info.hash and global_node.hash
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
        missions = child(child(profile, "missionProgression"), "missions")
        assert missions.count >= 1, "mission progression not saved"
        backpack = child(child(child(profile, "player"), "questItemsState"), "backPackItem")
        assert value(backpack, "type") == 532 and value(backpack, "count") == 1

        resumed = run(folder, "--continue", "0", "--start", "12.23,-12.30,55.5,0",
                      "--input", "20 . 0,26;30 .;40 E;30 .", "--interact", "--inventory", "--drc", "--flow")
        assert "save: continued slot 0" in resumed
        assert re.search(r"inventory .*101 5/20", resumed), "inventory not restored"
        assert "PICK UP" not in resumed, "taken pickup returned after continue"
        assert "18:532/1" in resumed, "backpack not restored"
        print("ok  bed, STMF headers, inventory, pickup, sequence records and continue")

        # A completed sequence loaded from a profile must take 0x10248CA0's restore path
        # at init, before the normal script updates. This fixture changes only its saved
        # completion byte and recomputes 0xBC3420's STMF checksum.
        sequence_folder = folder / "sequence"
        sequence_folder.mkdir()
        for original in folder.glob("ZombiU_*"):
            shutil.copy(original, sequence_folder / original.name)
        record = child(world, "sequencerLDComplete").children[0]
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

        door_folder = folder / "door"
        door = run(door_folder, "--wog", WOG, "--start", "-77.5,11.156,57.922,0",
                   "--input", "30 .;2 E;580 .", "--teleport", "4,-83.3,-6.8,57.913,-90",
                   "--bed-use", "WP_LD_Trigg_REST,5", "--flow", "--doors", "--interact")
        assert "bed use WP_LD_Trigg_REST: done" in door
        saved_door = read_save(door_folder, "ZombiU_data_0", 2)
        saved_world = child(saved_door, "worlds").children[0]
        doors = child(saved_world, "doors")
        assert any(value(d, "state") == 2 for d in doors.children), "open door not saved"
        restored = run(door_folder, "--continue", "0", "--input", "2 .", "--doors")
        assert "save: continued slot 0" in restored
        assert re.search(r"GPE_Door_MetalClassicBlue.*state 12", restored), "open door not restored"
        print("ok  door state restored in a fresh process")

        # A late area change starts after the initial eight-second health gauge has faded.
        hud = run(folder / "hud", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                  "--start", "-34.17,-50.4,60.9,270",
                  "--input", "500 .;2 E;240 .;2 Enter;60 .", "--every", "500", "--flow", "--hud")
        hidden = hud.find("dps_healthBar.visible = 0")
        arrived = hud.rfind("flow enter 0x14")
        shown = hud.rfind("dps_healthBar.visible = 1")
        assert 0 <= hidden < arrived < shown, "health gauge did not return after area change"
        print("ok  health gauge returns after a late area change")

        # Files with a bad checksum must fail before a profile or a level is loaded.
        corrupt = folder / "corrupt"
        corrupt.mkdir()
        raw = bytearray((folder / "ZombiU_data_0").read_bytes())
        raw[20] ^= 1  # 0xBC3420 sums complete 32-bit words; trailing bytes are ignored
        (corrupt / "ZombiU_data_0").write_bytes(raw)
        bad = run(corrupt, "--continue", "0", succeeds=False)
        assert not bad
        print("ok  corrupt STMF rejected")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
