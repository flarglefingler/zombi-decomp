#!/usr/bin/env python3
"""The survivor a Nightmare death gives, on a new game, alone and after an earlier campaign in the same process.

The next survivor (DLL 0x102D8FB0) is the database entry after the dead one's, skipping the non-reusable
entries already used (the first three). Which entries are used is the player manager's (`Mng_Player`,
`m_NameDatabase[i].m_HasBeenUsed`): written when a survivor is picked (0x102D8FB0), copied into the save's
`playerManager.characters` (0x101BFD30) and read back from it at each reinit (0x101BE360 -> 0x102DC840).
The shipped default profile's list is empty, so a new game restores nothing: the flags stay what the process
left them (the kit objects are loaded once, at the boot).

Live report 2026-11-18: in Normal mode a Nightmare death woke the player as the third survivor (the police
officer) instead of the second. The fixture plays it in one process, from the live front end:

  alone:   a new game in an empty Normal slot, the Nightmare death, the Safe House bed (a save): survivor 1.
  after:   Continue a Normal-slot save made as survivor 1 (entries 0 and 1 used), quit to the menu, delete the
           slot, a new game, the Nightmare death, the bed: survivor 1. (The exe would skip entry 1, still marked used
           from the earlier campaign, and give the police officer: our port before deviations.md 19; retail does not.)
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from check_saves import child, read_save, value
from zombi_app import HEADLESS, ZOMBI

# What the new game's Nightmare death gives after an earlier campaign in the process. The exe's save/restore
# would leave the earlier campaign's flags, and give 2 (our port before deviations.md 19; retail gives 1, checked 2026-11-23); a new game here starts from the
# data's flags, as the order gives (docs/deviations.md).
SURVIVOR_AFTER_EARLIER_CAMPAIGN = 1

# The start screen, CAMPAIGN, the empty Normal slot's new game, STANDARD, the loading video skipped
NEW_GAME = "200 .;1 Enter;100 .;1 Enter;100 .;1 Enter;100 .;1 Enter;150 .;1 Enter"
# The start screen, CAMPAIGN, the Normal slot's Continue, the loading video skipped
CONTINUE = "200 .;1 Enter;100 .;1 Enter;100 .;1 Enter"
# The pause menu's Quit and its Yes (once the wake-up has handed the controls back), then CAMPAIGN, the slot's
# Delete and its Yes, and the empty slot's new game with STANDARD, the loading video skipped
QUIT_AND_DELETE_NEW_GAME = (
    "1800 .;1 Esc;20 .;1 Up;20 .;1 Enter;20 .;1 Left;20 .;1 Enter;400 .;1 Enter;100 .;1 Delete;60 .;1 Left;20 .;1 Enter;"
    "100 .;1 Enter;100 .;1 Enter;150 .;1 Enter")
# The Nightmare: the player stands still and dies of the cold open's zombies (the first death of the run),
# the Safe House's wake-up, then the bed; frames from the new game's last key to the bed's use
NIGHTMARE_TO_BED = 2400
BED = "WP_LD_Trigg_REST"
SAVE_FRAMES = 500  # the bed's save is written some frames after its use


def total_frames(script):
    return sum(int(step.split()[0]) for step in script.split(";"))


def survivor_after_new_game(folder, script):
    bed = total_frames(script) + NIGHTMARE_TO_BED
    result = subprocess.run(
        [str(ZOMBI), "--data", str(DATA), "--front-end-play", script + f";{NIGHTMARE_TO_BED + SAVE_FRAMES} .",
         "--front-end-play-flow", "--front-end-play-bed", f"{bed},{BED}", "--screenshot",
         str(folder / "end.png"), "--size", "320x180"],
        cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(folder / "saves"), "ZD_CONFIG_DIR": str(folder / "config")},
        text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert result.returncode == 0, result.stdout[-2000:]
    assert "rebirth: player state replaced from the universe's template" in result.stdout, "the fixture did not die"
    levels = re.findall(r"^front-end-play frame \d+ level (\S+)$", result.stdout, re.M)
    assert levels.count("M00_Nightmare.wog") == 1, f"the new game did not load the Nightmare once: {levels}"
    profile = read_save(folder / "saves", "ZombiU_data_0", 2)
    dna = child(child(child(profile, "player"), "state"), "character")
    return value(dna, "name")


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-new-game-survivor-") as tmp:
        scratch = Path(tmp)

        alone = scratch / "alone"
        (alone / "saves").mkdir(parents=True)
        index = survivor_after_new_game(alone, NEW_GAME)
        assert index == 1, f"a new game's Nightmare death gave survivor {index}, not 1"
        print("ok  new game, Nightmare death: the second survivor (entry 1)")

        # A Normal-slot save of the first death (survivor 1: entries 0 and 1 used), made by the headless
        # Safe House death and its bed save, the way check_survivor_sequence makes its saves
        later = scratch / "later"
        (later / "saves").mkdir(parents=True)
        made = subprocess.run(
            [*HEADLESS, str(DATA), "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-11,-14.278,60.92,180",
             "--local-second", "37", "--paf", "0x400000,1000,8", "--paf-count", "1", "--input", "700 .",
             "--every", "1000"],
            cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(later / "saves"), "ZD_CONFIG_DIR": str(later / "config")},
            text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        assert made.returncode == 0, made.stderr[-2000:]
        saved = child(child(child(read_save(later / "saves", "ZombiU_data_0", 2), "player"), "state"), "character")
        assert value(saved, "name") == 1, "the earlier campaign's save is not survivor 1"
        index = survivor_after_new_game(later, CONTINUE + ";" + QUIT_AND_DELETE_NEW_GAME)
        assert index == SURVIVOR_AFTER_EARLIER_CAMPAIGN, (
            f"a new game after an earlier campaign gave survivor {index}, not {SURVIVOR_AFTER_EARLIER_CAMPAIGN}")
        print(f"ok  new game after an earlier campaign in the process, Nightmare death: survivor {index}")


if __name__ == "__main__":
    sys.exit(main())
