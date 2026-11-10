#!/usr/bin/env python3
"""M14's raised spawn rooms: their zombies take the authored drop links, also after an arena death."""

from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M14_ChurchCircustoChurchCatacombs"
PREFIX = "AI_ZombSpawner_Circus_"
ENTRY = ("--wog", WOG, "--start", "99.5,12,-0.6,270", "--profile", "rebirth",
         "--give-item", "532,1,0", "--give-item", "520,1,0", "--give-item", "3,5,0",
         "--give-item", "103,12,0", "--mission", "activate,14,1,0.1",
         "--teleport", "2,113.178,12.096,-0.6,270")
LOGS = ("--flow", "--seq", "--every", "30", "--zombie", "Circus_")
# Where the player waits once the wave under test spawns: the arena's middle.
WAIT = (108.0, 12.0)
# The kit's drop actions (BunnyActor 0x10097020, link type 8): NAVLINK_ENTER and its two variants,
# NAVLINK_FALL and its two, NAVLINK_RECEPT.
ENTER, FALL, LANDING = {516, 517, 518}, {512, 513, 514}, 515
CENTRAL, SIDE = 6.0, 4.0  # the rooms' floors; the arena below them is at 0.05 and -0.6


def zombie(log, name):
    """(frame, x, y, z, health) rows and every action the named spawner's zombie showed."""
    key = re.escape(PREFIX + name + ".obj")
    rows = [(int(f), float(x), float(y), float(z), float(hp)) for f, x, y, z, hp in re.findall(
        rf"^\s*(\d+)\s+\S+ zombie {key} st 0 at ([-\d.]+),([-\d.]+),([-\d.]+) .*? hp (\S+)", log, re.M)]
    actions = {int(a) for a in re.findall(rf"zombie {key} (?:st 0 at .*? )?act (-?\d+) ", log)}
    return rows, actions


def check_drop(log, name, room, after=0):
    rows, actions = zombie(log, name)
    rows = [row for row in rows if row[0] >= after]
    assert rows, f"{name}: never spawned"
    spawn = rows[0]
    assert abs(spawn[3] - room) < 0.05, f"{name}: spawned at {spawn}, not in its room"
    assert all(hp == spawn[4] for *_, hp in rows), f"{name}: took damage; this check injects none"
    floor = next((row for row in rows if row[3] < 0.2), None)
    assert floor, f"{name}: never left its room, last at {rows[-1]}"
    assert floor[0] - spawn[0] <= 600, f"{name}: took {(floor[0] - spawn[0]) / 60:.1f} s to reach the floor"
    assert actions & ENTER and actions & FALL and LANDING in actions, f"{name}: no drop link actions in {sorted(actions)}"
    near = next((row for row in rows if row[3] < 0.2 and
                 (row[1] - WAIT[0]) ** 2 + (row[2] - WAIT[1]) ** 2 < 3.5 ** 2), None)
    assert near and near[0] - spawn[0] <= 1500, f"{name}: did not come for the player, last at {rows[-1]}"
    return (floor[0] - spawn[0]) / 60, (near[0] - spawn[0]) / 60


def report(log, names_rooms, after=0):
    for name, room in names_rooms:
        check_drop(log, name, room, after)
        print(f"ok  {name}: enter, fall and landing, then to the player on the arena floor")


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-circus-drop-") as scratch:
        root = Path(scratch)
        # The hits end before the wave under test spawns: its zombies are never damaged.
        pistol = "540 .;1 . 0,65;20 .;3 E;"
        waves = ("--teleport", "8,99.5,12,-0.6,270", "--teleport", "20,108,12,-0.6,90")

        second = run(root / "second", *ENTRY, *waves, "--zpaf", "0x100032,10000,6,6,12,0.3,12",
                     "--input", pistol + "1500 .", *LOGS)
        assert "seq SEQ_ActivateAllNavlinks.obj all complete" in second, "the arena's links were not applied"
        report(second, (("Church_5", CENTRAL), ("Church_Explosif_0", CENTRAL)))

        third = run(root / "third", *ENTRY, *waves, "--zpaf", "0x100032,10000,6,6,12,0.3,20",
                    "--input", pistol + "2200 .", *LOGS)
        assert "seq SEQ_Zone1_3emeVague.obj all complete" in third
        report(third, (("Church_5($53D)", CENTRAL), ("Church_Explosif_1", CENTRAL),
                       ("Church_7", SIDE), ("Church_8", SIDE)))
        print("ok  first visit: the second and third waves leave the raised rooms by their drop links")

        # A death in the arena keeps the level state: WOR_Reinit. The link objects are unapplied
        # again, so SEQ_ActivateAllNavlinks has to run a second time for the links to exist.
        rebirth = run(root / "rebirth", *ENTRY, "--paf", "0x1008001,1000,6", "--paf-count", "1",
                      "--teleport", "40,113.178,12.096,-0.6,270", "--teleport", "46,99.5,12,-0.6,270",
                      "--teleport", "58,108,12,-0.6,90", "--zpaf", "0x100032,10000,6,6,50,0.3,20",
                      "--input", "600 .;2 Enter;2248 .;1 . 0,65;20 .;3 E;2400 .", *LOGS)
        assert "level change: ADD19F85, map 6, mode 2" in rebirth, "the arena death went to another map"
        after = rebirth.index("level change: ADD19F85, map 6, mode 2")
        assert "seq SEQ_ActivateAllNavlinks.obj all complete" in rebirth[:after]
        assert "seq SEQ_ActivateAllNavlinks.obj all complete" in rebirth[after:], \
            "the links' sequencer stayed off after the rebirth"
        frame = int(re.search(r"^\s*(\d+) flow level change", rebirth[after - 12:], re.M).group(1))
        report(rebirth, (("Church_5($53D)", CENTRAL), ("Church_Explosif_1", CENTRAL),
                         ("Church_7", SIDE), ("Church_8", SIDE)), after=frame)
        print("ok  arena death and rebirth: the reinitialised sequencer applies the links again")

        # The last wave's two central-room spawners (53D0039C, 53D0039F), applied as
        # SEQ_Zone2_2emeVague does (Exec_GaoControlFlagSet mode 1). The hits clear the three waves
        # before them and the bus side's first three, and end 1.8 s before these two spawn.
        final = run(root / "final", *ENTRY, *waves, "--zpaf", "0x100032,10000,6,6,12,0.3,44",
                    "--obj-apply", "0x53D0039C,1,27", "--obj-apply", "0x53D0039F,1,27.5",
                    "--input", pistol + "2700 .", *LOGS)
        assert "seq ACT_LiftDoor_Stage2.obj all complete" in final
        report(final, (("Final($53D)_0", CENTRAL), ("Final($53D)_1", CENTRAL)))
        print("ok  the final wave's plain and explosive zombies drop from the central room")


if __name__ == "__main__":
    main()
