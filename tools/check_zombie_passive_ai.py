#!/usr/bin/env python3
"""The game option "passive AI" while the game flow is in its life-end state (docs/gameplay/zombies.md 4.4).

The brain's hub (0x100B4880) and its idle state (0x100B8F00) read bit 3 without bit 6 of the game flow's flag
word ([DAT_10379E8C+0x10CC]+0x84). Bit 3 is set by the life-end state (0x1019E860), entered when the player
dies. In it a zombie with no target that has a point to go to stands idle instead (hub event 8, state 7, generic
action 0x10001 = action 201, no idle timer), where the earlier port roamed on.

The Safe House subway's roaming zombie, the player killed at 2 s by a paf (the death screen follows):
  - before the death it roams (state 6, going to its points);
  - once its look-around at the point it was walking to ends (17 s: the point it picks rides on the random draws,
    which the first-person puppet's reset shifted; it was 9.2 s), it goes idle with action 201 and stays so:
    no brain row shows state 6 again, and no walking action plays.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import re
import sys
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zd-passive-ai-") as temporary:
        log = run(Path(temporary), "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "7,-7,55.5,-90",
                  "--local-second", "34", "--input", "1500 .", "--every", "30", "--zombie", "Roaming_00", "--paf",
                  "0x1008001,1000,2", "--paf-count", "1", "--flow", "--melee")
    death = re.search(r"^\s*(\d+) flow enter 0x1b ", log, re.M)
    assert death, "the player never died (no life-end state)"
    died = int(death[1])
    brain = [(int(f), s) for f, s in re.findall(r"^\s*(\d+)\s+\S+ brain LD_Spawner_Scripted_Roaming_00\.obj st (0x\w+)", log, re.M)]
    assert any(f < died and s == "0x6" for f, s in brain), "the zombie did not roam before the death"
    after = [(f, s) for f, s in brain if f >= died]
    first_idle = next((f for f, s in after if s == "0x7"), None)
    assert first_idle, "the zombie never went idle in the life-end state: %s" % after
    assert all(s == "0x7" for f, s in after if f >= first_idle), "the zombie left the idle state: %s" % after
    actions = [(int(f), int(a)) for f, a in re.findall(
        r"^\s*(\d+)\s+\S+ zombie LD_Spawner_Scripted_Roaming_00\.obj act (\d+) ", log, re.M) if int(f) >= first_idle - 40]
    assert actions and actions[-1][1] == 201, "the passive idle's generic action 0x10001 (action 201) did not play: %s" % actions
    print("ok  the roaming zombie went idle at frame %d in the life-end state (death at %d) and stayed so" % (first_idle, died))


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
