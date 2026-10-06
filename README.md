# zombi-decomp

A functionally accurate decompilation of **ZOMBI / ZombiU** (Ubisoft Montpellier, 2012; PC release 2015).

![progress](https://img.shields.io/badge/progress-~35%25-orange)
![AI function table](https://img.shields.io/badge/AI%20function%20table-186%2F377%20(77%25%20of%20calls)-blue)
![platform](https://img.shields.io/badge/platform-macOS%20%2F%20Metal-lightgrey)

The engine (LyN, from `ZOMBI.exe`) is reimplemented natively in C++20 and Metal. The game code (`Rabbids.win32.f.dll`, the `rabbids::` classes) is recovered function by function and built as its own library, `librabbids.dylib`, which reaches the engine only through the same function table and interfaces the original DLL uses.

"Functionally accurate" means it behaves like the original, not that it matches byte for byte. Every behaviour is traced from the exe, the DLL or the game data, and the address it mirrors is cited in the code. The original's bugs are reproduced and listed. Anything inferred instead of traced is marked and tracked until it's resolved. See [docs/fidelity.md](docs/fidelity.md).

**Progress** is an estimate of how far the game is from being playable start to finish (see [Status](#status)). The **AI function table** figure is measured with `tools/abi_table.py --coverage`: the engine functions the game code calls, and the share of its call sites they cover.

## Requirements

- macOS with Metal (developed on Apple Silicon, macOS 27), the Xcode command line tools, CMake and Ninja.
- Python 3, for the tools and the regression check.
- Your own copy of ZOMBI on Steam (app 339230). No game files are in this repository, and none can be built from it.

## Build

```bash
cmake -S engine -B engine/build -G Ninja && ninja -C engine/build
```

The game data is read from `references/app_339230/depot_339231/Data`, which git ignores; copy or link the Steam depot there, or pass `--data <path>`. The Python tools need a virtual environment:

```bash
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
```

VS Code users get build and run tasks in `.vscode/tasks.json` (Cmd+Shift+B builds).

## Run

Fly around a level state with a free camera:

```bash
engine/build/zd_viewer --wog M01M02_SafeHouseRoomSASS
```

Play: spawn the player, with a weapon, in the Safe House subway:

```bash
engine/build/zd_viewer --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-start 2.62,5.89,55.6,-70 --play-give WPN_BaseballBat_Entity
```

`--list-wogs <text>` lists the 669 level states. In the viewer, `` ` `` opens a developer console (`help`, `give`, `setpos`, `noclip`, `nav_show`, `col_show`, `dev_overlay`, `map`), and commands can be passed at launch as `+name value`. See [docs/engine.md](docs/engine.md) and [docs/devconsole.md](docs/devconsole.md).

## Status

What exists today is a playable slice: you can walk the Safe House and the other levels, fight zombies with the cricket bat and the firearms, and they hunt, attack, bleed and die as in the original. What doesn't exist yet is everything that makes it a game from start to finish: missions, saves, the menus, the inventory.

**Done.** Each item has a spec in `docs/`.
- **Data:** the `.bfz` archives and the formats the engine loads: worlds, visuals, materials, skeletons and animation, sound banks, navmeshes, physics. Every archive in the game reads to the end.
- **Rendering:** deferred and forward passes, live and baked lighting, spot shadows, light shafts, sky, water, fog and smog, particles and effects, decals and projected textures, lens flares, the post-processing chain. Shader maths come from the PC shader cache.
- **Physics:** collision and the character controller (COB, DYN, zones), and MOTION, the in-house rigid-body library. That covers bodies, contacts, joints and motors, deterministic from run to run, and the zombies' ragdolls at the original's switch points.
- **Animation:** the Edge animation runtime and the action trees, with blends and signals.
- **Player:** movement, stamina and breathing, the torch, footsteps, crouching, vaulting, sliding, ladders, doors and their locks, movable shelves, health and death.
- **HUD:** FIRe, the game's Flash 8 / ActionScript 2 player, reimplemented. It runs the game's own HUD movie: prompts, the health bar, the battery gauge, crosshairs, ammo, hit screens.
- **Zombies:** spawning and the outfit and head picks, perception (sight, hearing, the torch, smell), the brain and its pathfinding (Pilot navmeshes, nav links), vaulting and door bashing, punches, grabs and the bite. Also hit reactions, knock-downs, crawlers, finishing blows, and the death animations into ragdolls.
- **Melee:** the cricket bat (swing, shove, criticals), the boots' push and the domino effect.
- **Firearms:** aiming, firing, ballistics and damage, recoil, reloads (magazine, shell by shell, the double-barrelled shotgun), and the weapons' own animations.
- **Gore:** hit bursts, head stages, dismemberment, wounds, blood decals, blood on the camera, arms and weapon.
- **Sound:** sound banks and kits, room ambiences, sound fields cross-fading through doors, emitters, and the game code's sounds.

**In progress or partial**
- **Verification:** every system is being checked against the original. Each item comes out faithful, fixed, or listed for a check in the retail game.
- **Firearms:** automatic fire, muzzle flash, shell ejection, bullet trails.
- **Zombies:** the special zombie types; gaps in the outfit picks.
- **Sound:** per-room reverb, occlusion and obstruction, distance filtering.
- **Platform:** moving the window and input layer to SDL3, for gamepad support.

**Not started**
- Level scripts, missions and objectives; rooms streamed in behind doors.
- Checkpoints and saves; death and rebirth as a new survivor.
- The inventory and backpack, pickups, the hammer and barricades.
- The Prepper pad: scanner, map, backpack screen.
- The main menu, options and localisation; weather.

## How the work is checked

`tools/regress.sh` renders 57 views and runs 123 headless checks against stored baselines. Every change has to come out identical, or have each difference explained, before it's merged.

Two documents keep the differences from the original honest:
- [docs/known-bugs.md](docs/known-bugs.md): 79 bugs of the original game, reproduced on purpose.
- [docs/deviations.md](docs/deviations.md): everything that differs from the original, whether deliberate or temporary until traced.

## Layout

```
engine/src/
  engine/     the exe: one folder per system (graphics, physics, animation, sound, ui, world,
              navigation, data, ai, base), with LyN's own modules inside (k3d, cob, dyn, motion, snd, ...)
  gamecode/   the DLL: rabbids:: classes grouped by class and family, built as librabbids.dylib
  abi/        the boundary between the two: the AI function table and the engine interfaces
  host/       not in the original: macOS platform layer, Metal renderer, the viewer, tools, dev console
  core/       basics both sides compile in
engine/shaders/   Metal shaders
docs/             the specs: formats/, gameplay/, gpe/, player.md, levels.md, conventions.md
tools/            Python tools, the regression check, Ghidra helpers
data/abi_map.csv  every engine function the game code can call, with its exe address
```

The code follows the game's own seams: one concept per file, modules named after LyN's, classes named after the game's. Names that aren't the game's carry a `zd_` prefix. See [docs/conventions.md](docs/conventions.md).

## Ground rules

- **No game files in this repository.** You need your own copy of the game.
- **No Ubisoft source code.** Everything comes from analysing the retail release. Reference material is used for names and structure only, and never copied.
- **Match the original first.** Fixes and enhancements come after the game is complete, behind options, with the original behaviour as the default.

ZOMBI and ZombiU are trademarks of Ubisoft. This project is not affiliated with or endorsed by Ubisoft.

## Related

- [ZOMBI-Manager](https://github.com/flarglefingler/ZOMBI-Manager): a `.bfz` archive browser and Blender importer.
