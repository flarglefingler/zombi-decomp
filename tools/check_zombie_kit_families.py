#!/usr/bin/env python3
"""A level state's zombie kit and the families it can make (docs/gameplay/zombies.md 7.7, Per level).

Each level state names one zombie kit, `_kit_ZombiePuppet_<area>.wog`, and only the outfit managers of
the kit's worlds register with the characters manager (0x102C7AA0 -> 0x102BC8B0), so a spawner whose
family set the area's kit lacks makes no zombie (the pick chain, 0x102BCAB0: "none registered, no zombie").
The data has ten such spawners, none of them in a state that has the family: the bunker's
`SPW_ZombieCanalisation($E6D)` (ScotGuard), `WP($E6D)_0`, `_19`, `_20` (Cop), the Church's
`AI_ZombSpawner_Circus_DeadOnGrill _1` and `AI_ZombSpawner_DamePipi($53D)` (ScotGuard), and four revisit
spawners whose sets add RavenOfDee. Two runs of ZOMBI --headless --zombies:
  - the Church, the circus's two dead bodies on the grill applied: `_0` (a Cop) is made, `_1` (a ScotGuard,
    which the Church's kit lacks) is not;
  - the bunker, near the canalisation's grille: the OmegaGuards `SPW_Zombie_Grille01` / `02` are made, the
    canalisation's ScotGuard `SPW_ZombieCanalisation($E6D)` is not.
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

CHURCH = ["--wog", "M13_ChurchCircustoChurchCatacombs", "--start", "96,12,6.2,0", "--zapply", "DeadOnGrill"]
BUNKER = ["--wog", "M15_BunkerDocLabSASS", "--start", "-48,-33,0.02,180"]


def made(folder, name, *args):
    """The spawners that made a zombie (the --zombies spawner status rows) and the kit's managers."""
    save, config = folder / name / "save", folder / name / "config"
    save.mkdir(parents=True)
    config.mkdir(parents=True)
    env = {**os.environ, "ZD_SAVE_DIR": str(save), "ZD_CONFIG_DIR": str(config)}
    result = subprocess.run([*HEADLESS, str(DATA), *args, "--input", "200 .", "--every", "100", "--zombies"], cwd=ROOT,
                            env=env, text=True, errors="replace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}")
    spawned = set(re.findall(r"^ +\d+ +[\d.]+ spawner (\S.*?\.obj) status ", result.stdout, re.M))
    kit = re.findall(r"player: (\d+) of the zombies' kit managers \((\S+)\)", result.stdout + result.stderr)
    return spawned, kit


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-kit-families-") as temp:
        folder = Path(temp)
        church, church_kit = made(folder, "church", *CHURCH)
        bunker, bunker_kit = made(folder, "bunker", *BUNKER)
    print(f"kit families: the Church's kit {church_kit}, made {sorted(church)}")
    print(f"kit families: the bunker's kit {bunker_kit}, made {sorted(bunker)}")
    assert "AI_ZombSpawner_Circus_DeadOnGrill _0.obj" in church, "the Cop on the grill (the Church's kit has Cop)"
    assert "AI_ZombSpawner_Circus_DeadOnGrill _1.obj" not in church, "the ScotGuard on the grill (the Church's kit lacks it)"
    assert {"SPW_Zombie_Grille01.obj", "SPW_Zombie_Grille02.obj"} <= bunker, "the bunker's OmegaGuards"
    assert "SPW_ZombieCanalisation($E6D).obj" not in bunker, "the canalisation's ScotGuard (the bunker's kit lacks it)"
    print("ok  a family the area's kit lacks makes no zombie")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
