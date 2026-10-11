# zombi-decomp

A functionally accurate decompilation of **ZOMBI / ZombiU** (latest Steam release; `ZOMBI.exe` SHA-256 `900cdbc6eb92b61781dd72461cdf0eef13d5f05815cd6b44295bd4a0e3f0994e`, `Rabbids.win32.f.dll` SHA-256 `372248bfe1ccfc9c969940eb2beb92907108645b95d07912f6c2f16b18322383`).

![progress](https://img.shields.io/badge/progress-~50%25-orange)
![AI function table](https://img.shields.io/badge/AI%20function%20table-225%2F377%20(83%25%20of%20calls)-blue)
![platform](https://img.shields.io/badge/platform-macOS%20%2F%20Metal-lightgrey)

![Front Gates in zd_viewer](data/github/preview.png)

The LyN engine is reimplemented natively (C++20, Metal) from `ZOMBI.exe`. The game code is recovered from `Rabbids.win32.f.dll` into its own library, behind the same function table and interfaces the original uses. Behaviour is traced from the binaries and data, with addresses cited in the code. The original's bugs are reproduced ([docs/known-bugs.md](docs/known-bugs.md)), and every difference is logged ([docs/deviations.md](docs/deviations.md)). Progress is an estimate of the way to a game playable start to finish; the function table figure comes from `tools/abi_table.py --coverage`.

## Build and run

Needs macOS with Metal, CMake, Ninja, Python 3, and your own copy of the game in `references/app_339230/depot_339231` (git-ignored). The first configure downloads SDL3 (a pinned release, built in; [docs/engine.md](docs/engine.md)).

```bash
cmake -S engine -B engine/build -G Ninja && ninja -C engine/build
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
engine/build/zd_viewer --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-start 2.62,5.89,55.6,-70 --play-give WPN_BaseballBat_Entity
```

In the viewer, `` ` `` opens the developer console. More in [docs/engine.md](docs/engine.md) and [docs/devconsole.md](docs/devconsole.md), and as VS Code tasks.

## Status

**Done:**
- the archives and every format the engine loads;
- rendering: lighting, shadows, shafts, sky, water, fog, particles, decals, post-processing;
- physics: the character controller and MOTION (rigid bodies, ragdolls, props, hanging objects, queries), checked against the exe's own code;
- animation;
- the player: movement, the torch, crouching, vaulting, ladders, doors, breathing;
- the HUD, through FIRe, a reimplemented Flash 8 / AS2 player;
- zombies: perception, brain, pathfinding, ladders, attacks, hit reactions, deaths, and every special type;
- melee, firearms (automatic fire, the crossbow, scopes), gore;
- sound: banks, ambiences, sound fields, reverb, occlusion through walls and doors;
- the game flow: the session start, level scripts, missions and objectives, dialogues, area changes, rooms streamed behind doors;
- the inventory: pickups, the weapon wheel, quick slots, quest items, the backpack's logic;
- death and rebirth as the next survivor, including the third-person views and the backpack screen on PC;
- saves: beds, checkpoints, continue;
- rain and Front Gates thunder;
- the Prepper pad's scanner;
- SDL3, the gamepad and rumble.

**In progress:**
- the rest of the level scripts' methods, mission by mission;
- the Prepper pad's remaining scanner and mission integrations.

**Not started:**
- cinematics and Bink videos;
- the Prepper pad's map and minimap;
- the hammer;
- menus and options.

`tools/regress.sh` (124 renders, 242 headless checks) has to pass before engine-wide changes are merged; smaller changes use the checks prescribed in [docs/roadmap.md](docs/roadmap.md). Specs are in [docs/](docs/).

## Rules

No game files and no Ubisoft source code in this repository; reference material is used for names and structure only. Match the original first: fixes and enhancements come after the game is complete, behind options.

ZOMBI and ZombiU are trademarks of Ubisoft. This project is not affiliated with or endorsed by Ubisoft.
