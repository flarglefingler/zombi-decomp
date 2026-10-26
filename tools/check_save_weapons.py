#!/usr/bin/env python3
"""C4 and mounted-gun interactions and fresh-process persistence, in scratch saves."""

from pathlib import Path
import re
import sys
import tempfile

from check_saves import DATA, HEADLESS, ZOMBI, child, read_save, run, value


def world_record(profile, map_id, collection, owner):
    world = next(world for world in child(profile, "worlds").children
                 if value(child(world, "mapId"), "m_value") == map_id)
    return next(record for record in child(world, collection).children
                if value(child(record, "aiRef"), "ownerKey") == owner)


def c4(folder):
    # Front Swamp's shipped wall has a five-second fuse. Inventory item 512 is C4.
    # 0x10184240 starts the fuse; 0x10184500 explodes; 0x101BFAA0 records explosed.
    wog = "M04M05_FrontSwampSASStoFrontSwamp"
    start = "-164.0,-50.6,-6.157,196"
    result = run(folder, "--wog", wog, "--start", start, "--profile", "rebirth",
                 "--give-item", "512,1,60", "--input", "120 .;1 E;720 .",
                 "--paf", "0x1008001,1000,9", "--paf-count", "1",
                 "--c4", "--every", "30", "--flow", "--interact", "--sound")
    samples = [line for line in result.splitlines() if " c4 " in line]
    assert samples, "C4 diagnostics missing"
    assert any("exploded 0" in line and "available 0" in line and "timer 4." in line for line in samples), "C4 not planted"
    assert any("exploded 1" in line and "collision 0" in line for line in samples), "wall not destroyed"
    profile = read_save(folder, "ZombiU_data_0", 2)
    wall = world_record(profile, 2, "C4Walls", 0x5F10C6E0)
    assert value(wall, "explosed") == 1, "C4 wall record not written"
    resumed = run(folder, "--continue", "0", "--wog", wog, "--start", start,
                  "--input", "90 .", "--c4", "--every", "30", "--interact")
    samples = [line for line in resumed.splitlines() if " c4 " in line]
    assert samples and all("exploded 1" in line and "charge 0" in line and "collision 0" in line
                           for line in samples), "C4 wall rebuilt on continue"
    print("ok  C4: plant, fuse, explosion, disabled wall collision, saved record and continue")


def mounted(folder):
    # Front Gates M2: 297 rounds, ten shots, then a 90-round type-110 stack.
    # Clear the nearest attacker so a punch cannot interrupt the reload animation.
    # 0x1020B7A0 writes ammunition when application 19 closes; 0x1020B220 reads on opening.
    wog = "M04M05_FrontGatestoFrontGatesSASshelter"
    start = "0.1,28.27,-0.09,201.36"
    result = run(folder, "--wog", wog, "--start", start, "--profile", "rebirth",
                 "--give-item", "110,90,0", "--zpaf", "0x100032,1000,6,6,0.1,0.05,20",
                 "--input", "90 .;1 E;30 LMB;1 R;360 .;1 Q;420 .",
                 "--paf", "0x1008001,1000,11", "--paf-count", "1",
                 "--mounted", "--drc", "--flow", "--inventory", "--every", "60")
    assert re.search(r"mounted DA9006BB .*ammo 287\b", result), "mounted shots did not consume ammunition"
    assert re.search(r"mounted DA9006BB .*ammo 377\b", result), "mounted reload did not add 90 rounds"
    assert re.search(r"drc ready 1 current 19\b", result), "mounted application never opened"
    assert re.search(r"drc ready 1 current 11\b", result), "Q did not close the application"
    record = world_record(read_save(folder, "ZombiU_data_0", 2), 2, "mountedWeapons", 0xDA9006BB)
    assert value(record, "ammoRemaining") == 377, "mounted ammunition not saved"
    resumed = run(folder, "--continue", "0", "--wog", wog, "--start", start,
                  "--input", "60 .;1 E;60 .", "--mounted", "--drc", "--every", "30")
    assert re.search(r"mounted DA9006BB .*ammo 377\b", resumed), "mounted ammunition not restored on use"
    print("ok  mounted gun: fire, inventory reload, Q exit, saved ammunition and continue")


def raven(folder):
    # A mounted-gun target uses GPE_Raven's dead flag, not an Actor health field.
    # Exercise the same paf/death/ground/pickup path on a shipped M02 bird.
    result = run(folder, "--wog", "M02_SupermarketSAS1", "--profile", "rebirth",
                 "--teleport", "0.3,-114,67.03,0.2,270",
                 "--teleport", "4,-94.64,66.5,0.2,90",
                 "--opaf", "9D9006B1,0x101,10,1,5",
                 "--input", "420 .;20 . 0,10;30 .;120 E;60 .",
                 "--interact", "--inventory", "--every", "600")
    assert 'interact prompt "PICK UP"' in result, "dead raven was not offered for pickup"
    assert re.search(r"inventory nb .*211 1/1", result), "raven pickup did not grant item 211"
    print("ok  raven: paf, duplicated corpse, fall, ground contact and animal pickup")


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and set ZD_ZOMBI/ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-save-weapons-") as scratch:
        c4(Path(scratch) / "c4")
        mounted(Path(scratch) / "mounted")
        raven(Path(scratch) / "raven")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError, StopIteration) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
