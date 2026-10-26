# zombi-decomp

A functionally accurate decompilation of **ZOMBI / ZombiU** (latest Steam release; `ZOMBI.exe` SHA-256 `900cdbc6eb92b61781dd72461cdf0eef13d5f05815cd6b44295bd4a0e3f0994e`, `Rabbids.win32.f.dll` SHA-256 `372248bfe1ccfc9c969940eb2beb92907108645b95d07912f6c2f16b18322383`).

![progress](https://img.shields.io/badge/progress-~55%25-orange)
![AI function table](https://img.shields.io/badge/AI%20function%20table-239%2F377%20(86%25%20of%20calls)-blue)
![platform](https://img.shields.io/badge/platform-macOS%20%2F%20Metal-lightgrey)

![Front Gates in ZOMBI](data/github/preview.png)

The LyN engine is reimplemented natively (C++20, Metal) from `ZOMBI.exe`. The game code is recovered from `Rabbids.win32.f.dll` into its own library, behind the same function table and interfaces the original uses. Behaviour is traced from the binaries and data, with addresses cited in the code. The original's bugs are reproduced ([docs/known-bugs.md](docs/known-bugs.md)), and every difference is logged ([docs/deviations.md](docs/deviations.md)). Progress is an estimate of the way to a game playable start to finish; the function table figure comes from `tools/abi_table.py --coverage`.

## Build and run

Needs macOS with Metal, CMake, Ninja, Python 3, and your own copy of the game in `references/app_339230/depot_339231` (git-ignored). The first configure downloads two pinned releases, checked against their SHA-256: SDL3, built in, and FFmpeg, built as a small Bink-only library for the game's videos ([docs/engine.md](docs/engine.md)). No video or other game file is ever stored in the repository.

```bash
cmake -S engine -B engine/build -G Ninja && ninja -C engine/build
ninja -C engine/build zombi_data   # once: an APFS clone of the game's Data into the app (no extra disk)
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
open engine/build/ZOMBI.app
```

The build makes one macOS app, `ZOMBI.app`. Opened plainly it boots like the game: the logos, the start screen and the main menu, then New Game or Continue. Without `zombi_data` it finds a `Data` folder next to the app, or asks for the game's Data folder on the first launch and remembers it. A level can also be started directly from the app's executable, for example `engine/build/ZOMBI.app/Contents/MacOS/ZOMBI --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play`; `ZOMBI --headless` runs the player without a window for the regression checks. In the game, `` ` `` opens the developer console. More in [docs/engine.md](docs/engine.md) and [docs/devconsole.md](docs/devconsole.md), and as VS Code tasks.

## Status

**Done:**
- the archives and every format the engine loads, including the game's script language (SCR) and its cinematic events (EVE);
- rendering: lighting, shadows, shafts, sky, water, fog, particles, decals, post-processing, the render-parameter blocks and their fades;
- physics: the character controller and MOTION (rigid bodies, ragdolls, props, hanging objects, queries), checked against the exe's own code;
- animation;
- the player: movement, the torch, crouching, vaulting, ladders, doors, breathing;
- the HUD and menus, through FIRe, a reimplemented Flash 8 / AS2 player: the start screen, the main menu, the settings, the pause menu;
- zombies: perception, brain, pathfinding, ladders, attacks, hit reactions, deaths, and every special type;
- melee, firearms (automatic fire, the crossbow, scopes), gore;
- the hammer: nailing barricades, zombies breaking them, ripping planks off;
- sound and music: banks, ambiences, sound fields, reverb, occlusion through walls and doors, the world's pause, the music system;
- cinematics and the Bink videos: the logos, the intro, loading and rebirth films, the CCTV monitors;
- the game flow: the session start, level scripts, missions and objectives, dialogues, area changes and their loading, rooms streamed behind doors;
- the inventory: pickups, the weapon wheel, quick slots, quest items, the backpack screen on PC with mouse drag and drop;
- death and rebirth as the next survivor: the death screen, the rebirth film, the wake-up and the survivor's name card;
- saves: beds, checkpoints, continue;
- rain and Front Gates thunder;
- the Prepper pad's scanner;
- SDL3, the gamepad and rumble.

**In progress:**
- the rest of the level scripts' methods, mission by mission (the Nightmare and mission 1 play from start to finish, horde included; mission 2 has begun);
- the Prepper pad's remaining scanner and mission integrations.

**Not started:**
- throwables, fire and explosives (flares, grenades, molotovs, explosive barrels, gas tanks);
- water play: floating objects, wading, deep water;
- the Prepper pad's map and minimap;
- Uplay rewards and the credits;
- one `ZOMBI` application in place of the developer viewer.

`tools/regress.sh` (154 renders, 311 headless checks) has to pass before engine-wide changes are merged; smaller changes use the checks prescribed in [docs/roadmap.md](docs/roadmap.md). Specs are in [docs/](docs/).

## Rules

No game files and no Ubisoft source code in this repository; reference material is used for names and structure only. Match the original first: fixes and enhancements come after the game is complete, behind options.

ZOMBI and ZombiU are trademarks of Ubisoft. This project is not affiliated with or endorsed by Ubisoft.
