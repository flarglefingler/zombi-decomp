#!/usr/bin/env python3
"""The profile's difficulty on the zombies and the player (docs/gameplay/zombies.md 2.4, 4.4).

The menu's Chicken and Survival choices are bytes of the profile (SM+0xAFD easyMode, SM+0xAFE
survivorMode, read by 0x101BD080 / 0x101BD280); the DLL chooses its numbers by them. Three runs of
ZOMBI --headless in the Safe House subway, Normal, --chicken and --survival, the subway's roaming zombie
punching the player once:
  - its health is 350 x 1, 0.5 (m_Health_EasyCoef) or 1.5 (m_Health_SurvivorCoef): 350, 175, 525
    (BunnyActor 0x1009B940 -> 0x100967E0);
  - its punch (the paf 0x1008001 and the player's health after it) is 20 x 1, 0.625 or 1.5: 20, 12.5, 30
    (0x10096730);
and a run of the Safe House room, the player running, whose stamina at frame 400 follows the profile's
Easy values (0x100E09F0: m_Stamina_*_Easy): 0.375 in Normal and Survivor, 0.400 in Easy.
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

SUBWAY = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,3.3,55.5,270", "--local-second", "4",
          "--zombie", "Roaming_00", "--input", "300 .", "--every", "60", "--melee"]
ROOM = ["--wog", "M01M02_SafeHouseRoomSASS", "--input", "300 W+LShift\n200 .", "--every", "100"]
MODES = [("normal", [], 350.0, 20.0, 80.0, 0.375),
         ("chicken", ["--chicken"], 175.0, 12.5, 87.5, 0.400),
         ("survival", ["--survival"], 525.0, 30.0, 70.0, 0.375)]


def run(folder, name, *args):
    save, config = folder / name / "save", folder / name / "config"
    save.mkdir(parents=True)
    config.mkdir(parents=True)
    env = {**os.environ, "ZD_SAVE_DIR": str(save), "ZD_CONFIG_DIR": str(config)}
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True,
                            errors="replace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-zombie-difficulty-") as temp:
        folder = Path(temp)
        for name, flags, health, punch, player, stamina in MODES:
            out = run(folder, name + "-subway", *SUBWAY, *flags)
            zombie = [float(h) for h in re.findall(r"zombie LD_Spawner_Scripted_Roaming_00\.obj st 0 at .* hp ([\d.]+) ", out)]
            punches = [float(d) for d in re.findall(r"paf to \S+ type 0x1008001 dmg ([\d.]+)", out)]
            hurt = [float(h) for h in re.findall(r"melee hp ([\d.]+)/100\.0 .*", out) if float(h) < 100.0]
            print(f"{name}: zombie health {zombie[:1]}, first punch {punches[:1]}, player health after it {hurt[:1]}")
            assert zombie and set(zombie) == {health}, f"{name}: the zombie's health {set(zombie)}, not {health}"
            assert punches and punches[0] == punch, f"{name}: the punch {punches[:1]}, not {punch}"
            assert hurt and hurt[0] == player, f"{name}: the player's health after the punch {hurt[:1]}, not {player}"
            out = run(folder, name + "-room", *ROOM, *flags)
            rows = re.findall(r"^ +(\d+) +[\d.]+ +14 +\d +[-\d.]+ +(?:[-\d.]+ +){9}([\d.]+) ", out, re.M)
            stam = {int(f): float(s) for f, s in rows}
            print(f"{name}: stamina after 5 s of running {stam.get(400)}")
            assert stam.get(400) == stamina, f"{name}: the stamina at frame 400 {stam.get(400)}, not {stamina}"
    print("ok  the profile's difficulty: zombie health, punch, the player's stamina")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
