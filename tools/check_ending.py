#!/usr/bin/env python3
"""The campaign's end: M17's two ending cinematics save the profile as finished and return to the menu
(Exec_SaveAndGoToMainMenu, DLL 0x1001BBB0 -> 0x10022080), the menu then shows that slot as completed, and
the Tower's helicopter (hidden at the state's start, visible and audible together once M17's zone is entered,
then flying the NET_Helico_NN node objects Mission_Helico_Script targets: no net::Modifier::shortestPath).

Two whole routes run in one process each, from M16's Prepper film to the main menu (docs/gameplay/flow/campaign.md
4): the success route (film, credits, M17 start and its stream load, the helicopter's flight, an area change
inside M17, the ending film) and the death route (film, credits, M17 start, the player's death, the end video).
Isolated save folders; nothing is written into the repository."""
import math
from pathlib import Path
import re
import tempfile

from check_saves import read_save, run, value

M17_LAST_STATE = ("--wog", "M17_TowerCastleInteriortoTowerEXT", "--start", "-238.28,-49.87,-20,90")


def ending(folder, cine, frames):
    """Apply an ending cinematic at 1 s and run it out; the flow log, then the save folder."""
    return run(folder, *M17_LAST_STATE,
               "--obj-apply", f"{cine},1,1", "--mdf-active", f"{cine},69,0,1,1",
               "--input", f"{frames} .", "--flow")


def flow_frame(log, text):
    found = re.search(rf"^\s*(\d+) flow {re.escape(text)}", log, re.M)
    assert found, f"no 'flow {text}' in the log"
    return int(found[1])


def check_ending(folder, cine, frames, minimum):
    log = ending(folder, cine, frames)
    # 0x10022080: the snapshot, the profile marked over, the save request, then event 0x14 (state 0x1E)
    saved = flow_frame(log, "ending: profile marked game over")
    assert saved > minimum, f"{cine}: saved at frame {saved}, before its film could have ended"
    leave = flow_frame(log, "event 0x14 posted")
    assert leave - saved <= 1, (saved, leave)
    assert flow_frame(log, "enter 0x1e (event 0x14)") == leave + 1
    assert flow_frame(log, "enter 0xb (event 0x7)") > leave, "the front end's main menu was never reached"
    # nothing after the film shows the credits (event 0x1B, state 0x1C)
    assert "flow enter 0x1c" not in log, f"{cine}: the credits followed the ending"
    info = read_save(folder, "ZombiU_info_0", 2)
    assert value(info, "gameover") == 1 and value(info, "dead") == 0 and value(info, "deaths") == 0, \
        "the slot isn't a completed game with no death counted"
    assert value(read_save(folder, "ZombiU_data_0", 2), "gameover") == 1
    return saved


def check_menu(folder):
    """The slot's mode text and the popup the slot asks, from the saved profile."""
    log = run(folder, "--front-end-input", "29 .;1 Enter;60 .;1 Enter;90 .;1 Enter;60 .",
              "--front-end-frames", "400", "--hud")
    assert "Game completed" in log, "the slots screen doesn't show the game as completed"
    assert "This game has been completed. Do you want to delete the previous save and start a new game?" in log
    assert "This game is over" not in log


