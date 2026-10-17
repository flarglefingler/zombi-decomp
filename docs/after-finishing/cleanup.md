# Cleanup: an uplift for the code and the docs

[README.md](README.md) has this folder's rules. The idea is the user's (2026-10-17). After the milestone, one pass leaves the code and the docs usable by anyone with some experience in this kind of work, AI or not. It changes how the code is laid out and reads, never what it does: parity with retail stays exactly as it is.

## 0. What changes and what doesn't

**Stays as it is:**
- what the code does and the order it does it in;
- the original's function boundaries, so each function still lines up with the exe or the DLL;
- the game's own names: classes, reflection fields (`m_*`), table functions;
- the address comments, which already work well.

**Changes:**
- the folder hierarchy;
- how files are split;
- formatting and spacing;
- our own local names;
- duplicated helpers and leftovers;
- how the docs are organised.

## 1. The hierarchy

### 1.1 Where it is now (measured 2026-10-17, main `70ce04de`)

- **The boundary between the engine and the gamecode is clean.** The gamecode includes only `rabbids/`, `abi/`, `reflx/` and `core/`, so the mess is inside each side.
- **Classes split over several files lie flat beside other classes.** 39 such families, 302 files in all, sit in a shared folder instead of a folder of their own. `player/playable_actor/` and `player/human_puppet_third/` already show the right shape.
- **The player folder today** is two class folders, plus `human_puppet_fps_*` (8 files), `player_manager_*` (7), `player_controller_*` (3) and three files of `zd_Player`'s methods with other names (`player_cameras.cpp`, `player_drc_level.cpp`, `player_items_seen.cpp`).
- **The weapons folder** has `weapon_entity_*` (14 files) and `weapon_puppet_*` (4) beside the perks, the stats and the attack types.
- **The other biggest families:**

  | Family | Files |
  |---|---|
  | `scripts/trigger_*` | 20 |
  | `bunny/bunny_actor_*` | 17 |
  | `behaviours/behaviour_*` | 15 |
  | `drc/app_inventory_*` | 13 |
  | `act/tree/node_*` | 12 |
  | `mot/shapes/shape_*` | 11 |
  | `motion/physics_*` | 10 |

  The crowded folders are `mot/collision` (73 files), `behaviours/player` (66) and `managers` (63).
- **Catch-all files.**
  - `gamecode/rabbids/tools.cpp`: 1,118 lines and 58 includes. It's the tools' window into every gamecode system.
  - `host/tools/player.cpp`: 2,976 lines.
  - `host/app/viewer.cpp`: 1,877 lines.
  - Each mixes command-line parsing, test fixtures, scripted input, capture and inspection.
  - Test fixtures (direct starts, `--play-*` hooks) also reach into 11 files of the game and engine themselves.

### 1.2 The target

- **A class with more than two files gets a folder named after it.** File names keep their class prefix, the way `playable_actor/` does, so a file's name is unique in the whole tree.
- **The player folder, for example:**

  ```
  player/
    human_puppet_fps/      human_puppet_fps.h/.cpp, _arms, _crouch, _footsteps, _generic_actions, _lower_body, _recoil
    human_puppet_third/    (as now)
    playable_actor/        (as now)
    player_controller/     player_controller.h/.cpp, _weapon
    player_manager/        player_manager.h/.cpp, _cinematic, _keys, _minimap, _pad, _touch,
                           and zd_Player's methods: player_cameras, player_drc_level, player_items_seen
    pad_rumble.h/.cpp
  ```

- **The weapons folder:** `weapon_entity/` (the base and its subclasses: hand-to-hand, disposable, trap, with their parts), `weapon_puppet/`, and `perks/` (`weapon_perk_for_upgrade`, `weapon_handling_upgrade`), with `attack_type`, `weapon_stats` and `weapon_hits` beside them.
- **Crowded folders split by the game's own families** ([../conventions.md](../conventions.md) 1): the collision folder by shape and algorithm, the behaviours by family, the managers by manager.
- **Catch-all files split by responsibility.**
  - `rabbids/tools.cpp` becomes one tools file per system, next to that system.
  - `viewer.cpp` and `player.cpp` split into their command line, fixtures, scripted input, capture and inspection.
  - **The test fixtures leave the game:** the hooks inside the game and engine move behind one test-support interface on the host side, so the game's code reads as the game.

## 2. The code

### 2.1 Where it is now

