#!/usr/bin/env python3
"""M14 confiscation, authored waves/gate/cages, the button's camera, bag recovery and special rebirth.

Isolated state. The cages, the camera and the bars' block: docs/gameplay/flow/campaign.md 6.
"""

import math
from pathlib import Path
import re
import tempfile

from check_saves import child, read_save, run, value

WOG = "M14_ChurchCircustoChurchCatacombs"
ENTRY = ("--wog", WOG, "--start", "99.5,12,-0.6,270", "--profile", "rebirth",
         "--give-item", "532,1,0", "--give-item", "520,1,0", "--give-item", "3,5,0",
         "--give-item", "103,12,0", "--mission", "activate,14,1,0.1",
         "--teleport", "2,113.178,12.096,-0.6,270")
# What the arena route moves, with its authored rise in metres: the AI_Mover legs (0x10149370) and
# the cage events' CINA lists (CineEVT_RTC_Open_CG_*, 0x83AF50). None comes back.
MOVED = {"CG_FenceTowardsArena2": 4.5, "CG_TheFuckingGrille": 3.0, "CG_TheFuckingBackDoorGrille": 4.5,
         "CG_ZombiHauts_PlaqueMetal": -4.25, "CG_ZombiHauts_PlaqueMetal($53D)": -4.25,
         "CG_TheCage": 4.0, "CG_New_ZombiCage_0": 4.0, "CG_New_ZombiCage_1": 4.0, "CG_New_ZombiCage_7": 4.0,
         "CG_New_ZombiTiteCage": 4.0, "CG_New_ZombiTiteCage($53D)": 4.0}


def heights(text, name):
    """An object's placement heights, one per printed row."""
    return [float(z) for z in re.findall(
        rf"placement {re.escape(name)}\.obj .*?at [^,]+,[^,]+,([-\d.]+)", text)]


def stays(text, name, rise, tolerance=.005):
    """The object makes its whole rise, never moves back, and ends the run there."""
    z = heights(text, name)
    assert z, f"{name}: no placement"
    sign = 1 if rise > 0 else -1
    assert all(sign * (b - a) > -tolerance for a, b in zip(z, z[1:])), f"{name} moved back: {z}"
    moved = z[-1] - z[0]
    assert abs(moved - rise) < tolerance, f"{name} ends {moved:+.3f} m from its start, not {rise:+.2f}"


