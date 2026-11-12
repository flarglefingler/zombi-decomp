#!/usr/bin/env python3
"""The kills' credit and the score's events (docs/gameplay/score.md).

Two runs in the subway (the Safe House's SUB to SAS state), ZOMBI --headless --score tracing the game player's
score, kills and weapon kills:
  1. the handgun given; new gear (the lock pick kit, 504) at frame 30 and a weapon perk (451) at frame 40;
     then four handgun bullets (weapon type 1, 400 damage) at the nearest zombie a second apart from 3 s.
     Checks: the gear's add 100 (event 6, 0x101F31E0), the perk's 50 (event 5); each kill (the hit's
     credit, 0x1025FDE0) one kill more and a handgun kill more (category 0, 0x1019AB40), 10 for the first
     three (infected, event 1) and for the fourth, John Doe (a former survivor's zombie, +0xE7A), 50 (event 7)
     plus 50 for the handgun's level 1 gained (event 8); the HUD's weapon level "almost" (kind 1) after
     the third and the level gained (kind 2) with the loot log's "LEVEL UP! Level 1" after the fourth.
  2. a bat blow (weapon type 6, no handling category) at 3 s, then a kill paf (0x80000, weapon type 1) at
     4 s. Checks: the bat's kill 10 and a kill, no weapon kill; the kill paf's credit (0x10255510) 10, a
     kill and a handgun kill.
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
START = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,9,55.5,270", "--local-second", "4"]
OPENING = 50  # the M01 opening objectives' rewards
SCORE = re.compile(r"(\d+) +[\d.]+ player score (\d+) kills (\d+) deaths \d+ xp ([-\d ]+)$", re.M)


def run(folder, name, *args):
    save, config = folder / name / "save", folder / name / "config"
    save.mkdir(parents=True)
    config.mkdir(parents=True)
    env = {**os.environ, "ZD_SAVE_DIR": str(save), "ZD_CONFIG_DIR": str(config)}
    result = subprocess.run([*HEADLESS, str(DATA), *START, *args], cwd=ROOT, env=env, text=True,
                            errors="replace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def scores(out):
    return [(int(f), int(s), int(k), [int(x) for x in xp.split()]) for f, s, k, xp in SCORE.findall(out)]


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-kill-credit-") as temp:
        folder = Path(temp)
        out = run(folder, "kills", "--give", "WPN_HandGunBrowningMP_Entity", "--give-item", "504,1,30",
                  "--give-item", "451,1,40", "--zpaf", "0x100032,400,1,6,3,1,4", "--input", "500 .",
                  "--every", "6000", "--score", "--hud")
        melee = run(folder, "melee", "--zpaf", "0x100032,400,6,6,3,1,1", "--zpaf", "0x80000,0,1,6,4,1,1",
                    "--input", "320 .", "--every", "6000", "--score")
    rows = scores(out)
    for f, s, k, xp in rows:
        print(f"kills: frame {f}: score {s} kills {k} xp {xp}")
    got = [(s, k, xp[0]) for f, s, k, xp in rows]
    # The direct start plays M01's opening: its first four objectives validated by the script at frame 0 pay
    # their rewards (10 + 10 + 10 + 20, mission_manager.cpp validate, 0x102E71B0), as the survivor's score after the
    # opening in a real game
    o = OPENING
    want = [(0, 0, 0), (o, 0, 0), (o + 100, 0, 0), (o + 150, 0, 0), (o + 160, 1, 1), (o + 170, 2, 2), (o + 180, 3, 3),
            (o + 280, 4, 4)]
    assert got == want, f"the score, kills and handgun kills: {got}, not {want}"
    assert all(xp[1:] == [0] * 5 for f, s, k, xp in rows), "another category's kills"
    victims = re.findall(r"\d+ +[\d.]+ paf to (\S+) type 0x100032", out)
    print(f"kills: the zombies hit {victims}")
    assert len(victims) == 4 and victims[3] == "Casual_Third_Z0_M_Fat.obj", "not the four zombies"
    kill3, kill4 = rows[6][0], rows[7][0]
    levels = [(int(f), k) for f, k in re.findall(r'(\d+) +[\d.]+ hud 2 displayHUDWeaponLevelEvent\("1", "\d+", "\d+", "(\d)"\)', out)]
    almost = [f for f, k in levels if k == "1" and kill3 <= f < kill4]
    gained = [f for f, k in levels if k == "2" and f >= kill4]
    print(f"kills: the weapon level's almost at {almost}, gained at {gained}")
    assert almost, "no almost after the third kill"
    assert gained, "no level gained after the fourth kill"
    loot = re.search(r'(\d+) +[\d.]+ hud 4 AddLogLootEvent\("logLootLine_\d+", "8", "LEVEL UP! Level 1"', out)
    assert loot and int(loot.group(1)) == gained[0], "no LEVEL UP loot line with the level gained"
    rows = scores(melee)
    for f, s, k, xp in rows:
        print(f"melee: frame {f}: score {s} kills {k} xp {xp}")
    got = [(s, k, xp) for f, s, k, xp in rows]
    want = [(0, 0, [0] * 6), (o, 0, [0] * 6), (o + 10, 1, [0] * 6), (o + 20, 2, [1, 0, 0, 0, 0, 0])]
    assert got == want, f"the bat's and the kill paf's credit: {got}, not {want}"
    print("ok  the kills' score, kill count and weapon kills, the level gained's score, gear's and a perk's")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
