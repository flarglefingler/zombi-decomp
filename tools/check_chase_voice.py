#!/usr/bin/env python3
"""The chase's voice at its first switch to speed category 2 (docs/gameplay/zombies.md 4.5).

The chase behaviour's update (0x100A0B90) sets the zombie's speed category by its distance to the target;
the first switch to 2 (0x100D01D0) plays voice item 7 (0x10274E90, `Zmb_Bsc_*_Vox_Attack_Scr_Near_Zone_IA`)
when the target is off the screen of its game player's main view (CAM_View3Dto2D at the zombie's position:
behind the camera or past the left or right edge). Two runs in the Safe House subway with the roaming
zombie chasing the player, ZOMBI --headless --sound:
  - the player facing away (yaw 160): the shout plays once, as the zombie closes to 6 m;
  - the player facing the zombie (yaw -20): the zombie is on the screen and nothing plays.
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

SHOUT = re.compile(r"^ +(\d+) +[\d.]+ sound \S*Vox_Attack_Scr_Near_Zone_IA\S* ", re.M)


def run(folder, name, yaw):
    save, config = folder / name / "save", folder / name / "config"
    save.mkdir(parents=True)
    config.mkdir(parents=True)
    env = {**os.environ, "ZD_SAVE_DIR": str(save), "ZD_CONFIG_DIR": str(config)}
    args = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", f"-5.01,8.13,55.5,{yaw}", "--input", "400 .",
            "--every", "100", "--zombie", "Roaming_00", "--sound"]
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}")
    return [int(f) for f in SHOUT.findall(result.stdout)]


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-chase-voice-") as temp:
        folder = Path(temp)
        away = run(folder, "away", 160)
        facing = run(folder, "facing", -20)
    print(f"chase voice: player facing away, shouts at frames {away}; facing the zombie, {facing}")
    assert len(away) == 1, f"off screen the zombie shouts once, not {away}"
    assert not facing, f"on screen the zombie stays quiet, not {facing}"
    print("ok  the first switch to category 2 shouts only off the target's screen")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
