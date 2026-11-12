#!/usr/bin/env python3
"""The game manager's HUD reset at the game flow's return to the front end (0x1019F7F0 -> 0x1012DAD0).

The pause menu's Quit (Esc, Up to Quit, Enter, Left to Yes, Enter) posts event 0x14 and the front-end load
state (0x1E) loads the menu; its exit resets the game manager's HUD: the movie's variables sent back to their
blank values in the DLL's order, `watchYourDRCEvent` on FIRe's player 8 first, then the HUD's own events from
`updatePlayerStatusEvent` to `hideAllRecapEvent`, then the logs and the parts (0x1012E070, 0x1012DF50,
0x1012E190). Each must come once between the state's entry and its exit, in order, with the blank arguments.
Isolated saves; nothing is written into the repository.
"""
from pathlib import Path
import re
import tempfile

from check_saves import run

# the pause menu's Quit, as check_wake_resume does it
QUIT = "60 .;1 Esc;20 .;1 Up;20 .;1 Enter;20 .;1 Left;20 .;1 Enter;300 ."

# 0x1012DAD0's events, in its order
ORDER = ["watchYourDRCEvent", "updatePlayerStatusEvent", "displayCCTVLogEvent", "displayRecapEvent",
         "displayWeaponEvent", "displaySkillEvent", "updateComboEvent", "updateChronoTextEvent",
         "displayInfoScoreEvent", "displayHumanPointEvent", "displayZombiePointEvent", "displayDpadInventoryEvent",
         "displayDeadScreenMultiEvent", "updateScoreDeathmatchEvent", "updatePowerTimerEvent", "updatePowerTimerEvent",
         "hideAllRecapEvent", "DisplayLogLootEvent", "DisplayLogInfoMessageEvent"]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-hud-reset-") as scratch:
        log = run(Path(scratch) / "run", "--wog", "M01M02_SafeHouseRoomSASS", "--input", QUIT, "--flow", "--hud",
                  "--every", "1000")
        lines = log.splitlines()
        enter = next((i for i, l in enumerate(lines) if re.search(r"flow enter 0x1e\b", l)), None)
        leave = next((i for i, l in enumerate(lines) if re.search(r"flow exit 0x1e\b", l)), None)
        assert enter is not None and leave is not None, "the Quit did not run the front-end load state (0x1E)"
        events = []
        for l in lines[enter:leave]:
            m = re.match(r"^\s*\d+\s+[\d.]+ hud (\d+) (\w+Event)\((.*)\)$", l)
            if m:
                events.append((m.group(2), int(m.group(1)), m.group(3)))
        at = 0
        found = {}
        for want in ORDER:
            while at < len(events) and events[at][0] != want:
                at += 1
            assert at < len(events), "the HUD reset's %s did not come, in order, inside the front-end load" % want
            found.setdefault(want, []).append(events[at])
            at += 1
        assert found["watchYourDRCEvent"][0][1:] == (8, '"0", ""'), found["watchYourDRCEvent"]
        assert found["displayRecapEvent"][0][2] == '"0", "1", "MAIN MISSION", "1"', found["displayRecapEvent"]
        assert found["displayDpadInventoryEvent"][0][2] == '"0", "5", "5", "5", "5", "00", "00", "00", "00"'
        assert [e[2] for e in found["updatePowerTimerEvent"]] == ['"0", "1", "1", "1"', '"0", "2", "1", "1"']
        assert found["hideAllRecapEvent"][0][2] == '"1"'
        assert found["displayHumanPointEvent"][0][2] == '"0", "0", "7", "", ""'
        # the reset ran once
        assert sum(1 for e in events if e[0] == "watchYourDRCEvent") == 1
        print("ok  the front-end return resets the HUD's movie: %d events, in the DLL's order" % len(ORDER))


if __name__ == "__main__":
    main()
