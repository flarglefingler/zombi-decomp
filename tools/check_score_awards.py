#!/usr/bin/env python3
"""The score's awards that are not kills (docs/gameplay/score.md 4).

In the Supermarket (M02_SupermarketSAS1) with ZOMBI --headless --score tracing the game player 0's score:
  - an objective validated gives each active player its m_ScoreReward (0x102E71B0 -> 0x10024280, 0x102A8160):
    mission 2's objective 1 (10) at 0.5 s, its objective 5 (50) at 1.5 s; validated again, nothing more;
    a type 1 (item) objective (mission 2's 3, reward 20) is refused by the validation and gives nothing;
  - a shortcut discovered (0x101B38D0) gives the score's event 3 (150, m_ScoreIncreasePerEvents) to each
    active player: shortcut 2 at 2.5 s; discovered again, nothing more;
  - the script's Exec_AddSurvivorScorePoints (0x1001F420, SCR stock word 0 the points) given 7 gives player 0
    7 points at 3.5 s (called on the Triggers kit object of the scanner run, as check_pad_methods.py does).
Without the awards the score stays 0 for the whole run. Uses the installed game Data and temporary save/config
folders; nothing enters the repo.
"""
from pathlib import Path
import re
import sys
import tempfile

from check_saves import run

EXEC = "Dominapse_TrigExec,sharedLib::TriggerExec,0"
SCORE = re.compile(r"^\s*(\d+) +[\d.]+ player score (\d+) kills", re.M)
ARGS = ["--wog", "M02_SupermarketSAS1", "--teleport", "0.3,-130.0,61.0,-4.2,90", "--input", "300 .", "--every", "6000",
        "--mission", "activate,2,1,0.1", "--mission", "validate,2,1,0.5", "--mission", "validate,2,1,0.7",
        "--mission", "activate,2,5,1.2", "--mission", "validate,2,5,1.5",
        "--mission", "activate,2,3,1.8", "--mission", "validate,2,3,2.0",
        "--shortcut", "2,150", "--shortcut", "2,165",
        "--call", f"{EXEC},Exec_AddSurvivorScorePoints,7,3.5", "--score"]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-score-awards-") as scratch:
        out = run(Path(scratch), *ARGS)
    rows = [(int(f), int(s)) for f, s in SCORE.findall(out)]
    for f, s in rows:
        print(f"score awards: frame {f}: score {s}")
    got = [s for f, s in rows]
    want = [0, 10, 60, 210, 217]
    assert got == want, f"the score through the run: {got}, not {want}"
    call = re.search(r"call \S+ \S+\[\d+\]\.Exec_AddSurvivorScorePoints\(7\) -> (-?\d+)", out)
    assert call and int(call.group(1)) == 1, "the script method did not run"
    print("ok  objectives' rewards (once), no reward for an item objective, shortcut event 3 (once), Exec_AddSurvivorScorePoints")


if __name__ == "__main__":
    sys.exit(main())
