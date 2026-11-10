#!/usr/bin/env python3
"""M14 confiscation, authored waves/gate, bag recovery, special rebirth and the ending's voices; isolated state."""

from pathlib import Path
import re
import tempfile

from check_saves import child, read_save, run, value

WOG = "M14_ChurchCircustoChurchCatacombs"
ENTRY = ("--wog", WOG, "--start", "99.5,12,-0.6,270", "--profile", "rebirth",
         "--give-item", "532,1,0", "--give-item", "520,1,0", "--give-item", "3,5,0",
         "--give-item", "103,12,0", "--mission", "activate,14,1,0.1",
         "--teleport", "2,113.178,12.096,-0.6,270")

# The ending's voices (docs/gameplay/flow/dialogues.md 8). The outbreak event's cue frames are its
# track list's: the cinematic lines (type 21) and the two Exec_DialDirectPlay cues (type 22).
ENDING = ("VO_ACT2_M14_FD_32_KINGB_MEG_0009724", "VO_ACT2_M14_FD_34_TIMCH_MEG_0012462",
          "VO_ACT2_M14_FD_35_KINGB_MEG_0012463")
TIM, SARAH_CINE = "VO_ACT2_M14_FD_36_TIMCH_MEG_0009729", "VO_ACT2_M14_FD_37_SARAH_MEG_0009731"
BORIS_CINE, SARAH = "VO_ACT2_M14_FD_38_KINGB_MEG_0009732", "VO_ACT2_M14_FD_39_SARAH_MEG_0009733"
OUTBREAK_SOUND = "Evt_ChurchArena_OutBreak"
OUTBREAK_CUES = ((TIM, 59), (SARAH_CINE, 142), (BORIS_CINE, 394), (SARAH, 832))
WAVES = ("--teleport", "8,99.5,12,-0.6,270", "--teleport", "50,131.22,6.45,-0.6,90",
         "--teleport", "50.2,99.5,12,-0.6,270", "--teleport", "55,137.389,14,-0.6,270",
         "--zpaf", "0x100032,10000,6,6,12,0.3,130")


def spans(log, name):
    """The (first frame, last frame) of each stretch in which the set has a live instance."""
    out, start = [], None
    for frame, old, new in re.findall(rf"^ *(\d+) +[\d.]+ sound span {name}\.set live (\d+) -> (\d+)$", log, re.M):
        if old == "0":
            start = int(frame)
        if new == "0" and start is not None:
            out.append((start, int(frame)))
            start = None
    assert start is None, f"{name} still plays when the run ends"
    return out


def outbreak(root):
    """The ending without the scripted death: the lines up to the outbreak, then its four voices."""
    watched = ",".join(f"{name}.set" for name in (TIM, SARAH_CINE, BORIS_CINE, SARAH, OUTBREAK_SOUND))
    log = run(root / "outbreak", *ENTRY, *WAVES,
              "--input", "540 .;1 . 0,65;20 .;3 E;2438 .;3 E;295 .;1 . 0,15;20 .;3 E;756 .;2 Enter;1560 .",
              "--every", "120", "--seq", "--sound", "--dialogs", "--sound-spans", watched)

    def frame(pattern, what):
        found = re.search(rf"^ *(\d+) .*{pattern}", log, re.M)
        assert found, f"{what} did not happen"
        return int(found.group(1))

    order = [frame(rf"dialog {name}\.oli plays \(priority 0\)", name) for name in ENDING]
    assert order == sorted(order), order
    start = frame(r"seq SEQSAV_M14Dials_FIN2emeVagueWolfTraps\.obj 3 complete", "the outbreak sequence")
    assert start > order[-1], (start, order)
    print("ok  the ending's sequencer lines play in order (Boris, Tim, Boris), then the outbreak event starts")

    live = {}
    for name, cue in OUTBREAK_CUES:
        stretches = spans(log, name)
        assert len(stretches) == 1, f"{name}: played {len(stretches)} times"
        begin, end = stretches[0]
        assert abs(begin - (start + cue)) <= 2, f"{name}: starts {begin - start} frames in, its cue is at {cue}"
        assert end - begin >= 60, f"{name}: cut after {end - begin} frames"
        live[name] = (begin, end)
    assert f"dialog {TIM}.oli plays direct" in log and f"dialog {SARAH}.oli plays direct" in log
    assert f"dialog {TIM}.oli plays (" not in log and f"dialog {SARAH}.oli plays (" not in log
    assert len(spans(log, OUTBREAK_SOUND)) == 1, "the outbreak event's own sound"
    print("ok  the outbreak plays its four voices at their cues: Tim and Sarah direct, Sarah and Boris as cinematic lines")

    # Exec_DialDirectPlay doesn't go through the dialogue manager: Tim is still screaming when
    # Sarah's cinematic line starts, and Sarah's second line plays over Boris's.
    assert live[TIM][0] < live[SARAH_CINE][0] < live[TIM][1], (live[TIM], live[SARAH_CINE])
    assert live[BORIS_CINE][0] < live[SARAH][0] < live[SARAH][1] < live[BORIS_CINE][1], (live[BORIS_CINE], live[SARAH])
    # The manager's own lines still take turns: Boris's cinematic line follows Sarah's.
    assert live[SARAH_CINE][1] <= live[BORIS_CINE][0], (live[SARAH_CINE], live[BORIS_CINE])
    print(f"ok  overlap: Tim {live[TIM][0] - start}..{live[TIM][1] - start} over Sarah from {live[SARAH_CINE][0] - start}; "
          f"Sarah {live[SARAH][0] - start}..{live[SARAH][1] - start} inside Boris "
          f"{live[BORIS_CINE][0] - start}..{live[BORIS_CINE][1] - start} (frames from the event's start)")


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-circus-") as scratch:
        root = Path(scratch)
        # Teleports select the authored arena and pickups; only the hits accelerate combat.
        # No sequencer status or gate flags are forced. The button ray fixture is below the
        # walkable floor: return to the known arena floor after pressing, before the next pickup.
        waves = run(root / "waves", *ENTRY, *WAVES,
                    "--input", "540 .;1 . 0,65;20 .;3 E;2438 .;3 E;295 .;1 . 0,15;20 .;3 E;756 .;2 Enter;1100 .",
                    "--paf", "0x1008001,1000,64", "--paf-count", "1", "--flow",
                    "--every", "120", "--inventory", "--seq", "--sound", "--dialogs", "--missions",
                    "--placement", "FenceTowardsArena2", "--loot", "MilitaryBox", "--interact")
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
        heights = [float(z) for z in re.findall(r"placement CG_FenceTowardsArena2.obj .*?at [^,]+,[^,]+,([-\d.]+)", waves)]
        assert heights and abs(max(heights) - min(heights) - 4.5) < .001, heights
        assert "sound VO_ACT2_M14_FD_24_KINGB_MEG_0009713.set" in waves, "Boris gate line did not play"
        print("ok  authored wave conditions open the bus gate 4.5 metres and play Boris's gate line")
        assert "sound GPE_FunnyCage_start.set" in waves, "final button did not start the cage"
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

        outbreak(root)


if __name__ == "__main__":
    main()
