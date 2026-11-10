#!/usr/bin/env python3
"""Live world records through death, fresh-process continue and area round trips."""

from pathlib import Path
import re
import sys
import tempfile

from check_saves import DATA, HEADLESS, ZOMBI, child, read_save, run, value
from check_save_weapons import world_record


def cctv(folder):
    # M02's park is loaded by the doorway trigger before approaching its hub.
    # 0x10251620 writes the hub, 0x101C0220/0x101BE770 its per-map record;
    # the scanner's state is a separate record (0x101C0160/0x101BE5D0).
    result = run(folder, "--wog", "M02_SupermarketSAS1", "--profile", "rebirth",
                 "--drc-level", "2,10", "--mission", "activate,2,4,0.1",
                 "--teleport", "0.3,-130,61,-4.2,90",
                 "--teleport", "12,-114,67.03,0.2,270",
                 "--teleport", "16,-72.81,83.6,0.5,270",
                 "--input", "60 .;40 c;3 c 0,-10;257 c;300 .;120 .;40 c;160 c;14 c 0,-10;206 c;300 .;600 .",
                 "--paf", "0x1008001,1000,23", "--paf-count", "1",
                 "--scanner", "--ressources", "--flow", "--doors", "--every", "3000")
    assert "ressources scanned: 1" in result, "park CCTV scan did not finish"
    assert "flow enter 0x1b" in result, "death did not run its snapshot"
    profile = read_save(folder, "ZombiU_data_0", 2)
    hub = world_record(profile, 5, "hub", 0xEFD03D7E)
    assert value(hub, "scanned") == 1, "death lost the CCTV hub record"
    # Streaming doors still save blocker changes (0x10152090); +0x680 gates only
    # open/closed state writes. The completed scan sequence will not unlock again.
    door = world_record(profile, 5, "doors", 0xEFD03637)
    assert value(door, "unlockedBlockers") == 1, "death lost the warehouse entrance unlock"
    scanners = child(next(w for w in child(profile, "worlds").children
                          if value(child(w, "mapId"), "m_value") == 5), "scannerPickables")
    assert any(value(s, "state") == 2 for s in scanners.children), "completed scanner state missing"

    # The test driver invokes SynchroLoading's snapshot/levelChange path; no records
    # are edited. Return through the park's loader trigger and aim at the saved hub.
    resumed = run(folder, "--continue", "0", "--wog", "M02_SupermarketSAS1",
                  "--area-change", "M01M02_SafeHouseRoomSASS,1,2",
                  "--area-change", "M02_SupermarketSAS1toSupermarketEXT,5,6",
                  "--teleport", "8,-114,67.03,0.2,270",
                  "--teleport", "12,-72.81,83.6,0.5,270",
                  "--input", "780 .;40 c;14 c 0,-10;180 c;30 .",
                  "--scanner", "--ressources", "--flow", "--doors", "--minimap", "--every", "3000")
    (folder / "round-trip.log").write_text(resumed)
    assert resumed.count("area change ") == 2 and "not playing" not in resumed
    assert re.search(r"scanner PFB_GPE_CCTV_HUB_Park.*state 5", resumed), \
        "round-tripped hub did not restore its analysed state"
    returned = resumed.split("area change ")[-1]
    restored = returned.index("scanner PFB_GPE_CCTV_HUB_Park")
    registered = returned.index("minimap floor 0 added: LD_AI_MiniMap_ManagerLevel0.obj", restored)
    revealed = returned.index("minimap marker PFB_GPE_CCTV_HUB_Park", restored)
    assert registered < revealed and "minimap LD_AI_MiniMap_ManagerLevel0.obj rendered" in returned
    scanned = re.findall(r"ressources scanned:([^\n]*)", resumed)
    assert len(scanned) >= 4 and all(line.strip() == "1" for line in scanned[1:]), \
        f"scanned area lost during continue/streaming: {scanned}"
    doors = [line for line in resumed.splitlines()
             if "door listed " in line and " GPE_Door_WoodCardLocker($EFD).obj " in line]
    assert len(doors) >= 2 and all("enabled 1" in line and "locks 1 on 0" in line for line in doors), \
        "warehouse entrance relocked on continue/area return"
    print("ok  CCTV: scan, death, continue and area return preserve scan, map reveal and warehouse unlock")


