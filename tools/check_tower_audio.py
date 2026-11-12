#!/usr/bin/env python3
"""Real Tower keypad and glyph scans, and the shipped evacuation music intro."""

from pathlib import Path
import re
import tempfile

from check_door_minigames import code_input
from check_saves import run


WORLD = "M10_TowerCastleInteriortoTowerEXT"


def voices(log, sound):
    return [(int(frame), wave, int(level)) for frame, wave, level in re.findall(
        r"^\s*(\d+)\s+\S+ sound watched voice " + re.escape(sound) + r": (\S+) (-?\d+) mB", log, re.M)]


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-tower-audio-") as temporary:
        folder = Path(temporary)
        args = ("--wog", WORLD, "--start", "-247,-52.8,-22,0", "--doors", "--every", "60")
        survey = run(folder / "survey", *args, "--input", "60 .")
        code = int(re.search(r"door code GPE_Door_MetalCodeLockerHeavy.obj (\d+)", survey)[1])
        sound = "Amb_Sfx_Tower_Bell_Lp.set"
        bell = run(folder / "bell", *args, "--input", "60 .;6 E;60 .;" + code_input(code) + "360 .",
                   "--drc", "--sound-sources", "--sound-watch", sound)
        assert "keypad digits 4 accepted 1" in bell
        # `SND_Bell` is a condition kit on the unlocked keypad door, but its object stands in sector 22 (-240.3, -57.3,
        # -14.1), where the nerve centre (sectors 17 to 21) does not reach: the object pass applies only active objects
        # (0x602FE0), so the kit's player is not stepped and the bell stays silent from the nerve centre (T333)
        assert not voices(bell, sound), voices(bell, sound)
        # the player at the bell's sector 6 s in (frame 360): the kit is applied as the sector turns active (0x630A10)
        # and its condition (the door unlocked) holds, so the loop starts at once
        bell = run(folder / "bell-sector", *args[:-1], "15", "--input", "60 .;6 E;60 .;" + code_input(code) + "360 .",
                   "--drc", "--sound-sources", "--sound-watch", sound, "--teleport", "6,-240.34,-57.29,-14.1,0")
        heard = voices(bell, sound)
        assert heard and 360 < heard[0][0] <= 375, heard
        assert all(wave == "Amb_Sfx_Tower_Bell_Lp.PC.son" and level > -2000 for _, wave, level in heard), heard
        print("ok  nerve-centre keypad unlock: the bell (sector 22) is silent from the nerve centre and starts its authored loop when the player reaches its sector")

        sound = "GPE_Doors_WallGate_Open.set"
        for index, start in enumerate(("-235.55,-35.75,-24.85,270", "-257.15,-48.66,-26.15,180"), 1):
            wall = run(folder / f"wall{index}", "--wog", WORLD, "--start", start,
                       "--mission", "activate,10,4,0", "--drc-level", "3,1",
                       "--input", "60 .;5 . 0,10;200 c;120 .", "--every", "15",
                       "--sound-sources", "--sound-watch", sound)
            heard = voices(wall, sound)
            assert heard and heard[0][0] == 165, heard
            assert all(wave == "GPE_Doors_WallGate_Open.PC.son" and level > -2000 for _, wave, level in heard), heard
        print("ok  both glyph scans start their wall-opening wave at frame 165, above -20 dB")

        sound = "Mus_Escape_Tower_M10_Lp.set"
        music = run(folder / "music", "--wog", WORLD, "--start", "-238.28,-49.87,-20,90",
                    "--mission", "activate,10,8,0", "--teleport", "2,-220,-59,-16.8,90",
                    "--zpaf", "0x100,5000,1,6,2.25,0.2,25", "--input", "1200 .",
                    "--music", "--sound-sources", "--sound-watch", sound, "--every", "120")
        # The run ends at 20 s, with the fade (15 s from 6 s) done: a Tower zombie that comes up the stairs bites the
        # player first at 18.75 s here (22.27 s before 2026-11-11; 20.7 to 23.2 s with other seeds: the run's draws),
        # and at low health the NoMoreLife snapshot ducks the music bus by 300 mB (-2334 at 24 s)
        heard = voices(music, sound)
        assert heard and all(wave == "Mus_Extract_Tower_Intro.PC.son" for _, wave, _ in heard), heard
        # The end of the fade is the set's -1200 mB and the bus chain's -834 plus the set's random volume, round(rand
        # x (max + 1 - min) + min) = 0 or 1 mB for the authored 0..0 (0x5C7980): -2034 or -2033 by the draw
        # (a Prepper line plays at 20 s: the dialogue ducking, SMX_DIALOG_Ducking, takes the music bus 304 mB down: -2338 or -2337)
        assert heard[0][2] < -9000 and heard[-1][2] in (-2034, -2033, -2338, -2337), heard
        assert "asks for music 50 priority 110" in music
        print("ok  evacuation starts the 36.43-second intro and follows its authored 15-second fade to -20.34 dB (the set's 0..1 mB random volume aside)")


if __name__ == "__main__":
    main()
