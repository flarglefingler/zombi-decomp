# Code cleanup

[README.md](README.md) has this folder's rules. The idea is the user's (2026-10-17). The docs hold plenty of information; the code is the problem. Everything is everywhere, and so far it has had only the bare minimum of cleaning. After the milestone, one pass reorganises the code and makes it readable. It changes how the code is laid out and reads, never what it does.

## 1. Where the code is now (measured 2026-10-17, main `6a4005ec`)

- **Size:** 1,521 source files in `engine/src`, about 209,000 lines.

### 1.1 Structure

- **The boundary between the engine and the gamecode is clean.** The gamecode includes only `rabbids/`, `abi/`, `reflx/` and `core/`, with no direct engine includes, so the mess is inside each side, not across it.
- **Catch-all files.**
  - `gamecode/rabbids/tools.cpp`: 1,118 lines and 58 includes. It's the tools' window into every gamecode system.
  - `host/tools/player.cpp`: 2,976 lines.
  - `host/app/viewer.cpp`: 1,877 lines and 47 includes.
  - Each mixes command-line parsing, test fixtures, scripted input, capture and inspection.
  - Test fixtures (direct starts, `--play-*` hooks) also reach into 11 files of the game and engine themselves.
- **Copied helpers.**
  - The same small helper is written again in several files: `readVec3` and `enumValue` in 5 files each; `unit`, `sub`, `add`, `row` and `nonNull` in 4.
  - About 330 length-squared expressions are written out by hand.
  - Some of those deliberately keep the original's order of float operations. A shared helper has to keep it, named by its order.
- **Managers reached from everywhere.** `PlayerManager::instance()` has 205 callers, `Universe` 109, `DRCManager` 102, `AIManager` 74 and `GameManager` 61. They stand in for the original's manager block, reached through the universe (`U+0x58` and its neighbours), but the calls are scattered with no single pattern.
- **Stand-ins left behind.** 52 files carry "stand-in" comments: code that covered an untraced piece. Some have since been replaced by the traced code and may be dead; others are still needed. Each is either retired or confirmed.
- **Crowded folders:**

  | Folder | Files |
  |---|---|
  | `engine/physics/mot/collision` | 73 |
  | `gamecode/rabbids/behaviours/player` | 66 |
  | `gamecode/rabbids/managers` | 63 |
  | `tools/` | 48 |
  | `gamecode/rabbids/bunny` | 47 |
  | `gamecode/rabbids/gpe` | 46 |
  | `gamecode/rabbids/behaviours/bunny` | 44 |
  | `host/devconsole` | 38 |

- **The largest files:**

  | File | Lines |
  |---|---|
  | `host/tools/player.cpp` | 2,976 |
  | `engine/sound/snd/slib/system.cpp` | 1,890 |
  | `host/app/viewer.cpp` | 1,877 |
  | `gamecode/rabbids/flow/save_manager.cpp` | 1,602 |
  | `engine/world/wor/objects.cpp` | 1,485 |
  | `host/render/metal/renderer_impl.h` | 1,482 |

- **Some spread is the game's own, and stays.** One feature spans the game's classes exactly as it does in the DLL. A molotov, for example, is the weapon, the projectile, the explosion effect, the fire zone, the player's behaviour and the HUD. Merging those would break the mirror. The goal is that each class's code sits in its class's folder, and nothing else's does.

### 1.2 Density

- **Fully squashed lines are rare.** About 50 lines run past 200 characters, and about 50 hold four or more statements. Most are in two places:
  - the generated `abi/ai_function_table.h` (fix `tools/abi_table.py`, not the file);
  - the SCR evaluator's opcode switch.
- **The common problem is density.** 40 files of 150 lines or more have under 4% blank lines, `host/tools/player.cpp` among them with almost none. The patterns:
  - a function's steps run together;
  - long conditions sit on one line, and ifs nest without braces;
  - arguments go unnamed, such as `0, false, i64(0xFFFFFFFFu), -1, -1, 0`;
  - about 20,000 of the 32,000 comment lines cite an address without saying in plain words what the code does.

## 2. Until then

New code follows the conventions' "Write for a reader" rule ([../conventions.md](../conventions.md) 4). Code nobody is otherwise changing isn't reworked before the milestone, because a sweep now would conflict with every open branch.

## 3. The pass

Four steps, in this order. Moves made after hand edits would conflict with them, so the mechanical steps go first.

1. **Formatting, mechanical.**
   - Add a `.clang-format`. Choose its style once, close to the code's current look: 4-space indents and about 120 columns.
   - Run it over everything, one commit per top-level folder, with nothing else in those commits.
   - List those commits in `.git-blame-ignore-revs`.
   - Generated files are excluded, and their generators are fixed.
   - Nothing else may be in flight during this step.
2. **Organisation, moves only.**
   - Split the crowded folders by the game's own classes and families ([../conventions.md](../conventions.md) 1).
   - Split the catch-all and largest files by responsibility. `rabbids/tools.cpp` becomes one tools file per system, next to that system. `viewer.cpp` and `player.cpp` split into their command line, fixtures, scripted input, capture and inspection.
   - Commits that move code contain no edits, so `git log --follow` keeps the history.
3. **Structure,** one change per commit:
   - **The test fixtures leave the game.** The direct-start and `--play-*` hooks inside the game and engine move behind one test-support interface on the host side. The game's own code then reads as the game.
   - **One copy of each helper,** in `core/` or the module that owns it. Float-order variants are named by their order, so results stay identical.
   - **One way to reach the managers,** mirroring the original's path through the universe.
   - **Every stand-in is retired or confirmed.** Retired ones are deleted; confirmed ones keep their [I] note and their row in [../deviations.md](../deviations.md).
   - **Dead code goes:** functions, flags and fixtures that nothing uses any more. The compiler's unused warnings and a call graph find them.
4. **Readability, by hand,** one module per agent, in parallel worktrees:
   - blank lines between a function's steps;
   - braces on nested conditions, and long conditions broken up;
   - names or comments for magic numbers and runs of unnamed arguments, where the original's meaning is known;
   - a plain line on every mirrored function saying what it does, above its address comment;
   - every tool answers `--help`.

   The address comments and the original's order of operations stay. A function that mirrors one of the original's stays one function, so the mirror still lines up with the exe or DLL. Our own code (`host/`, the tools) can be split freely.

## 4. Checks

- **Every step must come out identical,** so the full regression suite is right here: renders and texts, run once per step at `-j 2`, not once per commit. Any difference means a mistake, never something to re-baseline.
- **The build stays as warning-free as it is now.**
- **The docs cite file paths everywhere.** After the moves, a script lists every cited path that no longer exists, and the docs are fixed in the same commits.
- **Progress is measured.** A small script reports this page's numbers: catch-all files, copied helpers, stand-ins, dense files, crowded folders, the largest files. Each step shows them going down.