- **It's dense more than squashed.** About 100 lines are fully squashed, mostly in the generated `abi/ai_function_table.h` and the SCR evaluator's opcode switch. But 40 files of 150 lines or more have under 4% blank lines, `host/tools/player.cpp` among them with almost none. The patterns:
  - a function's steps run together;
  - long conditions sit on one line, and ifs nest without braces;
  - arguments go unnamed, such as `0, false, i64(0xFFFFFFFFu), -1, -1, 0`;
  - local names are a letter or two: `n`, `d`, `pm`.
- **Copied helpers.**
  - `readVec3` and `enumValue` are written again in 5 files each; `unit`, `sub`, `add`, `row` and `nonNull` in 4.
  - About 330 length-squared expressions are written out by hand.
- **Managers reached from everywhere.** `PlayerManager::instance()` has 205 callers, `Universe` 109, `DRCManager` 102, with no single pattern for the original's path through the universe.
- **Stand-ins left behind.** 52 files carry "stand-in" comments, and some of that code has since been replaced by traced code.

### 2.2 The target: code that speaks for itself

- **Spacing:** one statement per line, a blank line between a function's steps, braces on nested conditions, long conditions broken up.
- **Local names say what they hold:** `toPlayer`, not `d`; `playerManager`, not `pm`.
  - Magic numbers and runs of unnamed arguments get a name or a comment wherever the original's meaning is known.
  - The game's own names stay as they are.
- **One copy of each helper,** in `core/` or the module that owns it.
  - Some hand-written expressions keep the original's order of float operations on purpose. Their shared helper keeps that order and is named for it, so results stay identical.
- **One way to reach the managers,** mirroring the original's path through the universe.
- **Every stand-in is retired or confirmed.** Retired ones are deleted; confirmed ones keep their [I] note and their row in [../deviations.md](../deviations.md).
- **Dead code goes:** functions, flags and fixtures that nothing uses any more.
- **Generated files** (`abi/ai_function_table.h`) are fixed in their generator.
- **Every tool answers `--help`.**

## 3. The docs

### 3.1 Where they are now

- **The content is good, but the files have grown since the project's start.** There are about 560,000 words in all. The largest:

  | File | Words |
  |---|---|
  | `deviations.md` | 49,000 |
  | `player.md` | 34,000 |
  | `gameplay/zombies.md` | 30,000 |
  | `gameplay/firearms.md` | 26,000 |
  | `engine.md` | 24,000 |
  | `formats/motion.md` | 21,000 |
  | `formats/sound.md` | 18,000 |

- **Specs are mixed with work logs.** About 400 lines record test runs, commit hashes, status notes and dates inside the specs themselves. Git's history and the commit messages already keep those.

### 3.2 The target

- **Big docs are split by topic into a folder with an index page.** The game flow already works this way: `gameplay/flow.md` plus `gameplay/flow/`.
  - For example, `player.md` becomes `player/` (the camera, movement, the first-person puppet, the third person, the controller and the manager).
  - `engine.md` splits into building and running, the layout, the tools, and the debug variables.
- **`deviations.md` and `known-bugs.md` are split by system,** with their numbers kept, so every existing `T27` or `#103` reference still resolves.
- **Specs say what is, not how we got there.** Test runs, commit hashes and status notes leave the specs; anything still useful moves to one verification log.
- **Every doc opens with a short plain overview** of what the system does, before its addresses and details.
- **No content is lost.** A link checker confirms that every link and every cited code path still resolves.

## 4. The order

The mechanical steps go first, because moves made after hand edits would conflict with them.

1. **Formatting, mechanical.**
   - Add a `.clang-format`. Choose its style once, close to the code's current look: 4-space indents and about 120 columns.
   - Run it over everything, one commit per top-level folder, with nothing else in those commits.
   - List those commits in `.git-blame-ignore-revs`.
   - Nothing else may be in flight during this step.
2. **The hierarchy, moves only** (1.2). Commits that move code contain no edits, so `git log --follow` keeps the history. The docs' cited paths are fixed in the same commits.
3. **Structure** (2.2): helpers, the managers' access, the fixtures, stand-ins, dead code. One kind of change per commit.
4. **Readability by hand** (2.2): spacing, names, comments, one module per agent in parallel worktrees.
5. **The docs** (3.2). They can run alongside 3 and 4, since they touch different files.

## 5. Checks

- **Every code step must come out identical,** so the full regression suite is right here: renders and texts, run once per step at `-j 2`, not once per commit. Any difference means a mistake, never something to re-baseline.
- **The build stays as warning-free as it is now.**
- **A link checker** covers the docs' links and cited code paths after every move.
- **Progress is measured.** A small script reports this page's numbers: flat class families, catch-all files, copied helpers, stand-ins, dense files, crowded folders, the largest files and docs. Each step shows them going down.
