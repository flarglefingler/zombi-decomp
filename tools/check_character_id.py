#!/usr/bin/env python3
"""The identity card of the current survivor (rabbids::APPCharacterID, docs/gameplay/character_id.md).

A rebirth-loadout start in the Safe House's airlock with the Prepper pad and the bug-out bag is killed two
seconds in and continues (Enter) to the next survivor; after the wake-up the backpack is opened (Tab) and
the carousel turned to the identity card (V three times: "4 - MY ID"). Checks:
  - setCharacterIDEvent on FIRe's player 2: the reborn survivor's first and last names, job and age as
    the rebirth log shows them, the sex "M" or "F", the score and kills 0, the survivor's number 2 (the
    profile's one death + 1) and the best score 150, the first survivor's (the Prepper pad new gear, the
    score's event 6, 100, and the 50 of M01's first four objectives, which the direct start's opening
    validates: docs/gameplay/score.md);
  - the time survived (dps_time_survived) written as %02d:%02d:%02d every frame, a second later a second
    more.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI
INPUT = "500 .;2 Enter;2000 .;1 Tab;100 .;1 V;60 .;1 V;60 .;1 V;150 ."


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-character-id-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        out = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--profile", "rebirth",
                  "--start=-11.0,-14.278,60.92,180", "--give-item", "520,1,20", "--give-item", "532,1,25",
                  "--paf", "0x1008001,1000,2", "--paf-count", "1", "--input", INPUT, "--every", "6000",
                  "--hud", "--flow")
    deaths = re.findall(r"flow death: recap score \d+ best \d+ deaths (\d+)", out)
    print(f"deaths: {deaths}")
    assert deaths == ["1"], "not one death"
    log = re.search(r'hud 4 SetRebirthLogEvent\("([^"]*)", "[^"]*", "([^"]*)", "[^"]*", "([^"]*)"', out)
    assert log, "no rebirth log"
    titles = re.findall(r'hud 2 CarouselSetIconEvent\([^)]*"(\d+ - [^"]*)"\)', out)
    assert titles and titles[-1] == "4 - MY ID", f"the carousel isn't on the identity card: {titles[-1:]}"
    card = re.search(r'(\d+) +[\d.]+ hud 2 setCharacterIDEvent\(((?:"[^"]*"(?:, )?){9})\)', out)
    assert card, "no identity card"
    args = re.findall(r'"([^"]*)"', card.group(2))
    print(f"frame {card.group(1)}: card {args}; the rebirth log's name {log.group(1)!r}, age {log.group(2)}, "
          f"job {log.group(3)!r}")
    first, last, job, age, sex, score, kills, survivor, best = args
    assert f"{first} {last}" == log.group(1) and job == log.group(3) and age == log.group(2), "not the survivor's identity"
    assert sex in ("M", "F") and score == "0" and kills == "0" and survivor == "2" and best == "150", "the card's numbers"
    times = [(int(f), t) for f, t in re.findall(r"(\d+) +[\d.]+ hud 2 dps_time_survived\.text = (\d\d:\d\d:\d\d)", out)]
    assert times and times[0][0] == int(card.group(1)), "the time survived isn't written with the card"
    secs = [(f, int(t[:2]) * 3600 + int(t[3:5]) * 60 + int(t[6:])) for f, t in times]
    later = [s for f, s in secs if f >= secs[0][0] + 60]
    assert later and later[0] >= secs[0][1] + 1, "the time survived doesn't count"
    print(f"time survived: {times[0][1]} at frame {times[0][0]}, {len(times)} changes")
    print("ok  the reborn survivor's card: identity, survivor 2, and the time survived")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
