#!/usr/bin/env python3
"""The campaign's end: M17's two ending cinematics save the profile as finished and return to the menu
(Exec_SaveAndGoToMainMenu, DLL 0x1001BBB0 -> 0x10022080), the menu then shows that slot as completed, and
the Tower's helicopter (hidden at the state's start, visible and audible together once M17's zone is entered).
Isolated save folders; nothing is written into the repository."""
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


if __name__ == "__main__":
    main()