def warehouse_exit(folder):
    # EFD042F9's saved sequence releases EFD04305 after the manhole is opened.
    # Use the actual application-30 mashing interaction, then save by dying.
    wog = "M02_SupermarketSASS"
    start = "-41.9,104.2,0.0,300"
    inputs = "30 .;20 0,12;5 .;1 e;40 .;" + "1 e;3 .;" * 32 + "600 ."
    result = run(folder, "--wog", wog, "--start", start, "--profile", "rebirth",
                 "--give-item", "520,1,0", "--give-item", "532,1,0", "--drc-level", "2,10",
                 "--input", inputs, "--paf", "0x1008001,1000,8", "--paf-count", "1",
                 "--macro-map", "--doors", "--seq", "--flow", "--every", "3000")
    (folder / "unlock.log").write_text(result)
    assert "flow enter 0x1b" in result, "warehouse death did not snapshot"
    record = world_record(read_save(folder, "ZombiU_data_0", 2), 5, "doors", 0xEFD04305)
    assert value(record, "unlockedBlockers") == 1, "manhole did not save the warehouse exit unlock"
    resumed = run(folder, "--continue", "0", "--wog", wog, "--start", start,
                  "--area-change", "M01M02_SafeHouseRoomSASS,1,2",
                  "--area-change", wog + ",5,6", "--input", "600 .",
                  "--doors", "--flow", "--every", "3000")
    (folder / "round-trip.log").write_text(resumed)
    doors = [line for line in resumed.splitlines()
             if "door listed " in line and " GPE_Door_WoodCardLocker($EFD)_0.obj " in line]
    assert len(doors) >= 2 and all("enabled 1" in line and "locks 1 on 0" in line for line in doors), \
        "warehouse exit relocked on continue/area return"
    print("ok  warehouse exit: manhole unlock survives death, continue and area return")


def ladder(folder):
    # Palace's type-3 ladder writes at the unfold callback (0x101751A0), then
    # restores both sliding objects and callback states from 0x10175250.
    wog = "M06_PalacetoPalaceSAS1"
    start = "-288.54,30.2,3.5,270"
    result = run(folder, "--wog", wog, "--profile", "rebirth", "--start", start,
                 "--input", "10 .;1 . 0,300;20 .;2 E;500 .",
                 "--paf", "0x1008001,1000,4", "--paf-count", "1",
                 "--ladders", "--flow", "--every", "10")
    assert "ladder AFD0B736 type 3 bottom 0 top-reach 0" in result
    assert "ladder AFD0B736 type 3 bottom 1 top-reach 1" in result
    record = world_record(read_save(folder, "ZombiU_data_0", 2), 9, "ladders", 0xAFD0B736)
    assert value(record, "unfold") == 1
    resumed = run(folder, "--continue", "0", "--wog", wog, "--start", start,
                  "--area-change", "M01M02_SafeHouseRoomSASS,1,2",
                  "--area-change", wog + ",9,6", "--input", "600 .",
                  "--ladders", "--placement", "GPE_Ladder_4mx3_UpOnly", "--every", "120")
    rows = [line for line in resumed.splitlines() if "ladder AFD0B736" in line]
    assert len(rows) >= 2 and all("bottom 1 top-reach 1" in line for line in rows)
    parts = [line for line in resumed.splitlines() if "placement GPE_Ladder_4mx3_UpOnly" in line]
    assert parts and all("at -288.5397,29.0987,-0.5000" in line for line in parts)
    print("ok  ladder: unfold, death record, continue and area round trip restore both parts and callbacks")


