# Cleanup: an uplift for the code and the docs

**The detailed audit and the plan to carry this out are in [cleanup-plan.md](cleanup-plan.md) (2026-11-14): where the two differ (the order of work, naming, tooling), the plan wins.** [README.md](README.md) has this folder's rules. The idea is the user's (2026-10-17). After the milestone, one pass leaves the code and the docs usable by anyone with some experience in this kind of work, AI or not. It changes how the code is laid out and reads, never what it does: parity with retail stays exactly as it is.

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

### The target

- **A class with more than two files gets a folder named after it.** File names keep their class prefix, the way `playable_actor/` does, so a file's name is unique in the whole tree.
- **The player folder, for example:**

  ```
  player/
    human_puppet_fps/      human_puppet_fps.h/.cpp, _arms, _crouch, _footsteps, _generic_actions, _lower_body, _recoil
    human_puppet_third/    (as now)
    playable_actor/        (as now)
    player_controller/     player_controller.h/.cpp, _weapon
    player_manager/        PlayerManager.h/.cpp, _cinematic, _keys, _minimap, _pad, _touch,
                           and zd_Player's methods: player_cameras, player_drc_level, player_items_seen
    pad_rumble.h/.cpp
  ```

- **The weapons folder:** `weapon_entity/` (the base and its subclasses: hand-to-hand, disposable, trap, with their parts), `weapon_puppet/`, and `perks/` (`weapon_perk_for_upgrade`, `weapon_handling_upgrade`), with `attack_type`, `weapon_stats` and `weapon_hits` beside them.
- **Crowded folders split by the game's own families** ([../conventions.md](../conventions.md) 1): the collision folder by shape and algorithm, the behaviours by family, the managers by manager.
- **Catch-all files split by responsibility.**
  - `rabbids/tools.cpp` becomes one tools file per system, next to that system.
  - `Viewer.cpp` and `PlayerTool.cpp` split into their command line, fixtures, scripted input, capture and inspection.
  - **The test fixtures leave the game:** the hooks inside the game and engine move behind one test-support interface on the host side, so the game's code reads as the game.

## 2. The code

### The target: code that speaks for itself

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

### Status (2026-11-30)

The first docs pass is done before the `pc-base` freeze, with the numbers in [docs-cleanup.md](docs-cleanup.md): an index of every doc ([../README.md](../README.md)), the audit, the stale status lines and the closed rows fixed with their evidence, the six start-here docs checked against the tree, and the one doc over 1,500 lines split ([cleanup-plan.md](cleanup-plan.md): its wave status moved to four files under `cleanup-plan/`). What the target below asks for beyond that (`player.md` and `engine.md` as folders, `deviations.md` and `known-bugs.md` split by system, specs without their work logs, an overview at the top of every doc) is not done and stays after the milestone: no doc is over 1,500 lines any more, and each of those moves risks the numbering and the links the code's comments cite.

### The target

- **Big docs are split by topic into a folder with an index page.** The game flow already works this way: `gameplay/flow.md` plus `gameplay/flow/`.
  - For example, `player.md` becomes `player/` (the camera, movement, the first-person puppet, the third person, the controller and the manager).
  - `engine.md` splits into building and running, the layout, the tools, and the debug variables.
- **`deviations.md` and `known-bugs.md` are split by system,** with their numbers kept, so every existing `T27` or `#103` reference still resolves.
- **Specs say what is, not how we got there.** Test runs, commit hashes and status notes leave the specs; anything still useful moves to one verification log.
- **Every doc opens with a short plain overview** of what the system does, before its addresses and details.
- **Preserve useful evidence.** Keep contracts, source addresses and unresolved checks; remove obsolete work logs and duplicate inventories. Check links and cited code paths after moves.

## 4. The order

The mechanical steps go first, because moves made after hand edits would conflict with them.

1. **Formatting, mechanical.**
   - Add a `.clang-format`. Choose its style once, close to the code's current look: 4-space indents and about 120 columns.
   - Run it over everything, one commit per top-level folder, with nothing else in those commits.
   - List those commits in `.git-blame-ignore-revs`.
   - Nothing else may be in flight during this step.
2. **The hierarchy, moves only** (section 1). Commits that move code contain no edits, so `git log --follow` keeps the history. The docs' cited paths are fixed in the same commits.
3. **Structure** (section 2): helpers, the managers' access, the fixtures, stand-ins, dead code. One kind of change per commit.
4. **Readability by hand** (section 2): spacing, names, comments, one module per agent in parallel worktrees.
5. **The docs** (section 3). They can run alongside 3 and 4, since they touch different files.

## 5. Checks

- **Every code step must come out identical,** so the full regression suite is right here: renders and texts, run once per step at `-j 2`, not once per commit. Any difference means a mistake, never something to re-baseline.
- **The build stays as warning-free as it is now.**
- **A link checker** covers the docs' links and cited code paths after every move.
- **Review each split.** Confirm the new files follow the original systems and improve navigation without changing function boundaries or behaviour.
