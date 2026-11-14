#!/usr/bin/env python3
"""The Nursery's hack door stays unlocked in the Revisit worlds (docs/gpe/doors.md 11.4, 11.8).

`GPE_Door_PrepperDoor` (`AFD0B96C`, `BrkLnNur_Topo_LD`) is a type-10 lock the Prepper hacks after the scanner
tags it: in M12 only once the medicine is held (`SEQ_DIAL_Endure` sequence 8), then 5 s plus the lock's
`Test_Timer` of 90 s while the horde comes. The Revisit states (mission 13 on, `REVISIT_NIGHT_NurserySAS1`
and its `toNursery` streaming state) have no `M12_LD`, so nothing scans the door again; the exe keeps it
open to the player through the save's per-map door record (map 3: the lock's release bit, written when the
hack is armed, `0x1016D120` -> `0x101BFB20`, and when it ends). Part 1 does the whole walk through the
game's own flow (the scan, the hack, mission 13, the Gas Station's airlock `SynchroLoading` into
`REVISIT_NIGHT_NurserySAS1`, the `DynLoading` into `...toNursery`), part 2 the same through a bed's save
file and a fresh process, then opens the door with E. Uses the installed Data and temporary save and config
folders; nothing enters the repo. The player is in God mode (`ZD_CHEATS=god`) so the horde doesn't end the walk.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT, child, read_save, value
from check_save_weapons import world_record
from zombi_app import HEADLESS

DOOR = "GPE_Door_PrepperDoor.obj"
KEY = 0xAFD0B96C
NURSERY_MAP = 3

# the player stands 2.3 m from the door on the Gas Station side's corridor, looking at its leaf; the scan
# needs the leaf's point within the 0.08 view circle (the view turned up a little: the mouse's 0,-4)
AT_DOOR = "-159.97,228.15,-4.25,248"
# the Gas Station's airlock `GPE_DoorSAS_LoadingSewer` (M11_GasStationSAS1toGasStation), E from its front
AT_AIRLOCK = "-72.6,78.8,-3.3,270"
# the Nursery's corridor, where the player looks at the door again
AT_CORRIDOR = "-159.97,228.15,-4.25,254"


def run(folder, *args, trace=True):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"), "ZD_CHEATS": "god"}
    if trace:
        env["ZD_DOOR_SAVE_TRACE"] = "1"
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True, errors="backslashreplace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, f"ZOMBI --headless exit {result.returncode}: {result.stderr[-1500:]}"
    return result.stdout, result.stderr


def door_rows(log, kind):
    return [line for line in log.splitlines() if f"door {kind} {DOOR}" in line]


def lines_after(log, marker):
    assert marker in log, f"{marker!r} is not in the log"
    return log[log.index(marker):]


def check_walk(folder):
    log, trace = run(folder, "--wog", "M12_NurserySAS1toNursery", "--drc-level", "2,10",
                     "--mission", "activate,12,4,0.1", "--give-item", "505,1,5",
                     "--teleport", "0.3," + AT_DOOR,
                     "--mission", "validate,12,4,100", "--mission", "activate,13,1,101",
                     "--area-change", "REVISIT_NIGHT_GasStationSAS1,4,105",
                     "--teleport", "108," + AT_AIRLOCK, "--teleport", "118," + AT_CORRIDOR,
                     "--input", "60 .;40 c;3 c 0,-4;600 c;5797 .;3 E;1800 .",
                     "--every", "6000", "--scanner", "--doors", "--flow")
    assert f"scanner {DOOR} hack armed" in log, "the scan didn't arm the hack"
    assert f"scanner {DOOR} hacked" in log, "the hack didn't end"
    # the lock's release bit is written at the arming (the lock written off for the record) and at the end,
    # both into the Nursery's map
    # (the state is 0 closed, then 2 once the opened door (hacked from this side, so opening towards -1) is
    # recorded: the door's gates don't clear +0x680 here)
    writes = re.findall(r"door save write AFD0B96C map (\d+) state (\d+) released (0x\d+)", trace)
    assert len(writes) >= 2 and all(w[0] == str(NURSERY_MAP) and w[2] == "0x1" for w in writes), \
        f"the hack's records aren't the unlocked lock in map {NURSERY_MAP}: {writes}"
    assert writes[0][1] == "0", f"the arming's record isn't of the closed door: {writes[0]}"
    # the airlock's level change names the Nursery's map, whose record the door reads when it comes back
    assert re.search(r"flow level change: ADD19EB4, map 3, mode 5", log), "no airlock into the Revisit Nursery"
    revisit = lines_after(log, "loading REVISIT_NIGHT_NurserySAS1toNursery.wog loaded")
    listed = door_rows(revisit, "listed")
    locks = door_rows(revisit, "lock")
    assert listed and re.search(r"locks 1 on 0\b", listed[0]), f"the door comes up locked: {listed[:1]}"
    assert locks and re.search(r"type 10 active 0 on 0 ", locks[0]), f"the lock comes up on: {locks[:1]}"
    reads = re.findall(r"door save read AFD0B96C map (\d+) state (\d+) released (0x\d+)", trace)
    assert reads and reads[-1][0] == str(NURSERY_MAP) and reads[-1][2] == "0x1", \
        f"the door didn't read its record: {reads}"
    print("ok  hack armed and ended in map 3 (released 0x1); Gas Station airlock -> Revisit Nursery: the door "
          "reads its record and comes up with the lock off")


def check_continue(folder):
    # a bed's save: the Safe House's, reached by an area change, with the Nursery's door record in map 3; E shuts
    # the hacked door first (98 s, from beside its hinge), as the Revisit's player may have left it
    run(folder, "--wog", "M12_NurserySAS1toNursery", "--drc-level", "2,10",
        "--mission", "activate,12,4,0.1", "--give-item", "505,1,5", "--teleport", "0.3," + AT_DOOR,
        "--mission", "validate,12,4,100", "--mission", "activate,13,1,101",
        "--area-change", "REVISIT_SafeHouseRoomSASS,1,105", "--bed-use", "WP_LD_Trigg_REST,112",
        "--teleport", "96,-159.97,226.8,-4.25,248",
        "--input", "60 .;40 c;3 c 0,-4;600 c;5197 .;3 E;2200 .", "--every", "6000", "--doors", "--flow", trace=False)
    profile = read_save(folder, "ZombiU_data_0", 2)
    door = world_record(profile, NURSERY_MAP, "doors", KEY)
    assert value(door, "unlockedBlockers") == 1, "the bed's save lost the Nursery door's release bit"
    assert value(door, "state") == 0, "the door the player shut isn't saved closed"
    scanners = child(next(w for w in child(profile, "worlds").children
                          if value(child(w, "mapId"), "m_value") == NURSERY_MAP), "scannerPickables")
    assert any(value(s, "state") == 2 for s in scanners.children), "the door's analysed scan isn't saved"

    # a fresh process continues from it, takes the airlock into the Revisit Nursery and opens the door with E
    log, trace = run(folder, "--continue", "0", "--area-change", "REVISIT_NIGHT_GasStationSAS1,4,2",
                     "--teleport", "4," + AT_AIRLOCK, "--teleport", "30," + AT_CORRIDOR,
                     "--input", "300 .;3 E;1700 .;10 E;300 .", "--every", "6000", "--doors", "--flow",
                     "--interact")
    assert "save: continued slot 0" in log
    revisit = lines_after(log, "loading REVISIT_NIGHT_NurserySAS1toNursery.wog loaded")
    listed = door_rows(revisit, "listed")
    assert listed and re.search(r"state 6 enabled 1 locks 1 on 0\b", listed[0]), f"the door comes up locked: {listed[:1]}"
    assert re.search(r"door save read AFD0B96C map 3 state 0 released 0x1", trace), "no record read in map 3"
    states = [int(m[1]) for m in re.finditer(r"door state " + re.escape(DOOR) + r" state (\d+)", revisit)]
    assert states and states[0] == 10 and 12 in states, f"E didn't open the door: {states}"
    print("ok  bed save -> fresh process: the file holds the door's release bit and scan; the Revisit Nursery's "
          "door is unlocked and E opens it")


def check_device_write(folder):
    # The door hacking device (pad level 5) switches a card-lock door's locks off (0x101DB2D0 -> 0x10155F40), and
    # 0x10155F40 writes the door's record itself (0x10155FC8 -> 0x101BFB20) before the door's next update writes it
    # again from its locks' mask change (0x10152090): two records, both with the lock released. Written only at the
    # update, a scanned door whose update doesn't come before its state is left would be saved locked next to an
    # analysed scan, which the scanner never offers again: the Revisit's "locked, and can't be scanned" door
    log, trace = run(folder, "--wog", "REVISIT_NIGHT_GasStationtoGasStationSAS1", "--start", "-87.5,150.3,0.15,90",
                     "--input", "60 .;40 c;3 c 0,20;450 c", "--every", "60", "--scanner", "--doors", "--drc-level", "5,10")
    assert re.search(r"scanner GPE_Door_MetalGridCardLock\.obj \(type 0x16\) state 5", log), "the card door wasn't hacked"
    writes = re.findall(r"door save write AFD0ADAF map (\d+) state (\d+) released (0x\d+)", trace)
    assert len(writes) == 2 and all(w == ("4", "0", "0x1") for w in writes), \
        f"the device's unlock must write the door's record twice (at once and at the update), released: {writes}"
    print("ok  the door hacking device's unlock writes the card door's record at once (0x10155FC8), then at the update")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-door-revisit-") as scratch:
        base = Path(scratch)
        for name, check in (("walk", check_walk), ("continue", check_continue), ("device", check_device_write)):
            folder = base / name
            (folder / "config").mkdir(parents=True)
            check(folder)


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
