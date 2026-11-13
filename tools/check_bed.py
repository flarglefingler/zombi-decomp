#!/usr/bin/env python3
"""The beds (docs/gameplay/flow/saves.md 1.1): sleeping by E in the Safe House and the shelters.

rabbids::InteractiveBed's update enables its callback (0x1017CAA0), its begin check refuses with
a living zombie in its zone (0x1017C8D0), and the sleep (behaviour 0x4A: 0x100F81A0, 0x101030C0,
0x100F5150, 0x100FA230) plays the bed's cinematic, refills, snapshots and saves, then hands the
player back. Every run presses E at the prompt, as a player does (no --bed-use). Uses the
installed data and isolated save and config folders; game data never reaches the repository.

After a continue, the bed is offered while the wake-up cinematic plays, as the DLL's interaction
manager has no cinematic test (0x102B5630, 0x100DD070, 0x10161400): its prompt goes to the HUD,
which the event's m_HideHUD keeps undrawn (FIRe's players 0x240), and E does nothing while the
event locks the inputs (0x10006980 -> 0x10288D60). The shelters' sleep cinematics end with the
Prepper's line on the Safe House's CineTXT_Rebirth, which no shelter state loads: the trigger's
lookup finds none (docs/gameplay/flow/scripts.md 8) and no line plays (known-bugs #204).
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import child, read_save, value

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI

SAFE_HOUSE = "M01M02_SafeHouseRoomSASS"
# The survivor kit's zone by the bed (LD_ZDE_Place_Holder_SurvivorKit), which switches the Safe House
# bed on while mission 1 is active (LD_Seq_COmmon sequence 4, "ACTIVE BED"), then a place facing it
KIT = "7,-83.5,-4.4,57.922,-90"
BED = "8,-83.3,-6.8,57.913,-90"

PROMPT = re.compile(r'^\s*(\d+)\s+[\d.]+ interact prompt "([^"]*)" beh \[([^\]]*)\]', re.M)
FIRE = re.compile(r"^\s*(\d+)\s+[\d.]+ fire players ([0-9A-F]+)", re.M)
ROW = re.compile(r"^\s*(\d+)\s+[\d.]+\s+\S+\s+\S+\s+\S+\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)", re.M)


def run(folder, *args, env=None):
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT,
                            env={**os.environ, "ZD_SAVE_DIR": str(folder / "save"),
                                 "ZD_CONFIG_DIR": str(folder / "config"), **(env or {})},
                            text=True, errors="replace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2000:]}"
    return result.stdout + result.stderr


def frames(out, pattern):
    return [int(m.group(1)) for m in re.finditer(r"^\s*(\d+)\s+" + pattern, out, re.M)]


def sleeps(out):
    """[(first frame with behaviour 0x4A, first frame without it after)] from the --interact lines."""
    spans, start = [], None
    for m in PROMPT.finditer(out):
        on = "4A" in m.group(3).split()
        if on and start is None:
            start = int(m.group(1))
        elif not on and start is not None:
            spans.append((start, int(m.group(1))))
            start = None
    return spans


def summary(name, out):
    prompt = next((int(m.group(1)) for m in PROMPT.finditer(out) if m.group(2) == "SAVE"), None)
    spans = sleeps(out)
    saved = frames(out, r"flow save: slept at a bed")
    camera = frames(out, r"flow cinematic camera bit on") + frames(out, r"flow cinematic camera bit off")
    assert prompt is not None, f"{name}: no SAVE prompt"
    assert spans and len(spans) == len(saved), f"{name}: sleeps {spans}, saves {saved}"
    for (start, end), at in zip(spans, saved):
        assert start < at < end, f"{name}: the save at {at} outside the sleep {start}..{end}"
    print(f"ok  {name}: SAVE from frame {prompt}, slept {spans}, saved at {saved}, camera {sorted(camera)}")
    return spans


def main():
    assert ZOMBI.is_file(), f"build ZOMBI.app first: {ZOMBI}"
    with tempfile.TemporaryDirectory(prefix="zd-bed-check-") as temp:
        base = Path(temp)

        # The Safe House bed, by E: the prompt, the sleep and its fade, the cinematic, the save, the
        # wake-up, and the bed offered again
        folder = base / "safehouse"
        out = run(folder, "--wog", SAFE_HOUSE, "--profile", "rebirth", "--teleport", KIT, "--teleport", BED,
                  "--input", "540 .;2 E;1500 .", "--interact", "--flow", "--hud", "--every", "6000")
        spans = summary("Safe House bed", out)
        fades = re.findall(r'^\s*(\d+)\s+[\d.]+ hud \d+ displayFadeEvent\("(\d)"\)', out, re.M)
        assert [f for _, f in fades] == ["1", "0"], f"fades {fades}"
        assert int(fades[0][0]) == spans[0][0] and int(fades[1][0]) == spans[0][1], f"fades {fades} vs {spans}"
        after = [m for m in PROMPT.finditer(out) if int(m.group(1)) >= spans[0][1]]
        assert after and "4A" not in after[-1].group(3).split(), "the sleep did not end"
        print(f"ok  Safe House bed: displayFadeEvent 1 at {fades[0][0]}, 0 at {fades[1][0]}")
        # The save manager's write (state 0xD) turns the flow's saving text on (0x101A14B0): the saving screen
        # shows once the bed's save is asked and stays for m_MinimumSavingDisplayDuration (1.5 s = 90 frames)
        saved = frames(out, r"flow save: slept at a bed")[0]
        shown = [f for f in frames(out, r'[\d.]+ hud 9 displaySavingScreenEvent\("1", "[^"]+", "0"\)') if f >= saved]
        hidden = [f for f in frames(out, r'[\d.]+ hud 9 displaySavingScreenEvent\("0"\)') if f >= saved]
        assert shown and shown[0] - saved <= 4 and hidden and 88 <= hidden[0] - shown[0] <= 92, (saved, shown, hidden)
        print(f"ok  Safe House bed: the saving screen shows at frame {shown[0]} and hides at {hidden[0]}")
        profile = read_save(folder / "save", "ZombiU_data_0", 2)
        state = child(child(profile, "player"), "state")
        assert value(state, "health") == 100.0, "the bed did not refill the health"
        assert value(child(state, "loadedMapId"), "m_value") == 1, "the bed's map"
        print("ok  Safe House bed: ZombiU_data_0 written, full health, loadedMapId 1")

        # Its save continued in a new process: the resume cinematic, then the bed offered again. The
        # bed is offered during the wake-up (no cinematic test in the DLL's selection), under the
        # hidden HUD (FIRe's players 0x240), and E then (frames 164 to 166) starts no sleep
        resumed = run(folder, "--continue", "0", "--input", "164 .;3 E;733 .", "--interact", "--flow",
                      "--fire-players", "--every", "6000")
        assert "save: continued slot 0" in resumed, "continue failed"
        prompt = next((int(m.group(1)) for m in PROMPT.finditer(resumed) if m.group(2) == "SAVE"), None)
        assert prompt is not None, "the bed isn't offered after the continue"
        masks = [(int(f), int(m, 16)) for f, m in FIRE.findall(resumed)]
        at = [m for f, m in masks if f <= prompt][-1]
        shown = next((f for f, m in masks if f > prompt and m & 0x10), None)
        assert at == 0x240, f"the HUD drawn at the prompt's frame {prompt}: players {at:03X}"
        assert shown is not None and prompt < 164 and 167 < shown, f"the HUD back at {shown}"
        assert not sleeps(resumed), f"E during the wake-up started a sleep: {sleeps(resumed)}"
        print(f"ok  continued: SAVE from frame {prompt} under the hidden HUD (players {at:03X} until {shown}), "
              f"E during the wake-up ignored")

        # A zombie in the bed's zone refuses sleep. A later fatal attack can independently save.
        folder = base / "refused"
        out = run(folder, "--wog", SAFE_HOUSE, "--profile", "rebirth",
                  "--zplace", "LD_Spawner_Scripted_Roaming_00,-82.4,-5.6,57.92,180",
                  "--teleport", KIT, "--teleport", BED, "--input", "540 .;2 E;120 .",
                  "--interact", "--flow", "--hud", "--every", "6000")
        shown = re.findall(r'^\s*(\d+)\s+[\d.]+ hud \d+ displayActiveText2Event\("(\d)", "([^"]*)"', out, re.M)
        refusal = [(int(f), t) for f, on, t in shown if t == "It's not safe to sleep!"]
        hidden = [int(f) for f, on, t in shown if on == "0" and refusal and int(f) > refusal[0][0]]
        assert refusal and hidden, f"no refusal: {shown}"
        assert not sleeps(out) and "slept at a bed" not in out, "slept with a zombie in the zone"
        if (folder / "save" / "ZombiU_data_0").exists():
            deaths = frames(out, r"flow enter 0x1b")
            assert deaths and deaths[0] > refusal[0][0], "save before the refused sleep/death"
            profile = read_save(folder / "save", "ZombiU_data_0", 2)
            state = child(child(profile, "player"), "state")
            assert value(state, "newCharacter"), "non-rebirth save after refusal"
        print(f"ok  refused: \"It's not safe to sleep!\" at frame {refusal[0][0]}, hidden at {hidden[0]}, no sleep")

        # The Front Gates shelter twice: each sleep plays the cinematic's sound and saves, and the
        # player walks afterwards (the cinematic leaves no lock behind). The bed's zone is a 15 m box over
        # the shelter's yard (WP_LD_Trigg_REST: x from 1.67 to 16.9) and a living zombie in it refuses the
        # sleep (0x1017C8D0). The neighbour world's roamer AI_SpawnT_Seq04_BuckDoor_D_0 spawns 2 cm outside
        # the box and wanders along its edge; since the AI director reseeds the AI generator at the world's
        # init (0x1029F3C0) it stands 0.3 m inside from frame 150 to about 1340 (the sleep freezes it, as
        # every cinematic does), so the sleeps are at the two times it is out of the box: the teleports at
        # 22 s and 40 s and the presses 62 frames after each. The check asserts there was no refusal, so a
        # later change of the roamer's walk reads as that and not as a missing sleep.
        folder = base / "front_gates"
        out = run(folder, "--wog", "M04M05_FrontGatesSASshelter", "--profile", "rebirth", "--sound",
                  "--teleport", "2,16.0,22.4,-0.09,90", "--teleport", "22,16.0,22.4,-0.09,90",
                  "--teleport", "40,16.0,22.4,-0.09,90",
                  "--input", "1380 .;2 E;1080 .;2 E;1100 .;90 W;30 .", "--interact", "--flow", "--dialogs", "--hud",
                  "--every", "60", env={"ZD_SND_LOG": "1", "ZD_LOG_UNLOADED": "1"})
        assert "It's not safe to sleep!" not in out, "a zombie of the yard in the bed's zone refused a sleep"
        spans = summary("Front Gates shelter bed", out)
        assert len(spans) == 2, f"two sleeps expected: {spans}"
        sounds = re.findall(r"sound: event 87D11E6C track \d+ plays (\S+)", out)
        assert sounds.count("EVT_Save_Shelter.set") == 2, f"the shelter's sound {sounds}"
        rows = [(int(m.group(1)), float(m.group(2)), float(m.group(3))) for m in ROW.finditer(out)]
        walk = 1380 + 2 + 1080 + 2 + 1100  # the W's first frame
        before = [r for r in rows if r[0] <= walk]
        walked = [r for r in rows if r[0] >= walk + 96]
        assert before and walked, "rows"
        moved = abs(walked[0][1] - before[-1][1]) + abs(walked[0][2] - before[-1][2])
        assert moved > 0.5, f"didn't walk after the second sleep: {before[-1]} -> {walked[0]}"
        print(f"ok  Front Gates shelter bed: EVT_Save_Shelter.set twice, walked {moved:.2f} m afterwards")
        # The sleep's end: Exec_PlayDialog on CineTXT_Rebirth (BFD016E5), an object of REBIRTH_Cine, which
        # the shelter's state doesn't load: the lookup finds none and no line plays (known-bugs #204)
        assert re.search(r"object BFD016E5 \(CineTXT_Rebirth\.obj\): no world of the level state loads it", out), \
            "the closing line's text owner wasn't looked up"
        lines = re.findall(r"^\s*\d+ dialog (\S+) plays", out, re.M)
        assert not lines, f"a line played: {lines}"
        print("ok  Front Gates shelter bed: the closing line's CineTXT_Rebirth isn't loaded, no line (known-bugs #204)")

        # The bunker hub's and the Gas Station's
        for name, wog, at in (("Bunker hub shelter bed", "M05_BunkerSASshelter", "2,-25.3,-19.0,-8.65,-90"),
                              ("Gas Station shelter bed", "M11_GasStationSASshelter", "2,-91.6,105.3,6.15,0")):
            folder = base / wog
            out = run(folder, "--wog", wog, "--profile", "rebirth", "--teleport", at,
                      "--input", "240 .;2 E;1400 .", "--interact", "--flow", "--every", "6000")
            summary(name, out)
            assert (folder / "save" / "ZombiU_data_0").exists(), f"{name}: no save file"


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