def rows(text, first, last):
    """The player rows of frames first..last: (frame, feet, eye, vertical field of view)."""
    found = []
    for line in text.splitlines():
        fields = line.split()
        if len(fields) < 17 or not fields[0].isdigit() or not first <= int(fields[0]) <= last:
            continue
        try:
            numbers = [float(x) for x in fields[:17]]
        except ValueError:
            continue
        found.append((int(numbers[0]), numbers[5:8], numbers[8:11], numbers[15]))
    return found


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-circus-") as scratch:
        root = Path(scratch)
        # Teleports select the authored arena and pickups; only the hits accelerate combat.
        # No sequencer status or gate flags are forced. The button ray fixture is below the
        # walkable floor: return to the known arena floor after pressing, before the next pickup.
        waves = run(root / "waves", *ENTRY, "--teleport", "8,99.5,12,-0.6,270",
                    "--teleport", "50,131.22,6.45,-0.6,90", "--teleport", "50.2,99.5,12,-0.6,270",
                    "--teleport", "55,137.389,14,-0.6,270",
                    "--zpaf", "0x100032,10000,6,6,12,0.3,130",
                    "--input", "540 .;1 . 0,65;20 .;3 E;2438 .;3 E;295 .;1 . 0,15;20 .;3 E;756 .;2 Enter;1100 .",
                    "--paf", "0x1008001,1000,64", "--paf-count", "1", "--flow",
                    "--every", "30", "--inventory", "--seq", "--sound", "--dialogs", "--missions",
                    "--placement", "CG_", "--view", "--render-params", "--loot", "MilitaryBox", "--interact")
        inventories = [line for line in waves.splitlines() if " inventory nb " in line]
        stripped = next(line for line in inventories if "naked 1" in line)
        assert "eq -1" in stripped and " | | " in stripped, stripped
        loot = [line for line in waves.splitlines() if "loot GPE_MilitaryBox03_Base($53D).obj" in line]
        assert "3:5" in loot[-1] and "103:12" in loot[-1], loot[-1]
        assert not re.search(r"items .*\b(?:1|6|502|503):", loot[-1]), loot[-1]
        assert any("naked 1" in line and "0:1 13/13" in line for line in inventories), "arena pistol not acquired"
        print("ok  confiscation: slots empty, weapons lowered; gun/ammo in the box, basic kit discarded")
        print("ok  the real pistol pickup equips while naked")

        for name in ("SEQ_Zone1_2emeVague", "SEQ_Zone1_3emeVague", "ACT_LiftDoor_Stage2",
                     "SEQ_Zone2_1ereVague", "SEQ_Zone2_2emeVague"):
            assert f"seq {name}.obj all complete" in waves, name
        gate = heights(waves, "CG_FenceTowardsArena2")
        assert gate and abs(max(gate) - min(gate) - 4.5) < .001, gate
        assert "sound VO_ACT2_M14_FD_24_KINGB_MEG_0009713.set" in waves, "Boris gate line did not play"
        print("ok  authored wave conditions open the bus gate 4.5 metres and play Boris's gate line")
        assert "sound GPE_FunnyCage_start.set" in waves, "final button did not start the cage"
        for name, rise in MOVED.items():
            stays(waves, name, rise)
        print(f"ok  the route's {len(MOVED)} gates, plates and cages make their whole move and stay there")

        # CineEVT_RTC_CBrkLnChurch_PrezButton, three seconds after the second area's waves: the
        # view leaves the survivor for the button's camera (a CAM_CinematicCamera), the bars'
        # block is applied, and the view comes back when the event ends.
        on = re.search(r"^\s*(\d+) flow cinematic camera bit on", waves, re.M)
        off = re.search(r"^\s*(\d+) flow cinematic camera bit off", waves, re.M)
        ready = re.search(r"^\s*(\d+) seq SEQ_Zone2_2emeVague.obj 1 complete", waves, re.M)
        assert on and off and ready and int(ready[1]) <= int(on[1]) < int(off[1]), "the button event did not run"
        during = rows(waves, int(on[1]) + 1, int(off[1]) - 1)
        after = rows(waves, int(off[1]) + 1, int(off[1]) + 60)
        assert len(during) >= 4 and after, "no player rows around the button event"
        for frame, feet, eye, fov in during:
            assert math.dist(eye, feet) > 25 and abs(fov - 36) < .01, f"frame {frame}: the view is still the survivor's"
        assert math.dist(during[0][2], (128.078, 9.150, 0.485)) < .01, during[0]
        assert math.dist(during[-1][2], (128.561, 9.550, 0.216)) < .02, during[-1]
        for frame, feet, eye, fov in after:
            assert math.dist(eye, feet) < 2 and abs(fov - 60) < .01, f"frame {frame}: the view did not come back"
        shown = re.search(r"^\s*(\d+)\s+\S+ render params group 0x20000000 defaults -> CINE_FX_BackBorder.rdp "
                          r"over 0.40 s", waves, re.M)
        hidden = re.search(r"^\s*(\d+)\s+\S+ render params group 0x20000000 CINE_FX_BackBorder.rdp -> defaults "
                           r"over 0.40 s", waves, re.M)
        assert shown and hidden and int(shown[1]) <= int(on[1]) and int(off[1]) <= int(hidden[1])
        assert "render params border CINE_FX_BackBorder.rdp: switch 1 size 4.00 colour 00000000" in waves
        print("ok  the button event takes the view to its camera, moves it in on the button with the bars' block "
              "applied, and gives the view back")
        assert "seq SEQ_Validate_M14_Obj01.obj 0 complete" in waves
        recovered = next(line for line in inventories if "naked 0" in line and "nb 20" in line)
        assert "naked 0" in recovered and "nb 20" in recovered and "0:1 13/13" in recovered, recovered
        assert "1:6 1/-1" in recovered and "2:502 " in recovered and "3:3 " not in recovered, recovered
        print("ok  bag recovery restores bag/basic kit, retains the arena pistol, leaves old weapons in the box")

        death = run(root / "death", *ENTRY, "--paf", "0x1008001,1000,6", "--paf-count", "1",
                    "--input", "600 .;2 Enter;1000 .", "--every", "120", "--flow", "--seq", "--inventory")
        assert "level change: ADD19F85, map 6, mode 2" in death, "arena rebirth went to another map"
        assert death.count("flow enter 0x14") == 2, "arena rebirth did not return to play"
        assert "death: the previous survivor's zombie recorded" not in death, "rule 0x75 incorrectly left a survivor zombie"
        saved = read_save(root / "death", "ZombiU_data_0", 2)
        old = child(child(saved, "player"), "lastZombie")
        assert value(child(old, "world"), "m_value") == 0, "arena death retained an earlier survivor zombie"
        print("ok  arena death: authored rule 0x75 rebirths at the church, without an old-survivor zombie")

        # The arena must also discard an older zombie, rather than merely omit recording this death.
        previous = root / "previous"
        run(previous, "--wog", "M01M02_SafeHouseRoomSASS", "--bed-use", "WP_LD_Trigg_REST,1",
            "--input", "360 .")
        profile = read_save(previous, "ZombiU_data_0", 2)
        assert value(child(child(child(profile, "player"), "lastZombie"), "world"), "m_value") == 1
        run(previous, "--continue", "0", "--wog", WOG, "--start", "99.5,12,-0.6,270",
            "--mission", "activate,14,1,0.1", "--teleport", "2,113.178,12.096,-0.6,270",
            "--paf", "0x1008001,1000,6", "--paf-count", "1", "--input", "600 .;2 Enter;1000 .")
        profile = read_save(previous, "ZombiU_data_0", 2)
        assert value(child(child(child(profile, "player"), "lastZombie"), "world"), "m_value") == 0
        print("ok  arena death clears an earlier survivor zombie before writing the new profile")

        resumed = run(root / "death", "--continue", "0", "--input", "120 .", "--every", "120",
                      "--loot", "MilitaryBox", "--flow")
        saved_loot = [line for line in resumed.splitlines() if "loot GPE_MilitaryBox03_Base($53D).obj" in line]
        assert saved_loot and "3:5" in saved_loot[-1] and "103:12" in saved_loot[-1], saved_loot
        print("ok  confiscated gear remains in the box after death and fresh-process continue")

        assert re.search(r"level change: [0-9A-F]+, map 1, mode 2", waves), "recovery kept the arena override"
        assert "death: the previous survivor's zombie recorded" in waves
        print("ok  recovering the bag cancels the arena rule: the next death records a zombie and returns to Safe House")


if __name__ == "__main__":
    main()