def check_helicopter(folder):
    """M17: the aircraft starts hidden (the init track's SCR_Helico_Activate(0)); entering M17's zone makes it
    visible and starts its rotor kit in the same moment."""
    log = run(folder, "--wog", "M17_TowerBeachtoTowerSAS1", "--object-state", "Helico.obj", "--sound-sources",
              "--mission", "silence,10,1,0", "--mission", "activate,17,1,0.2",
              "--teleport", "2,-278.97,-79.07,-15.5,0", "--input", "400 .", "--flow", "--every", "30")
    states = {}
    for found in re.finditer(r"^\s*(\d+)\s+[\d.]+ object-state Helico\.obj copy \d+ applied (\d) rendered (\d)", log, re.M):
        states[int(found[1])] = (int(found[2]), int(found[3]))
    assert states[30] == (0, 0) and states[90] == (0, 0), "the helicopter was visible before M17's zone"
    first_on = min(frame for frame, state in states.items() if state == (1, 1))
    assert 120 < first_on <= 180, f"the helicopter showed at frame {first_on}"
    kit = [int(m[1]) for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ ambient source kit Helico\.obj GPE_Helicopter_Lp\.set", log, re.M)]
    after_zone = [frame for frame in kit if frame > 100]
    assert after_zone and min(after_zone) <= first_on, f"the rotor kit started at {after_zone[:1]}, after the aircraft showed"
    return first_on


# --- The whole routes -----------------------------------------------------------------------------------------

# M16's Prepper film (CineEVT_BK_PrepperEnd, 3,018 frames at 30 fps) as check_credits runs it: its stop trigger runs
# Exec_LaunchCredits, a confirm (Return) at frame 6,300 ends the credits and loads M17_TowerSAS1 in mode 7. M10's
# objective 1 is silenced and mission 17 activated as the live route has them by then (they gate SEQ_Mission_Helico's
# M17 branch, Thames_Mission_Gen)
PREPPER = ("--wog", "M16_SafeHouseSAS1toSafeHouseSUB", "--obj-apply", "CineEVT_BK_PrepperEnd,1,1",
           "--mdf-active", "CineEVT_BK_PrepperEnd,69,0,1,1", "--mission", "silence,10,1,0",
           "--mission", "activate,17,1,0.2")
CREDITS_CONFIRM = 6300  # the frame of the confirm
# The sewer exit's volume (LD_ZDE_Helico_M17, SEQ_Helico_CheckPoint's first test) and the volumes the checkpoint
# sequencer sets bits on as the player goes on (Exec_OBJ_MultipleCustomBitsSet): Mission_Helico_Script waits on each
ZONE = (-278.97, -79.07, -15.5)
ZONES = ("ExitSewer", "M17_Wait_1b", "M17_Wait_1c", "M17_Wait", "M17_Wait_Bridge", "M17_Wait_2", "M17_Wait_ExitWater",
         "M17_Wait_Traitor", "M17_Wait_After_Traitor", "M17_Wait_CourtYard", "M17_Wait_Colombage",
         "M17_Wait_ColombageInterior", "M17_Tower", "M17_Tower_End")
# The targets of Mission_Helico_Script's M17 branch in its order (SCR_Helico_SetTarget; NET_Helico_03b is only waited on)
ROUTE = ("NET_Helico_01", "NET_Helico_02", "NET_Helico_03", "NET_Helico_04", "NET_Helico_05", "NET_Helico_05b",
         "NET_Helico_05c", "NET_Helico_05d", "NET_Helico_05e", "NET_Helico_06", "NET_Helico_06b", "NET_Helico_06c",
         "NET_Helico_06d", "NET_Helico_06e", "NET_Helico_06f", "NET_Helico_06g", "NET_Helico_07", "NET_Helico_07b",
         "NET_Helico_08")
REACH = 5.0  # SCR_Helico_ReachTarget's distance (Helico_LIB.efl)
SAMPLE = 15  # frames between the aircraft's samples; at most 20 m/s (SetTarget's speeds), so 5 m a sample


def tracks(log, prefix):
    """{object name: [(frame, applied, rendered, (x, y, z))]} for the --object-state rows of the objects named
    `prefix...`."""
    out = {}
    pattern = (rf"^\s*(\d+)\s+[\d.]+ object-state ({prefix}\S*)\.obj copy \d+ applied (\d) rendered (\d) "
               r"at ([-\d.]+),([-\d.]+),([-\d.]+)")
    for found in re.finditer(pattern, log, re.M):
        out.setdefault(found[2], []).append((int(found[1]), int(found[3]), int(found[4]),
                                              tuple(float(found[i]) for i in (5, 6, 7))))
    return out


def flow_lines(log):
    return [(int(m[1]), m[2]) for m in re.finditer(r"^\s*(\d+) flow (.*)$", log, re.M)]


def first_flow(log, text, after=0):
    for frame, line in flow_lines(log):
        if frame >= after and line.startswith(text):
            return frame
    raise AssertionError(f"no 'flow {text}' after frame {after}")


def first_loaded(log, state, after=0):
    """The frame a level state's load finished (the loading manager's own line, not the game flow's)."""
    for found in re.finditer(rf"^\s*(\d+) loading {re.escape(state)} loaded$", log, re.M):
        if int(found[1]) >= after:
            return int(found[1])
    raise AssertionError(f"{state} wasn't loaded after frame {after}")


def check_flight(log, entered, until):
    """The aircraft from the frame `entered` (the player in M17's zone): hidden until then, its first showing and
    rotor kit, then its flight through every NET_Helico node the script targets, in order, and the hover at the last."""
    helico = [row for row in tracks(log, "Helico")["Helico"] if row[0] < until]  # (the area change places it again)
    nodes = tracks(log, "NET_Helico_")
    before = [(a, r) for frame, a, r, _ in helico if entered - 300 < frame < entered]
    assert before and all(state == (0, 0) for state in before), "the helicopter showed before M17's zone"
    first_on = min(frame for frame, a, r, _ in helico if frame >= entered and a and r)
    assert first_on - entered <= 2 * SAMPLE, f"the helicopter showed {first_on - entered} frames after the zone"
    kit = [int(m[1]) for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ ambient source kit Helico\.obj GPE_Helicopter_Lp\.set", log, re.M)]
    started = min(frame for frame in kit if frame >= entered - 5)
    assert started <= first_on, f"the rotor kit started at frame {started}, after the aircraft showed ({first_on})"
    # SCR_Helico_PosSet(NET_Helico_00) places it before SCR_Helico_Activate(1) shows it: never at its parked
    # placement, which is the M10 landing's
    start = nodes["NET_Helico_00"][0][3]
    at_first = next(p for frame, a, r, p in helico if frame == first_on)
    assert math.dist(at_first, start) < 12, f"the helicopter showed at {at_first}, not at NET_Helico_00 {start}"
    # the route: each target's first reach, in the script's order
    frame_of = first_on
    for name in ROUTE:
        node = nodes[name][0][3]
        hit = next((frame for frame, a, r, p in helico if frame >= frame_of and math.dist(p, node) < REACH + 4), None)
        assert hit is not None, f"the helicopter never came within {REACH + 4} m of {name} {node} after frame {frame_of}"
        frame_of = hit
    final = nodes["NET_Helico_08"][0][3]
    last = [p for frame, a, r, p in helico if frame >= frame_of][-40:]
    assert len(last) == 40 and all(math.dist(p, final) < 6 for p in last), \
        "the helicopter doesn't hover at NET_Helico_08 at the end"
    return first_on - entered, frame_of - first_on


def check_level_change(folder):
    """A level change out of an M17 state with spawn requests still pending: the new state's worlds replace the ones
    whose entities queued them (rabbids::Entity's destructor drops them from the entity manager, 0x1025B0A0 ->
    0x102A6EC0; without it Entity::spawnCallback ran on a destroyed entity and the process crashed)."""
    log = run(folder, "--wog", "M17_TowerSAS1", "--area-change", "M17_TowerSAS1toTowerBeach,10,3", "--input", "400 .",
              "--flow")
    changed = first_flow(log, "level change: ADD19E05, map 10, mode 6")
    assert 150 < changed < 200, changed
    first_loaded(log, "M17_TowerSAS1toTowerBeach.wog", changed)
    return changed


def finished_profile(folder, dead):
    info = read_save(folder, "ZombiU_info_0", 2)
    assert value(info, "gameover") == 1 and value(info, "dead") == dead, \
        f"the slot isn't a {'dead' if dead else 'completed'} game"
    assert value(read_save(folder, "ZombiU_data_0", 2), "gameover") == 1


def check_success_route(folder):
    """M16 film -> credits -> M17 -> stream -> the helicopter's flight -> an area change -> the ending film -> menu."""
    zone, area, cine = 108, 190, 194  # seconds: the player at the sewer exit, the level change, the film
    bits = [arg for name in ZONES for arg in ("--custom-bits", f"LD_ZDE_Helico_{name},1,0,{zone + 2}")]
    log = run(folder, *PREPPER, "--teleport", f"{zone},{ZONE[0]},{ZONE[1]},{ZONE[2]},0", *bits,
              "--area-change", f"M17_TowerCastleInteriortoTowerEXT,10,{area}",
              "--teleport", f"{area + 3},-238.28,-49.87,-20,90",
              "--obj-apply", f"CineEVT_Outro_EvacFinal,1,{cine}", "--mdf-active", f"CineEVT_Outro_EvacFinal,69,0,1,{cine}",
              "--input", f"{CREDITS_CONFIRM} .;2 Enter;8200 .", "--flow", "--object-state", "Helico",
              "--sound-sources", "--every", str(SAMPLE))
    credits = first_flow(log, "enter 0x1c (event 0x1b)")
    m17 = first_flow(log, "level change: ADD19E04, map 10, mode 7")
    assert CREDITS_CONFIRM <= m17 <= CREDITS_CONFIRM + 4, f"the confirm loaded M17 at frame {m17}"
    first_loaded(log, "M17_TowerSAS1.wog", m17)
    first_loaded(log, "M17_TowerSAS1toTowerBeach.wog", m17)  # the stream load, as the live route has it
    appears, flies = check_flight(log, zone * 60, area * 60)
    changed = first_flow(log, "level change: ADD19E02, map 10, mode 6")
    first_loaded(log, "M17_TowerCastleInteriortoTowerEXT.wog", changed)
    saved = first_flow(log, "ending: profile marked game over", changed)
    assert saved - cine * 60 > 2000, f"the ending film saved at frame {saved}, before it could have ended"
    leave = first_flow(log, "event 0x14 posted", saved)
    assert leave - saved <= 1 and first_flow(log, "enter 0x1e (event 0x14)", leave) == leave + 1
    assert first_flow(log, "enter 0xb (event 0x7)", leave) > leave, "the main menu was never reached"
    assert not [frame for frame, line in flow_lines(log) if frame > m17 and line.startswith("enter 0x1c")]
    finished_profile(folder, 0)
    return credits, m17, appears, flies, saved


def check_death_route(folder):
    """M16 film -> credits -> M17 -> the player's death (no rebirth) -> SEQ_Dialog_Death -> the end video -> menu."""
    hit = 110  # seconds: the damage that kills the player (Test_PlayerHealthRatio 0)
    log = run(folder, *PREPPER, "--paf", f"0x1008001,1000,{hit}", "--paf-count", "1",
              "--input", f"{CREDITS_CONFIRM} .;2 Enter;2400 .", "--flow", "--seq", "--videos", "--every", "300")
    m17 = first_flow(log, "level change: ADD19E04, map 10, mode 7")
    death = int(re.search(r"^\s*(\d+)\s+[\d.]+ paf to ", log, re.M)[1])
    assert death > m17 + 60
    done = [(int(m[1]), int(m[2])) for m in re.finditer(r"^\s*(\d+) seq SEQ_Dialog_Death\.obj (\d+) complete", log, re.M)]
    assert {sequence for _, sequence in done} == {0, 1} and all(f - death <= 2 for f, _ in done), (death, done)
    video = [int(m[1]) for m in re.finditer(r"^\s*(\d+) video target \d+ display 0 full 1 time", log, re.M)
             if int(m[1]) > death]
    assert video, "the end video never played"
    marked = first_flow(log, "death: profile marked game over", death)  # a life ended: the death's own bookkeeping
    leave = first_flow(log, "event 0x14 posted", marked)
    assert 1200 < leave - death < 1800, f"the end video ended {leave - death} frames after the death"
    assert first_flow(log, "enter 0x1e (event 0x14)", leave) == leave + 1
    assert first_flow(log, "enter 0xb (event 0x7)", leave) > leave, "the main menu was never reached"
    finished_profile(folder, 1)
    return death, leave


def main():
    with tempfile.TemporaryDirectory(prefix="zd-ending-") as tmp:
        folder = Path(tmp)
        # CineEVT_Outro_EvacFinal (SEQ_Dialog_Final): FinalEvac.PC.bik and its camera, about 41 s
        saved = check_ending(folder / "outro", "CineEVT_Outro_EvacFinal", 4000, 1500)
        print(f"ok  the success ending's stop list saves the profile as finished (frame {saved}) and returns to the main menu")
        check_menu(folder / "outro")
        print("ok  the menu shows the saved slot as a completed game and asks to erase it, with no continue")
        # CineEVT_BK_FinalEVAC_EndVideo (SEQ_Dialog_Death): the shorter film
        saved = check_ending(folder / "death_video", "CineEVT_BK_FinalEVAC_EndVideo($9CD)", 3000, 1000)
        print(f"ok  the death video's stop list does the same (frame {saved})")
        first_on = check_helicopter(folder / "helicopter")
        print(f"ok  the M17 helicopter is hidden until its zone is entered, then shows with its rotor kit (frame {first_on})")
        changed = check_level_change(folder / "level_change")
        print(f"ok  a level change out of M17_TowerSAS1 (frame {changed}) runs with spawn requests pending")
        credits, m17, appears, flies, saved = check_success_route(folder / "success")
        print(f"ok  the success route in one process: Prepper film, credits (frame {credits}), M17 (frame {m17}), "
              f"the helicopter shown {appears} frames after the sewer zone with its rotor kit and flown through "
              f"{len(ROUTE)} NET_Helico nodes in order in {flies} frames, an M17 area change, the ending film "
              f"(saved at frame {saved}), the main menu")
        death, leave = check_death_route(folder / "death_route")
        print(f"ok  the death route in one process: film, credits, M17, the death at frame {death} "
              f"(SEQ_Dialog_Death 0 and 1), the end video, the main menu at frame {leave}")


if __name__ == "__main__":
    main()
