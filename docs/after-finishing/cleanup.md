# Code cleanup

[README.md](README.md) has this folder's rules. The idea is the user's (2026-10-17): after the milestone, one pass over the code's readability and organisation. It changes how the code reads, never what it does.

## 1. Where the code is now (measured 2026-10-17, main `bd5d37eb`)

- **Size:** 1,521 source files in `engine/src`, about 209,000 lines.
- **Fully squashed lines are rare.** About 50 lines run past 200 characters, and about 50 hold four or more statements. Most are in two places:
  - the generated `abi/ai_function_table.h` (made by `tools/abi_table.py`: fix the generator, not the file);
  - the SCR evaluator's opcode switch (`engine/world/scr/evaluator.cpp`).
- **The common problem is density.** 40 files of 150 lines or more have under 4% blank lines. For example:
  - `host/tools/player.cpp`: 2,976 lines and almost no blank ones;
  - `host/app/viewer.cpp`, `gamecode/rabbids/tools.cpp`, `host/render/metal/` and many GamePad apps (`gamecode/rabbids/drc/`).

  The patterns: a function's steps run together with no blank lines; long conditions sit on one line; ifs nest without braces; arguments go unnamed, such as `0, false, i64(0xFFFFFFFFu), -1, -1, 0`.
- **The largest files:**

  | File | Lines |
  |---|---|
  | `host/tools/player.cpp` | 2,976 |
  | `engine/sound/snd/slib/system.cpp` | 1,890 |
  | `host/app/viewer.cpp` | 1,877 |
  | `gamecode/rabbids/flow/save_manager.cpp` | 1,602 |
  | `engine/world/wor/objects.cpp` | 1,485 |
  | `host/render/metal/renderer_impl.h` | 1,482 |

- **The most crowded folders:**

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

## 2. Until then

New code follows the conventions' "Write for a reader" rule ([../conventions.md](../conventions.md) 4). Code nobody is otherwise changing isn't reformatted before the milestone, because a sweep now would conflict with every open branch.

## 3. The pass

Three steps, in this order. Moves made after hand edits would conflict with them, so the mechanical steps go first.

1. **Formatting, mechanical.**
   - Add a `.clang-format`. Choose its style once, close to the code's current look: 4-space indents and about 120 columns.
   - Run it over everything, one commit per top-level folder, with nothing else in those commits.
   - List those commits in `.git-blame-ignore-revs`, so `git blame` looks past them.
   - Generated files are excluded; their generators are fixed instead.
   - Nothing else may be in flight during this step, since it touches every file.
2. **Organisation, moves only.**
   - Split the crowded folders by the game's own classes and families ([../conventions.md](../conventions.md) 1). For example: the collision folder by shape and algorithm, the behaviours by family, the managers by manager, the GPE objects by object family, and `tools/`'s check scripts into a folder of their own.
   - Split the biggest files by responsibility, along the original's seams in the engine and gamecode.
   - Commits that move code contain no edits, so `git log --follow` keeps the history.
3. **Readability, by hand,** one module per agent, in parallel worktrees:
   - blank lines between a function's steps;
   - braces on nested conditions, and long conditions broken up;
   - names or comments for magic numbers and runs of unnamed arguments, where the original's meaning is known;
   - the address comments and the original's order of operations stay as they are.

   A function that mirrors one of the original's stays one function, so the mirror still lines up with the exe or DLL. Our own code (`host/`, the tools) can be split freely.

## 4. Checks

- **Every step must come out identical,** so the full regression suite is right here: renders and texts, run once per step at `-j 2`, not once per commit. Any difference means a tooling or hand-edit mistake, never something to re-baseline.
- **The build stays as warning-free as it is now.**
- **The docs cite file paths everywhere** (engine.md's layout tables, the specs' "Code:" lines). After the moves, a script lists every cited path that no longer exists, and the docs are fixed in the same commits.
