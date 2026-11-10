#!/usr/bin/env python3
"""A Survival game over, end to end, with isolated saves and configuration.

A death in Survival (rule 0x44, no rebirth) calls 0x101BFB60(1) from the death bookkeeping 0x101A03E0: the
profile's `gameover`, the death counted (+0xBC4) and the player state's **health set to 0** (+0xB84). The
profile's summary (0x101BF100) reads `dead` from that health, and the front end's slot 1 (0x10009480 ->
0x10008830) shows "SURVIVAL MODE / You are dead" (rank 0xA5, mode 3) with the popup "This game is over" (0x106);
a Survival profile over with health left would read "Game completed" (0xA4, mode 4) and 0x103.

The bookkeeping runs *before* the health reaches 0 when a zombie's lethal bite kills (the grab calls
0x101A03E0(0, 1) at its start), so the health the snapshot saved was still positive: only 0x101BFB60(1)'s own
write makes the summary say dead. The old port zeroed the score there instead, and a Survival grab death was
listed as "Game completed".

The death screen's confirm posts event 0x1B (the credits, state 0x1C), which leaves for the main menu (0x101A0760)
with the profile as the death left it. The tools' --survival writes slot 0; the menu's Survival game is slot 1,
so the saved files are copied to slot 1 for the front end.
"""
from pathlib import Path
import re
import shutil
import sys
import tempfile

from check_saves import read_save, run, value

# a zombie's lethal grab in the subway, the death screen's confirm after its 3 s, then the credits
GRAB_DEATH = ("--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,5,55.5,-90", "--survival",
              "--zombie", "Roaming_00", "--input", "1300 .;2 Enter;120 .", "--flow", "--every", "300")

# the main menu's Play, then the slots; "Down" moves to slot 1 (Survival), Enter chooses it
SLOT_ONE = "29 .;1 Enter;60 .;1 Enter;90 .;1 Down;40 .;1 Enter;60 ."


def child(node, name):
    field = node.get(name)
    return field.children[0] if field.children else field


def main():
    with tempfile.TemporaryDirectory(prefix="zd-survival-death-") as scratch:
        folder = Path(scratch) / "survival"
        log = run(folder, *GRAB_DEATH)
        assert "death: profile marked game over" in log, "the Survival death did not end the profile"
        assert re.search(r"flow enter 0x1c \(event 0x1b\)", log), "the death screen's confirm did not lead to the credits"
        assert "rebirth: player state replaced" not in log, "Survival rebirthed"
        # the bookkeeping came before the bite took the health to 0
        marked = int(re.search(r"^\s*(\d+) flow death: profile marked game over", log, re.M)[1])
        screen = int(re.search(r"^\s*(\d+) flow enter 0x1b", log, re.M)[1])
        assert marked < screen, "the lethal grab's bookkeeping was not before the death screen"
        info = read_save(folder, "ZombiU_info_0", 2)
        assert value(info, "gameover") == 1 and value(info, "survivorMode") == 1
        assert value(info, "deaths") == 1, "the death was not counted"
        assert value(info, "dead") == 1, "the slot's summary does not say the survivor died"
        profile = read_save(folder, "ZombiU_data_0", 2)
        assert value(profile, "gameover") == 1
        state = child(child(profile, "player"), "state")
        assert float(value(state, "health")) == 0.0, "0x101BFB60(1) leaves the state's health at 0"
        print("ok  Survival grab death: the profile is over, the survivor dead (health 0), the death counted")

        # the menu's Survival slot is 1
        slot = Path(scratch) / "slot1"
        slot.mkdir()
        shutil.copy(folder / "ZombiU_global", slot / "ZombiU_global")
        shutil.copy(folder / "ZombiU_info_0", slot / "ZombiU_info_1")
        shutil.copy(folder / "ZombiU_data_0", slot / "ZombiU_data_1")
        menu = run(slot, "--front-end-input", SLOT_ONE, "--front-end-frames", "400", "--hud")
        screens = [line for line in menu.splitlines() if "displaySaveScreenEvent sent" in line]
        assert screens, "the slots screen was never sent"
        assert "SURVIVAL MODE<br>You are dead" in screens[-1], "slot 1 does not say the survivor is dead: " + screens[-1][-200:]
        assert "Game completed" not in screens[-1].split("|NORMAL MODE")[-1], "slot 1 reads as a completed game"
        assert "This game is over. Do you want to delete the previous save and start a new game?" in menu, \
            "choosing the slot does not ask 'This game is over'"
        assert "This game has been completed" not in menu
        print("ok  front end: slot 1 reads 'You are dead' and choosing it asks 'This game is over' (no continue)")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