def spawner(folder):
    # 0x1023D7F0/0x1023D7B0: the saved spawner becomes dontRespawn from the
    # actor's death hook. The body need not be destroyed for this record to exist.
    wog = "M01M02_SafeHouseSUBtoSafeHouseSAS1"
    result = run(folder, "--wog", wog, "--profile", "rebirth",
                 "--zpaf", "0x100032,1000,6,6,0.5,0.05,20",
                 "--paf", "0x1008001,1000,7", "--paf-count", "1",
                 "--input", "720 .", "--zombie", "Hunged Man", "--flow", "--every", "720")
    profile = read_save(folder, "ZombiU_data_0", 2)
    record = world_record(profile, 1, "spawnerTemplates", 0xDAD0269C)
    assert value(record, "dontRespawn") == 1
    assert value(world_record(profile, 1, "activatorEvents", 0x87D1324B), "done") == 1
    tutorials = child(child(profile, "tutorials"), "content")
    assert any(value(child(t, "tutorialId"), "m_value") == 8 and value(t, "count") == 1
               for t in tutorials.children), "shown tutorial count not captured"
    resumed = run(folder, "--continue", "0", "--wog", wog,
                  "--area-change", "M01M02_SafeHouseRoomSASS,1,2",
                  "--area-change", wog + ",1,6", "--input", "720 .",
                  "--zombie", "Hunged Man", "--flow", "--every", "120")
    assert "status 2 actor -" in resumed, "dead spawner made another actor on continue"
    rows = [line for line in resumed.splitlines() if "zombie LD_Spawner_Scripted_Hunged Man.obj st" in line]
    assert len(rows) >= 3 and all(" st 2 " in line and "hp 0.0" in line for line in rows)
    assert resumed.count("area change ") == 2
    assert "tutorial shown:" not in resumed, "one-shot tutorial repeated after reload"
    print("ok  spawner: death callback, tutorial and activator records, no respawn on continue or area round trip")


def horde(folder):
    # M03's nine saved hordes each have one wave. 0x101719B0 writes completed
    # waves; 0x101BE0D0 returns a boolean and 0x10171940 restores that bit.
    wog = "M03M04_SafeHouseRoomSASS"
    run(folder, "--wog", wog, "--profile", "rebirth", "--start", "-74.01,10.3,57.91,0",
        "--mission", "activate,3,1,0.1", "--mission", "validate,3,1,0.2",
        "--zpaf", "0x100032,1000,6,6,16,1,40", "--input", "3600 .",
        "--paf", "0x1008001,1000,54", "--paf-count", "1", "--every", "3600")
    profile = read_save(folder, "ZombiU_data_0", 2)
    world = next(w for w in child(profile, "worlds").children if value(child(w, "mapId"), "m_value") == 1)
    records = child(world, "hordes").children
    assert len(records) == 9 and all(value(r, "state") == 1 for r in records)
    resumed = run(folder, "--continue", "0", "--wog", wog,
                  "--area-change", "M01M02_SafeHouseSUBtoSafeHouseSAS1,1,2",
                  "--area-change", wog + ",1,6", "--input", "600 .",
                  "--seq", "--flow", "--every", "600")
    (folder / "horde-continue.log").write_text(resumed)
    assert "horde " in resumed and "wave 0 finished" in resumed
    assert not re.search(r"horde .*wave 0 enemy", resumed), "completed horde spawned again"
    print("ok  hordes: nine wave records through death, continue and area round trip without spawning")

def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and set ZD_ZOMBI/ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-save-records-") as scratch:
        cctv(Path(scratch) / "cctv")
        warehouse_exit(Path(scratch) / "warehouse-exit")
        ladder(Path(scratch) / "ladder")
        spawner(Path(scratch) / "spawner")
        horde(Path(scratch) / "horde")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError, StopIteration) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
