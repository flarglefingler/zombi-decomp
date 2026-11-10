#!/usr/bin/env python3
"""The enemy manager's Weapon_Level switch (docs/gameplay/zombies.md 5.9).

The enemy manager's update (0x10292D70) sets the sound switch 9, Weapon_Level, to the handling level
(0x1019ABE0 -> 0x10289C40) of the weapon player 0's actor holds (+0xDE0, its category +0x5A4), 0 without
one. A run in the Safe House subway, ZOMBI --headless --switches: the Browning given, then four handgun
bullets (400 damage, a second apart from 3 s) killing the nearest zombies. The weapon's level is 0 until the
fourth kill gains level 1 (the kill credit's check, tools/check_kill_credit.py), so the switch reads 0 up to
the third kill and 1 from the fourth. A run with the bat (no handling category) keeps it 0.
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


def levels(out):
    """(kills, Weapon_Level) at each --every row."""
    rows, kills = [], 0
    for line in out.splitlines():
        m = re.search(r"player score \d+ kills (\d+) ", line)
        if m:
            kills = int(m.group(1))
        m = re.search(r"switches MC_State \d+ Weapon_Level (\d+)", line)
        if m:
            rows.append((kills, int(m.group(1))))
    return rows


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-weapon-level-") as temp:
        folder = Path(temp)
        gun = levels(run(folder, "gun", "--give", "WPN_HandGunBrowningMP_Entity", "--zpaf", "0x100032,400,1,6,3,1,4",
                         "--input", "500 .", "--every", "10", "--switches", "--score"))
        bat = levels(run(folder, "bat", "--give", "WPN_BaseballBat_Entity", "--input", "100 .", "--every", "10",
                         "--switches", "--score"))
    seen = sorted(set(gun))
    print(f"weapon level: the Browning (kills, Weapon_Level) {seen}")
    for kills, level in gun:
        assert level == (1 if kills >= 4 else 0), f"the Browning at {kills} kills: Weapon_Level {level}"
    assert any(kills >= 4 and level == 1 for kills, level in gun), "the fourth kill never raised Weapon_Level"
    assert all(level == 0 for _, level in bat), f"the bat's Weapon_Level {sorted(set(bat))}, not 0"
    print("ok  Weapon_Level follows the weapon in hand's handling level")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
