# Waves 0 to 3: the tooling, the moves, the symbol renames, the folders and the diagnostics layer

Part of the facelift's wave status: the plan is [../cleanup-plan.md](../cleanup-plan.md) (sections 0 to 11), the other waves are listed in its section 12. This file holds Waves 0, 1, 1b, 2a to 2d and 3 (2026-11-14 to 2026-11-16), as it stood when each wave was merged.

### Wave 0 (2026-11-14): done

The tooling ([facelift-tools.md](../facelift-tools.md)) and the rabbids/music/ dry run; merged.

### Wave 1 (2026-11-14): the mechanical top-level moves: done, merged-ready (full regress result below)

Four commits on the branch, one top-level folder each (the hashes are in `.git-blame-ignore-revs`). Nothing was renamed but folders and files: no namespace, symbol, CMake target, `ZD_*` variable or regress case changed.

| commit | move | files | `#include` lines rewritten | build |
|---|---|---|---|---|
| 1 | the `core` folder becomes `engine/src/gear` | 16 | 596 in 549 files (the `core` include prefix becomes `gear`) | 1,112 steps |
| 2 | the engine's `<system>/<module>` folders become `engine/src/lyn/<module>` (the 11 system folders vanish) | 909 in 40 module folders | 0 (module-relative includes keep their text) | 574 steps |
| 3 | the `anim` and `edge` modules merge into `engine/src/lyn/edgeanim` | 10 | 30 in 23 files | 61 steps |
| 4 | the gamecode's `rabbids` folder becomes engine/src/rabbids, its `reflx` reader becomes `engine/src/rabbids/reflx` | 827 | 135 in 135 files (`"reflx/reflection.h"` becomes `"rabbids/reflx/reflection.h"`) | 728 steps |

In all, `git diff -M --stat` against the wave's start: 1,752 renames (a file moved twice counts once) and 141 modified files, 3,323 insertions and 3,309 deletions: the lines are includes, CMake paths, doc paths and the hand edits listed below. Beyond the sources, the moves rewrote the CMake source lists (about 1,900 path edits), `tools/regress.sh`, `tools/abi_table.py` (the generated ai_function_table.h include), the comments of `tools/zombi/light.py` and `rendersettings.py`, `tools/check_crt_rand.py`, 3 data tables under `docs/sound_audit/`, about 1,000 path mentions in 60 docs and 9 source comments.

#### What I decided (the plan left it open)

1. **Per-module and per-file move rows, never a folder row for `core`, `engine`, `anim`, `edge` or a system.** `tools/cleanup_move.py` spells a moved folder also relative to every include root, which for a folder named `core`, `engine` or `anim` is the bare word: a folder row for `core` found 7,268 mentions (every `core::Vec3`) and would have rewritten them. Commit 1 used 16 file rows, commit 3 10 file rows, commit 2 40 module-folder rows through a wrapper that drops the root-relative spellings of a moved module; the wrapper is not committed (it was a 60-line script around the tool).
2. **lyn/ is flat by module in one commit** (core, engine/flatten, edgeanim, rabbids: four commits, as the plan's "4 or 5"). The flatten did not go system by system: the middle state (`lyn/<system>/<module>`) has no value and every commit costs a rebuild.
3. **`anim` and `edge` merged into `edgeanim` in wave 1** (the plan's 5.2 lists it among the folder moves; JD4 has `edgeanim*` files; no file name clashes; the namespaces `anim::` and `edge::` stay).
4. **The gamecode's reflx include alias is gone.** The gamecode's reflection reader becomes rabbids/reflx/ (N10), and the gamecode now includes abi/, gear/ and `rabbids/` only (`"rabbids/reflx/reflection.h"`). That also ends the double meaning of "reflx/..." (the engine's `lyn/reflx` module against the gamecode's reader). `tools/regress.sh`'s boundary regex is `(abi|gear|rabbids)`, and `ZD_GAMECODE_INCLUDE` links only those three folders. The three include roots on the old gamecode folder (`zd_play`, `zd_dump`, `ZOMBI`) are removed (`src` serves them).
5. **Kept for later waves:** the namespace `core::` (its folder is gear/ now; wave 2 decides the namespace with the rest of the names), the CMake targets (`zd_core`, `zd_engine`, `zd_reflx`: build target names keep `zd_` until the separate step of D1), the shader folder `engine/shaders/zd/` (wave 2), rabbids/tools.cpp and abi/tools.h (wave 3), file names inside the moved folders (snake_case: wave 2 and 4).
6. **The old system grouping lives in `docs/engine.md` (Layout)**, as the plan said it would until `docs/architecture.md` (wave 7); `tools/cleanup_measure.py` keeps its area names (engine: physics, ...) through a table, so wave-to-wave numbers compare.
7. **Tools changed as a side effect of the moves** (committed with them): `tools/cleanup_fingerprint.py snapshot --like BEFORE.json --map MAP` (see below), the default include roots of `cleanup_move.py` and `check_doc_paths.py`, the area names of `cleanup_measure.py` and `cleanup_hunt.py`, `tools/test_cleanup_tools.py` (the fake repository uses the new layout), and a real find: `tools/check_player_ui.py`'s `dps` census read the old gamecode folder (its count in the `player_ui_census` baseline would have changed silently) and now reads engine/src/rabbids.

#### A finding about the fingerprint tool

A function that several objects define (a template instantiation, an inline function) takes the structural hash of the first definition seen, and the objects are processed in sorted key order, which contains the source path. Moving files re-sorted the objects, a different instantiation came first, and 22 objects `DIFFERED` falsely (only weak `std::` templates, `core::nanTraceCheck`, `wor::World`'s copy constructor and their callers). `snapshot --like BEFORE.json --map MAP` processes the objects in the order of an earlier snapshot, through the move map; with it the same build is `IDENTICAL`. A future wave that moves files must snapshot with `--like`. A better fix (an order-independent choice, such as the smallest hash) would invalidate the wave-0 baseline format, so it was not done.

#### The final tree (`engine/src`, 3 levels)

```
engine/src/
  abi/                   25 files   the AI function table and the interfaces (header-only; ai_function_table.h is generated)
  gear/                  16 files   LyN's base library: types, math, log, random, fatal, debug switches, ...
  lyn/                              ZOMBI.exe's LyN: one flat folder per LyN module (40)
    act/ ai/ ani/ big/ bink/ boot_environment/ cam/ cob/ crt/ dyn/ edgeanim/ eve/ fire/ io/ k3d/ lyn/ mot/ motion/ mth/
    nav/ navigation/ net/ obj/ physics/ pilot/ rdp/ reflx/ res/ savegame/ scr/ skl/ snd/ str/ tbl/ time/ txt/ vfx/ wor/ zde/
      k3d/     gpu_sprite/ material_anim/ occluder/ visual/ + 36 files    mot/  collision/ joints/ shapes/ solver/ + files
      snd/     slib/ snf/ snk/ + files      fire/  as/ display_list/ swf/ + files      eve/  tracks/ + files   act/  tree/ + files
  rabbids/                          the gamecode (the DLL's namespace), 22 files at its root, 23 folders
    behaviours/ bunny/ camera/ dialog/ drc/ entity/ flow/ gpe/ hud/ inventory/ managers/ missions/ music/ player/
    projectiles/ puppet/ reflx/ save/ scripts/ sondra/ sound/ vfx/ weapons/
  host                              platform, Metal, the app, our tools (unchanged)
    app/ debugfeatures/ overlay/ platform/ render/ tools/
```

#### The 10 files to spot-check (this wave's list from 8.2)

1. `engine/src/lyn/k3d/` (a listing: the flat module folder) and `engine/src/lyn/edgeanim/` (the merged one, 10 files).
2. `engine/src/rabbids/player/` (a listing: the gamecode keeps its folders; only its address changed).
3. `engine/CMakeLists.txt`, the first 60 lines (`zd_core` on `src/gear`, the gamecode include root with three links) and lines 500 to 515 (`src` and `src/lyn` as the engine's roots).
4. `tools/regress.sh`, lines 50 to 65 (the boundary check; it fails when a planted `#include "k3d/x.h"` sits in `src/rabbids`: tried).
5. `docs/engine.md`, the Layout section (the new tree and the old system grouping).
6. `engine/src/gear/types.h` and the first lines of `engine/src/abi/ai_function_table.h` (`#include "gear/math.h"`; the file is generated: `tools/abi_table.py` was changed, not the header).
7. `engine/src/rabbids/player/playable_actor/playable_actor.h` (includes: gear/, `rabbids/reflx/reflection.h`; a hub file whose include lines changed).
8. `engine/src/rabbids/save/` listing and one of its files (135 `reflx` include lines in the whole gamecode changed; the save records use it most).
9. `engine/src/host/app/main.cpp` (untouched in content: host/ does not move; its includes gear/..., `rabbids/...` and `lyn` modules still read the same, which is the point).
10. `docs/conventions.md` section 1 (Folders) and one moved doc's links, for example `docs/formats/physics.md` (its `src/lyn/mot/...` paths).

#### Gates, per commit

| gate | commit 1 (gear) | commit 2 (lyn) | commit 3 (edgeanim) | commit 4 (rabbids) |
|---|---|---|---|---|
| full build, new warnings | none | none | none | none (one existing warning prints a new path) |
| object-code fingerprint against the pre-wave snapshot (1,092 objects, 29,123 functions) | IDENTICAL | IDENTICAL (with `--like`) | IDENTICAL | IDENTICAL |
| comment preservation (`--docs`) | nothing lost | nothing lost | nothing lost | nothing lost |
| doc paths (119 accepted misses) | 0 new | 0 new (14 fixed) | 0 new | 0 new (11 fixed) |
| include boundary | ok | ok | ok | ok (a planted violation fails) |
| regress subset | 5 text cases identical | 12 text and 3 render cases identical | 6 text and 1 render case identical | 13 text and 3 render cases identical |

#### Full regress at the end of the wave

`ZD_BIN=engine/build ZD_SAVE_DIR=<scratch> ZD_CONFIG_DIR=<scratch> tools/regress.sh -j 2` against `out/regress/base` (never `--update`), on the branch's last code commit: 901 cases (texts and renders), 891 identical, 10 reported as differing. The 10 are the cases whose baseline already holds a Python traceback (an assertion in the check script fails in the baseline too: `circus_campaign`, `corpse_attachments`, `crossbow_head_attachment`, `data_census`, `grab_counter`, `nav_moving_lift`, `player_idle_variation`, `player_shove_turn`, `ragdoll_slots`, `zombie_outfit_materials`); their only difference is the checkout path printed in the traceback's file lines (`.../zdecomp/tools/...` against `.../worktrees/<agent>/tools/...`), and after replacing that path the outputs are identical, line for line, to the baseline. They are an open item of their own (a failing check recorded as a baseline), not a wave 1 effect. `tools/cleanup_output_contract.py check --logs out/regress/new --against out/regress/base`: 304 regexes matched the baseline logs and all 304 still match (0 drifted); static 0 new. The regress case names (901) and the `ZD_*` names in `engine/src` (187) are unchanged.

### Wave 1b (2026-11-14): formatting and paragraphing: done, merged-ready (full regress result below)

The user's complaint after wave 1: the code is crammed, with barely any new lines. Wave 1b is mechanical and changes no behaviour: `clang-format` with a committed `.clang-format` (part A) and a script that inserts blank lines by seven safe rules (part B, `tools/cleanup_paragraph.py`). The branch holds the tools commit, the generator marker, pass 0, part A and the six paragraphing commits, then this status and the blame-ignore list; the eight commits that change sources are in `.git-blame-ignore-revs`.

| commit | what | lines in `engine/src` | blank share | runs of 40+ non-blank lines |
|---|---|---|---|---|
| (wave 1's tip) | | 267,707 | 8.3% | 1,095 |
| tools, then `abi_table.py` | `tools/cleanup_density.py`, `tools/cleanup_paragraph.py` with its tests; the generator writes `// clang-format off` into ai_function_table.h | | | |
| pass 0 `trailing` | 162 trailing comments that would push a line past 120 columns move to the line above | 267,872 | 8.3% | 1,097 |
| part A | `.clang-format`, `tools/format.sh`, the whole tree formatted (789 files, 11,453 lines removed, 17,984 added) | 274,403 | 8.1% | 1,158 |
| 1 `comment` | blank line before a comment block that follows a finished statement (8,184) | 282,587 | 10.8% | 701 |
| 2 `decls` | between a run of 3+ local declarations and the first statement after it (2,246) | 284,833 | 11.5% | 500 |
| 3 `after-block` | after the `}` of an if/for/while/switch/try/lambda block (7,372) | 292,205 | 13.7% | 155 |
| 4 `before-jump` | before a `return`/`break`/`continue`/`throw` that ends a block of 4+ lines (1,512) | 293,717 | 14.2% | 132 |
| 5 `members` | after a function's or class's closing brace, and before access sections (731) | 294,448 | 14.4% | 122 |
| 6 `split` | runs of more than 25 lines in a function body cut at the statement boundary nearest the middle (290) | 294,738 | 14.5% | 81 |

#### Density, before and after (`tools/cleanup_density.py`, same definitions on both trees)

| area | lines | blank | runs of 40+ | lines with 2+ statements | lines over 120 |
|---|---|---|---|---|---|
| abi | 3,430 to 3,747 | 6.5% to 14.1% | 15 to 3 | 1 to 0 | 210 to 207 (the generated table) |
| gear | 909 to 1,008 | 15.4% to 17.7% | 1 to 0 | 5 to 1 | 18 to 1 |
| lyn | 103,453 to 112,914 | 9.9% to 15.6% | 376 to 15 | 503 to 101 | 534 to 89 |
| rabbids | 121,310 to 133,625 | 8.1% to 14.3% | 490 to 42 | 489 to 109 | 551 to 17 |
| host | 38,605 to 43,444 | 4.9% to 12.0% | 213 to 21 | 166 to 60 | 1,161 to 149 |
| total | 267,707 to 294,738 (+10.1%) | 8.3% to 14.5% | 1,095 to 81 | 1,164 to 271 | 2,474 to 463 |

(The wave's brief quoted 9.0% blank, 1,060 runs and 1,515 two-statement lines from an earlier script; the numbers here come from the committed script, which counts a `;` outside parentheses, so a `for (;;)` header does not count and a `{ return x; }` lambda body counts as the declaration's second statement. The lines that still hold two statements are those one-line function and lambda bodies. One-line `if (x) return;` forms are not counted there: there are 10,005 of them, kept on purpose, see the decisions.) What the 81 remaining long runs are: else-if chains (the command-line dispatch of the tool mains), switch bodies, tables, include lists, class member lists and the generated table.

#### What I decided (the brief left it open)

1. **The style is the one the code had.** The candidates were measured on a sixth of the tree (322 files) by lines changed: clang-format's LLVM defaults with 4 spaces changed 12.9% of the lines; indented case labels, two spaces before trailing comments and template heads on their own line 7.4%; leaving trailing-comment alignment as written 4.3%; the other knobs moved that by under 10%. The whole-tree format changed 4.3% of the lines. The numbers per candidate are in the part A commit message.
2. **Case labels are split (`AllowShortCaseLabelsOnASingleLine: false`).** This is the one place the config is not the smallest diff: it costs about 1,200 more changed lines, and it is what takes the lines holding two or more statements from 1,164 to 271 (`case K: x = 1; break;` is most of them). The price is that a lookup `switch` of one-line cases (`case 4: return 0x68;`) doubles its length, like `Inventory::ammunitionTypeOf`. To undo it: set the option to `true` in `.clang-format`, run `tools/format.sh --all`; the multi-statement count goes back to about 900.
3. **`if (x) return;` stays on one line** (`AllowShortIfStatementsOnASingleLine: WithoutElse`, loops too). The other setting would add about 10,000 lines (3.7%) and split every guard clause in two; it is a decision for the user.
4. **Comments are never touched by clang-format** (`ReflowComments: Never`, trailing alignment left as written), **string literals are never split, includes are never sorted.** About 380 lines have a trailing comment that alone pushes them past 120 columns (about 200 of them in the generated table); clang-format would have wrapped the code around the comment (`bool x =` / `false;  // ...`), so the `trailing` pass moves the comment to the line above first (162 lines; not table rows, macro lines, lines in the middle of an expression, or a comment that goes on over the next line).
5. **The shaders are not formatted.** clang-format does not know Metal (12% churn in a trial, `[[attributes]]` at risk); `engine/shaders` stays as it is.
6. **The generated header carries `// clang-format off`, written by `tools/abi_table.py`** (the generator is its formatter); the regenerated header differs from the committed one by those three lines only.
7. **Tables with a trailing comma are exploded one entry a line** (`kKeyNames`, the navigation table, `kLanguages`): that is clang-format's rule for a braced list that ends in a comma; they got longer, not harder to read. A table whose layout carries meaning can be fenced with `// clang-format off`/`on` (docs/conventions.md section 7); none was found that needs it.
8. **`before-jump` includes `break`** (166 of its 1,512 blank lines; `return` is 1,321, `continue` 24, `throw` 1), as the brief said. A first run of the rule counted the lines of a multi-line `if (...)` condition as part of the block and put a blank line between the two statements of a short block (15 places; one showed in the sample of 30, caught by eye); the rule now counts inside the block only and has a test, and the commits were redone from that rule on.
9. **Line citations moved with the lines.** The docs, the comments and the tools cite file.cpp:123 about 1,200 times (the open traces, `marker-sweep.md`, the sound-audit tables). `tools/cleanup_line_refs.py` maps them through the diff of each commit: 61, 514, 759, 411, 562, 445, 184 and 146 citations rewritten per commit (in 10 to 16 files); 36 are left alone because the bare name exists in more than one folder (an old `modifier` source); none points past a file's end. It must run once per commit, before committing (afterwards the docs hold the new numbers).
10. **A tool learned the moved comments.** `tools/cleanup_symbol_census.py` read a member's reflected `// +0x.. m_Name` comment on the member's own line only; 11 of the moved comments are those, so it reads the line above too when that comment carries a `+0x` offset.
11. **`tools/regress.sh` now runs `tools/format.sh --check`** on the files changed since HEAD (skipping with a note when clang-format is not installed), after the include-boundary check.

#### The 10 files to spot-check

1. `.clang-format` and `tools/format.sh` (the style and how to run it); `docs/conventions.md` section 7.
2. `engine/src/lyn/mot/solver/Islands.cpp` lines 73 to 130: the paragraphing at its most typical (declarations, blocks, a return).
3. `engine/src/rabbids/player/playable_actor/PlayableActor.cpp` lines 1 to 120: a long constructor, cut by the passes.
4. `engine/src/lyn/fire/as/builtins/math.cpp` lines 20 to 80 and `engine/src/rabbids/inventory/inventory.cpp` lines 15 to 60: the case-label decision (2) at its most visible.
5. `engine/src/rabbids/player/PlayerManagerInput.cpp` lines 15 to 60 and `engine/src/rabbids/flow/main_menu/main_menu_options.cpp` lines 35 to 80: tables written one entry a line (7).
6. `engine/src/host/render/metal/lights.mm` lines 15 to 60: Objective-C++ after clang-format (wrapped calls, a nested conditional).
7. `engine/src/host/tools/player.cpp` lines 285 to 340: the options struct whose long trailing comments moved up a line (4).
8. `engine/src/rabbids/weapons/weapon_entity.h` (a class header): comment blocks as paragraphs, access sections.
9. `engine/src/abi/ai_function_table.h` lines 1 to 12: the clang-format off marker, the only change.
10. `tools/cleanup_paragraph.py` (the rules in its header, then `rule_before_jump`) and the `Paragraph` test class in `tools/test_cleanup_tools.py`.

#### Gates, per commit

| gate | pass 0 | part A | 1 | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|---|---|---|
| full build, new warnings | none | none | none | none | none | none | none | none |
| object-code fingerprint against the pre-wave snapshot (1,092 objects, 29,123 functions) | IDENTICAL | IDENTICAL | IDENTICAL | IDENTICAL | IDENTICAL | IDENTICAL | IDENTICAL | IDENTICAL |
| comment preservation (`--docs`) | nothing lost | nothing lost | nothing lost | nothing lost | nothing lost | nothing lost | nothing lost | nothing lost |
| doc paths (119 accepted misses) | 0 new | 0 new | 0 new | 0 new | 0 new | 0 new | 0 new | 0 new |
| `tools/format.sh --check --all` (1,935 files) | no config yet | clean | clean | clean | clean | clean | clean | clean |
| include boundary | ok | ok | ok | ok | ok | ok | ok | ok |
| regress subset (12 text cases, 3 render cases) | identical | identical | identical | identical | identical | identical | identical | identical |

The fingerprint is the strong gate here: a formatting or blank-line change compiles to the same instructions, and the tool said so for all 1,092 objects after every commit (the two objects that hold the build stamp, `build_info.cpp` and `status_overlay.cpp`, are ignored by the tool as before). The comment-preservation markers rose by 2, from the new doc text. A pass also checks itself before it writes a file: the sorted stripped lines of the file are equal before and after (for `trailing`: code and comment parts apart) and the braces still balance.

#### Full regress at the end of the wave

`ZD_BIN=engine/build ZD_SAVE_DIR=<scratch> ZD_CONFIG_DIR=<scratch> tools/regress.sh -j 2` against `out/regress/base` (never `--update`), on the last code commit (the sixth paragraphing pass; the two commits after it change docs and `.git-blame-ignore-revs` only): 902 cases (texts and renders), 892 identical, 10 reported as differing. The 10 are the ones whose baseline already holds a Python traceback (`circus_campaign`, `corpse_attachments`, `crossbow_head_attachment`, `data_census`, `grab_counter`, `nav_moving_lift`, `player_idle_variation`, `player_shove_turn`, `ragdoll_slots`, `zombie_outfit_materials`); with the checkout path in the traceback normalised, all 10 are identical to their baselines (0 differing lines each).


### Wave 2a and 2b (2026-11-15): the symbol renames: done, merged-ready (full regress result below)

The brief: the ABI slots in one commit on both sides (2a), then every other `zd_` symbol and the style renames of the approved rows (2b); folders, files and namespaces (2c, 2d) are the next agent's. Twelve commits on the branch, from `cf7df63f` (the hashes are in `.git-blame-ignore-revs`). No behaviour, CMake target, `ZD_*` variable, regress case name, printed line or AI-table name changed.

| commit | scope | rows applied | edits |
|---|---|---|---|
| 2a | the ABI slots (the virtual functions the engine and the gamecode share), the handle types of the AI table, `tools/abi_table.py` and the generated header | 833 (371 spellings of slots, 10 types, 22 collision renames, the padding fields) | about 9,000 token edits in 700 files (the engine and the gamecode in one commit) |
| 2b batch 1 | the abi's own types and aliases | 85 | about 3,000 |
| 2b batch 2 | the engine (`lyn`) | 100 | 588 |
| 2b batch 3 | gamecode: behaviours, bunny, entity, puppet, camera, weapons, projectiles, vfx | 165 | 1,784 |
| 2b batch 4 | gamecode: player, gpe, hud, inventory, save, reflx, sound, music, dialog, scripts | 89 | 1,517 |
| 2b batch 5 | gamecode: managers, drc, flow, missions, rest; the tools export `rabbidsToolsGet` | 126 | 1,523 |
| prose | the comments and docs that explained the prefix | 0 | 47 lines in 43 files |
| style A | D5: the enumerators of 25 unscoped enums; `AnimationTrackList`, `SaveImplementation` | 180 | clangd, per symbol |
| style B1 to B4 | D2: members that mirror a reflected field take its exact spelling (`m_Name`) | 167, 180, 298, 188 | clangd, per symbol |

After batch 5 a whole-tree scan finds no `zd_` code token except the build targets and tool names (`zd_dump`, `zd_core`...) and the shader entry points (the shader wave). The names of the exe's and DLL's functions in the docs' address tables (`zd_WOR_Load`...) are the Ghidra database's and keep the prefix.

#### What I decided (the brief left it open)

1. **A new mode, `cleanup_rename.py --token-only`, for the prefix removal** ([facelift-tools.md](../facelift-tools.md), Wave 2 notes). A `zd_` spelling means one thing everywhere, so the clangd per-symbol pass (about 4 minutes per batch) was not needed; clangd was used for every rename that depends on scope (the collision renames, the enumerators, the members).
2. **The slots: `zd_Update` becomes `update`, `zd_Init` `init`, `zd_Reset` `reset`, `zd_Start` `start`; the accessors that mirror the AI table's natives keep their Noun-Verb shape** (`posGet`, `seti`, `matrixGetM44`), which is how the original's own names read and how a reader finds `OBJ_PosGet`. A slot whose meaning is not recovered is named by its place: `update1`, `update2`, `update3` (vt+0x48, +0x4C, +0x50, the three updates the object update calls), `vt6C`, `vt84`, `vtA4`. `zd_Delete` is `deleteFiles` (`delete` is a keyword). The 150 padding fields of the generated table are `unused<from>To<to>`.
3. **Handle types**: `OBJ`, `MDF`, `OBJRef`, `MAT` (the JD4 ELF's spellings), `MathCurve` (JD4's `MTH_tt_Curve`), `SnkBank`, `SLibSound`; register `source` `lyn-jd4`. `zd_Paf` and `zd_PafBodyPart` are `DamageInfo` and `DamageInfoBodyPart` (the design's names); the functions that mention paf (`pafMessageSend`, `pafListenerAdd`) keep the word, as the registered `Callback_Paf` and `AI_Paffable` do.
4. **Collisions** (every one is a row in `docs/names.csv` with its reason). Renamed first, by clangd: 17 existing methods that the slot names would have captured or hidden (`CAM_BaseCamera::update` is `cameraUpdate`, the managers' own `update`/`reset` are `managerUpdate`/`managerReset`, `Effect_Base::start` is `effectStart`, `HumanPuppet::effectsReset` is `humanEffectsReset`, `Projectile_Base::start()` is `startPoint`, `Path::pointGet` is `pointRead`, `AimingHelpManager::update(...)` is `aimingUpdate`...). The engine's implementations of interfaces whose abi name became the plain word get `...Implementation`: `navigation::PathImplementation`, `physics::Queries::{Ray,Sphere,Box,Body,Entity,Result}Implementation`, `ai::InterfaceRegistryImplementation`. Descriptive names for the rest: `zd_All` is `allInstances`, `zd_CinePlayer` is `cinePlayerObject`, `zd_KeySlotJustPressed` is `slotKeyJustPressed`, `zd_PafSend` is `pafMessageSend`, `zd_CarouselIndex` is `selectedCarouselIndex`, `zd_PitchDraw` is `resourcePitchDraw`, `zd_DebugTextLine` is `DebugTextLineReport`, `zd_Application` (a nested struct of `DRCManager`) is `AvailableApplication`, the horde's tools flags are `startedLogged` and `finishedLogged`, `Door::zd_unstick` is `unstickReport`. Overload merges accepted (`overload-ok`): `MissionManager::reset(i32)` beside the slot, `SlibAi::stop(i32)`, `GameObject::duplicate(const Mat4*)`, two file-local helpers.
5. **Docs**: every doc says the current name; the plan documents under `docs/after-finishing/` and the register keep the old names (rule in conventions.md section 4). The names of the exe's functions in the docs (`zd_WOR_Load`, `zd_DYN_Apply`: about 700 mentions) are the Ghidra database's and stay with their prefix until the user renames them there.
6. **Not done, on purpose**: the namespace, folder and file rows (2c, 2d: 33 + 30 + 16 rows stay `proposed`); locals and parameters (wave 4); the design's note that `savegame::Files` gets the methods `save`, `load`, `enumerate`, `remove`, `commit` (its slots there are `write`, `read`, `erase`, `beginWork`, `commitWork`, `deleteFiles`...: renaming them is a judgement for the wave that merges the save module); header-comment "Original:" lines (the register is the primary provenance, and the class headers already cite the DLL's name and addresses); `Bink*`, `libm_*`, `push_back`, `View3Dto2DRect` (the binkw32 API's, the CRT's and the STL's own names: kept). The three "kept" rows (`DRCApplication`, `DRCManager`, `SoftCol`) are marked applied.

#### What the tools could not see

1. **A rename can capture an unrelated method.** The first 2a attempt was clean in the build and wrong: 17 classes that had their own non-virtual `update`, `start` or `reset` silently became overrides of the renamed slot (so the engine would have called them twice). The object fingerprint reported 50 objects; the tree was reset and the 17 were renamed first. `tools/cleanup_collisions.py` (new) finds this kind with `-Wsuggest-override` and friends before a build; it found nothing in any later batch. The syntax-only pass also finds every "base class has incomplete type" (the implementations above) in one pass instead of one per build.
2. **The fingerprint reports 5 objects as `DIFFERS`** after the renames (`APP_CCTV`, `BehaviourLadderGrab`, `Hud`, `HudDrc`, `GPE_Destructible_Gen`): the object code is the same. `tools/cleanup_asm_compare.py` compiles each translation unit from the original tree and from here and compares the assembly with the names masked: identical except RTTI name strings and the names of local constants (the tool's structural hash of a callee chain depends on the order the renamed names are visited in).
3. **`census-check` limits**: the census keys a row by its scope's name, so a member or enumerator of a class that an earlier batch renamed is off by one (`BehaviourLadderGrab` and 8 members: 16 names), a `zd_` data member is invisible to it before the rename (`effectHooks_`, `notes_`, `ragdollCommands_`, `unstickReport_`, `life_`, `currentTemplateLife_`), and a declaration the formatter rewrapped counts once less (`ladderCurves_`, `methods_`). All are listed; nothing else is unexpected.
4. **The census calls nine nested types methods** (`ChunkCache::Workers`, `Stream::Impl`, `FrameBuffers::Frame`...): proposing camelCase for them broke the build in two places and was dropped.
5. **Docs rewrite and PascalCase words**: a pass that rewrote docs and comments for the enumerators changed the word `Shadows` (a shader header's name) into `kShadows` inside a path in a doc; the tree was reset and redone without the rewrite (it stays for `zd_` spellings and reflected members).
6. **The deps log**: two `ninja` runs at once in one build directory truncated `.ninja_deps`, and every later run rebuilt everything until one clean run rewrote it (it cost the first hour).

#### The register after the wave (`tools/cleanup_names.py stats`)

2,513 rows: namespace 33, type 269, function 103, method 1,009, member 871, enumerator 178, folder 30, file 20. Sources: invented 1,655, reflx-field 847 (14 of the dry run), lyn-jd4 7, dll-string 3, exe-string 1. Status: applied 2,434, proposed 79 (the 2c and 2d rows). `validate`: 0 errors, 10 warnings (names of 1 to 3 characters that the accessors keep, and the overload merges). 2,414 rows applied in the wave (20 before it); 1,217 files changed from `cf7df63f`.

#### The 10 files to spot-check (this wave's list from target-structure.md 12)

1. `engine/src/abi/ai_model.h` (the slot names: `reset`, `init`, `start`, `update`, `fireLocalizerGet`).
2. `engine/src/rabbids/player/playable_actor/playable_actor.h` (members: `m_Name` for the reflected ones, `name_` for the rest).
3. `engine/src/abi/handles.h` and the first lines of `engine/src/abi/ai_function_table.h` (`OBJ`, `MDF`, `MathCurve`, `unused0To37`; the header is generated by `tools/abi_table.py`).
4. `engine/src/lyn/obj/natives.cpp` (a natives file: the table's names are untouched, the engine's own accessors are renamed).
5. `docs/names.csv`: 20 rows by `source` (the `lyn-jd4` rows, the `dll-string` rows and a few collision rows; `reason` says why).
6. `engine/src/rabbids/managers/weather_manager.h` and `engine/src/rabbids/camera/BaseCameras.h` (the captured methods: `managerUpdate`, `cameraUpdate`).
7. `engine/src/lyn/physics/queries.h` (the `...Implementation` nested types beside the abi's `Ray`, `Sphere`, `Box`).
8. `CLAUDE.md` (the hard rule and the names rule) and `docs/conventions.md` section 4 (the conventions as normative text, the Ghidra-name rule, the doc rule).
9. `docs/after-finishing/facelift-tools.md`, "Wave 2 notes" (the capture finding and the tools).
10. `tools/cleanup_rename.py` (`--token-only`, `--keep`) and `tools/cleanup_collisions.py`.

#### Gates, per commit

Every commit: full build with 0 errors and 0 new warnings (the 26 unique warnings of the start and no other; the three Metal shader warnings appear only when the shaders recompile and are in the baseline of the first build); `tools/cleanup_fingerprint.py compare` against the pre-wave snapshot (1,092 objects, 29,123 functions): IDENTICAL except the objects named above, whose assembly is identical; `check_comment_preservation.py compare --docs`: nothing lost; `cleanup_names.py validate`: 0 errors, `census-check` as above; `check_doc_paths.py`: 0 new misses; `format.sh --check` clean; the include-boundary check ok; `cleanup_output_contract.py check`: static 0 new and dynamic 0 drifted on the logs of the cases run (the regexes that matched: 114, 39, 44, 99, 55, 7, 61, 71, 145, 107, 77: all still match); regress text cases identical (4 to 8 per commit, none updated). `python3 tools/test_cleanup_tools.py`: 36 tests pass.

#### Full regress at the end of the wave

`ZD_BIN=engine/build ZD_SAVE_DIR=<scratch> ZD_CONFIG_DIR=<scratch> tools/regress.sh -j 2` against `out/regress/base` (never `--update`), on the last code commit (style B4; the commits after it change docs and `.git-blame-ignore-revs` only): 902 cases, all identical (644 text cases line for line, 258 renders with 0 pixels differing by more than 2), 0 failures; the runner printed `PASS` (the 10 cases whose old baselines held a Python traceback pass now: the baseline in `out/regress/base` is the corrected one). `tools/cleanup_output_contract.py check --logs out/regress/new --against out/regress/base`: static 0 new; dynamic 307 regexes matched the baseline logs, all 307 still match (0 drifted). The `ZD_*` names in `engine/src` (187) and the regress case names (`tools/regress.sh` is untouched) are unchanged; `main` had not moved (`git merge main`: already up to date).


### Wave 2c and 2d (2026-11-16): folders, files and namespaces: done, merged-ready (full regress result below)

The brief: the target structure of [target-structure.md](../target-structure.md) as approved (D1 to D17): the five top folders, the 39 LyN module folders and the 18 gamecode families, the file names of every `move` row of [target-structure.csv](../target-structure.csv), the READMEs, and then the namespaces. No behaviour, CMake target, tool binary name, `ZD_*` variable, regress case name, printed line or AI-table name changed; no function was edited. 55 commits on the branch from `a565f4d2` (the hashes are in `.git-blame-ignore-revs`).

#### 2c: folders and files (each level its own commit, `git diff -M` is a list of renames)

| step | commit | what | files | `#include` lines rewritten | build steps |
|---|---|---|---|---|---|
| tools | `a565f4d2` | `cleanup_move.py --via-temp --moves-file --ledger`, `cleanup_target_map.py moves` and `verify`, a unit test | | | |
| 1 | `7b1f647a` | the five top folders, through a temporary name (`abi` to `Abi`, `gear` to `Gear`, `lyn` to `LyN`, `rabbids` to `Rabbids`, `host` to `Host`) | 1,944 | 5,175 in 1,292 files | 1,114 + 704 |
| 2 | `631ae22f` | LyN's 39 module folders and their sub-folders (`lyn/mot` to `LyN/MotionLibrary`, `snd/slib` to `Sound/SLib`...) | 909 | 2,801 in 839 files | 755 |
| 3 | `01cd0255` | the host's areas and one folder per tool executable | 167 | 155 | 314 |
| 4 | `283df38c` | the gamecode's 23 folders into the 18 families | 827 | 4,245 in 793 files | 712 |
| 5 | `f838b9d2` | the 1:1 file renames (the `move` rows: PascalCase, 122 of them case-only) | 769 | 5,457 in about 1,500 files | 1,151 |
| 6 | `4f1fd9b8` | the READMEs (5 top folders, 39 modules, 18 families, 6 host areas), 34 folder rows in the register | | | |

In all, `git diff -M --stat` from the wave's start: all 1,944 files of `engine/src` renamed (a file moved at several steps counts once) and the CMake lists (about 1,900 path edits), `tools/regress.sh`, `tools/abi_table.py`, the docs (about 3,000 path mentions in 70 docs) and 330 source comments changed with them.

##### What I decided (the brief left it open)

1. **The action vocabulary.** A `move` row takes its new path; a `merge-into` or `split` row goes into the folder of its new path and **keeps its file name** (the merge is wave 4 or 5). 1,156 merge-into rows and 8 split rows are in that state: they sit in their final folder with their snake_case name. Two files that would take one name in one folder (`obj/modifier.h` and `obj/group/modifier.h`, both going into `LyN/Objects`) keep the name of the one in the parent folder; the other is `Object.h` (rule in `cleanup_target_map.py moves`). `PlayableActor.h` and `PlayerManager.h` (two split rows each) take the first row's folder. Where a header and its source pair are one `move` and one `merge-into` (`track_list.cpp` is `AnimationTrackList.cpp`, `AnimationTrackList.h` waits for its merge; `files.h` is `SaveImplementation.h`, the old `files` source waits), the pair is split by name until the module's merge in wave 5; two rows of the register stay `proposed` for that reason.
2. **The case-only trap.** `cleanup_move.py --via-temp`: the folders first (found from the file moves: a folder whose path differs from its new path in case only), top-down, each `git mv x x.zdtmp; git mv x.zdtmp X`, then the files; without the option the refusal stays (unit test). Top folders, module and family folders, then file names, each its own commit, as the plan says. Tracked files and the disk were compared case-exactly after every step (`git ls-files` against `find`).
3. **Mentions the tool could not see**, fixed by hand or by a pass: CMake source lists written as `${CMAKE_SOURCE_DIR}/src/...` and `${ZD_OVERLAY_DIR}/name.mm` (the token starts after a `}/`), `foreach(dir abi gear rabbids)` and the gamecode include links, `tools/regress.sh`'s boundary regex, folder mentions in docs (`engine/src/lyn/snd`, `rabbids/gpe`, `flow/Cheats.cpp` relative to the gamecode root), bare file names in docs (`renderer.mm`; 64 rewritten when exactly one file has the name), `tools/ps4/ps4_names.py`'s module table. `cleanup_move.py` gained the folder-mention pass (`--folders`) and the removal of the emptied folders.
4. **READMEs**: written from the map, the module table of section 4, the AI table's prefixes (`data/abi_map.csv`) and the format docs that name the folder; nothing the evidence does not say. "Holds" is today's file list; the READMEs of the modules and families that merge say so.
5. **The register**: the 30 module-folder rows, 14 of 16 file rows (2 wait, above) and the 33 namespace rows are `applied`; 34 folder rows (top folders, families, host areas) and 21 namespace rows (the engine's halves of the shared namespaces, `anim`, the host's areas, the sub-namespaces) were added. 2,568 rows; `validate` 0 errors.

#### 2d: namespaces (one old namespace per commit, 36 module commits and the host's)

A token pass (`comments`, strings and character literals are blanked, so a log line, a registered class name or a `"FIRe::FIRe_Interface"` registry key never changes): `namespace X {` at brace depth 0, `X::` uses (also `::X::`, never `a::X::`), `using namespace X;` and the closing `// namespace X`, with the sub-namespaces named in the plan (`fire::as` to `LyN::FIRe::ActionScript`, `fire::tess` to `Tessellation`, `mth::wml`, `snd::bindgeo`, `mot::gjk`, `platform::sdl`, `app::bench`).

| group | namespaces | edits |
|---|---|---|
| base and gamecode | `core` to `Gear` (7,106 edits in 783 files), `rabbids` to `Rabbids` (1,783 in 820) | 8,889 |
| engine, 36 plain commits | `act ani big bink cam cob crt dyn edge anim eve fire k3d lyn mot motion mth nav net obj pilot res scr skl snd str tbl time_ txt vfx wor zde rdp` | about 8,800 |
| the engine's half of the shared namespaces (7 commits) | `ai physics navigation savegame bootEnvironment reflx io` | about 250 |
| host (6 commits) | `tools render platform app overlay debugfeatures` to `Host::<Area>` | 453 |

##### What I decided

1. **Shared namespaces move types, not names.** The Abi keeps `ai::`, `physics::`, `navigation::`, `savegame::`, `bootEnvironment::`, `reflx::`, `io::`, `slib::`, `snf::`, `snk::`, `snl::`, `loading::`, `TeXTs::`, `FIRe::`, `lynutils::`, `msvcr110::`. For each one the names that the engine's files declare in it and the Abi does not (`ai::Engine`, `physics::Queries`, `navigation::Implementation`...) move to `LyN::<Module>` with their uses, in the engine and in the host; the gamecode is never touched (it reaches only the Abi's half). A block of a LyN file that only re-declares Abi names (a forward declaration of `physics::World`) stays. Where engine code named an Abi type bare from inside the old namespace, the compiler found it and the type is now written `::ai::Model` (about 22 places for `ai`, 250 for `physics`, a few for the others).
2. **The `::FIRe::` trap** happened as predicted: `LyN::FIRe` hides the exe's `FIRe::FIRe_Interface` for all of LyN (8 uses in `Interface.h`, `Interface.cpp` and `Manager.cpp`, now `::FIRe::`). The fix is in the `fire` commit.
3. **Not renamed on purpose**: the nested helper namespaces of the gamecode (`rabbids::save_detail`, `loot_trace`, `macro_map`), which the code uses bare inside `Rabbids`; `dyn`'s `flag` and `contact` (nested in `dyn`, used bare); `ActionScript::x87` and `arith`; `Gear::perf`; the DLL's registered `sharedLib`, `sharedLib::exec` and `rabbids_save`; the two top-level helpers `ik_arm_detail` and `msvc_sort`; the gamecode's own `reflx::` reader namespace (`Rabbids/Reflection`, the exe's spelling). `slib`, `snf`, `snk` and `snl` have no engine half, so there is nothing to move.
4. **No docs were rewritten for namespaces.** The docs cite the exe's own names (`big::`, `mth::`, `snf::`, `navigation::Implementation`...) next to ours and the two cannot be told apart by a tool; `docs/engine.md` (Layout) has the old-to-new table.
5. **Registry strings and RTTI**: the fingerprint's sections are compared (the RTTI name strings of a polymorphic type contain its namespace, so `sections differ` is expected and listed); the only `typeid` in the code compares two dynamic types (`Triggers/TriggerExecObjects.cpp`), the only demangler prints the dev-only `ZD_BENCH` site names, whose text now carries the new namespaces (no check script matches it).

#### Gates, per commit

2c, every commit: full build with 0 errors and 0 new warnings (the 26 unique warnings of the start state, none new); `cleanup_fingerprint.py compare` against the pre-wave snapshot (1,092 objects, 29,123 functions) with `snapshot --like` and the move ledger: IDENTICAL after every step (the five objects of wave 2 that differ in callee order are IDENTICAL here too); `check_comment_preservation.py --docs`: nothing lost; `cleanup_names.py validate`: 0 errors; `format.sh --check`: clean (the paths that lengthened a trailing comment were moved by `cleanup_paragraph.py --rules trailing`); the include boundary; `cleanup_target_map.py verify` (the committed map against the tree: top, dirs, files); a case-sensitive resolution of every quoted include and a case-exact comparison of the index with the disk; regress texts and renders identical. 2d, every commit: format clean and a syntax-only pass of all 1,092 translation units (`cleanup_collisions.py`, 3.5 minutes) for the shared namespaces and the batches; the full build and the fingerprint (names masked) at the end.

#### The fingerprint after the namespaces, and the five objects of wave 2

At the end of the wave (the last build, every namespace and every move together) the object fingerprint compares 1,092 objects and 29,123 functions: 175 objects have `sections differ` (the RTTI name strings of polymorphic types and the local constants carry the namespace, so the section sizes grow with the longer names) and **30 objects `DIFFER` by one to twenty functions**, all of the callee-hash-order kind that wave 2 found for five (`APP_CCTV`, `BehaviourLadderGrab`, `Hud`, `HudDrc`, `GPE_Destructible_Gen`). `tools/cleanup_asm_compare.py`'s method, run on all 30 (the old tree from `git archive 88b783fc`, each translation unit compiled from its old path and from the new one with the same flags, every mangled symbol masked): no instruction differs; the only differing lines are name strings and local-constant labels. The 30 are the five of wave 2 (their callee chains now go through longer names), `Viewer.cpp`, `Movie.cpp`, `Manager.cpp`, `fire.cpp` and the other users of the `std::variant` over FIRe's display-list records, a few tools' check functions and the renderer's `Renderer::Impl` methods that name `Gear::Vec3` or `LyN::K3D` types.

#### Full regress at the end of the wave

`ZD_BIN=engine/build-wv2cd tools/regress.sh -j 2` against `out/regress/base` (never `--update`), on the last code commit (`bcd68bf1`, namespace `rdp`; the commits after it change docs, tools and the generated header's one comment): 900 cases, all identical (644 text cases line for line, 256 renders: 233 with 0 pixels differing by more than 2 and 23 with 1 to 131 (the largest channel difference 32, in small regions: `bunker_doctor_streamed` 131 pixels, `cinematic_blink_open` 28, `gs_park_ao_lyngame` 13), all under the script's 300-pixel threshold. Those 23 are not from this wave: the main checkout's older build (`engine/build`, made before wave 2) gives the same 131 pixels for `bunker_doctor_streamed` against the same baseline (`out/regress/base` dates from 2026-11-14), the object code is identical, and the pixels are stable from run to run, so the drift is between the stored baseline and this machine today (wave 2's run on the 15th had none); whoever refreshes the baseline decides), 0 failures; the runner printed `PASS`, with `ok include boundary` and `ok formatting`. `tools/cleanup_output_contract.py check --logs out/regress/new --against out/regress/base`: static 0 new (348 accepted); dynamic 307 regexes matched the baseline logs, all 307 still match (0 drifted). The `ZD_*` names (187) and the regress case names are unchanged; `main` had not moved (`git merge main`: already up to date).

#### The 10 files to spot-check

1. `engine/src/LyN/World/` (a listing: the module folder with its README and the files that wait for wave 5).
2. `engine/src/LyN/K3D/Material.h` (the namespace `LyN::K3D` around the class, the includes `"K3D/..."`).
3. `engine/src/Rabbids/Player/PlayableActor/PlayableActor.h` (the class in `Rabbids`, its path, its includes).
4. `engine/src/LyN/FIRe/Interface.h` (the `::FIRe::` trap: `class Interface final : public ::FIRe::FIRe_Interface`).
5. `engine/src/LyN/Physics/Queries.h` and `Queries.cpp` (the engine's half of a shared namespace, the Abi's types written `::physics::Ray`).
6. `engine/src/LyN/AiNative/Engine.h` (`::ai::EngineInterface`, `::ai::AIFunctionTable`: the other shared namespace).
7. `git show --stat -M 7b1f647a` (the case-only commit: 1,944 renames, the five top folders through a temporary name).
8. `engine/src/LyN/MotionLibrary/README.md` and `engine/src/Rabbids/Bunnies/README.md` (the README shape: original, tag, namespace, folder before, holds, docs, not here).
9. `docs/engine.md`, Layout (the tree, the namespaces paragraph with the old-to-new list), `CLAUDE.md` and `docs/conventions.md` section 4 (the namespaces row).
10. `tools/cleanup_move.py` (`--via-temp`, `--moves-file`, `--folders`, `--ledger`) and `docs/names.csv` (the folder and namespace rows by source).

#### What the next waves need to know

- **Files that wait in their folders under their old names** (1,156 `merge-into` and 8 `split` rows): the READMEs say so; `cleanup_target_map.py moves` and the CSV give the target of each. Waves 4 and 5 take them folder by folder; the `obj/group/modifier.h` clash is `LyN/Objects/Object.h`.
- **`tools/cleanup_target_map.py check` and the generator read the tree before wave 2c** (lowercase folders); the committed CSV is the record now, and `verify files` compares it with the tree. A merge wave updates the CSV rows it completes.
- **Namespaces**: a merged file keeps its module's namespace. The Abi's half of a shared namespace is written `::ai::`, `::physics::`, `::navigation::`... Nested helpers (`save_detail`, `flag`, `contact`, `x87`...) are the module's own business in waves 4 and 5.
- **A build is slow when the machine is shared** (`-j2`, load 6 to 10 from other sessions: about 1.5 hours for a full build); the syntax-only pass (`cleanup_collisions.py`, 3.5 minutes for all translation units) is the quick check for a rename of any size.

### Map review (2026-11-16): the plan for waves 4 and 5 changed

The user's review of the tree after wave 2 named three faults of the map: merge targets that did not read as one name each, small files that nothing folded together (and, in the first version of the review, merges that glued unrelated things), and classes in the wrong family. [target-structure.md](../target-structure.md) section 16 has the rule (one class of 400 lines or more alone, a family of small things into two to six files by sub-topic, no target over 1,250 lines, no folder with one thing), the 45 or so classes that changed family (`Sondra` to `Gameplay`, the managers to what they manage, `Inventory` to `Player`...) and the numbers: **908 files instead of 1,155** (gamecode 375, engine 416, host 89, base 9, boundary 19), the stems under 150 lines 147 to 20, no folder of 30 or more files. The CSV, its relocations file and `tools/cleanup_target_map.py` (`lint`, `report`, `moves relocate`) are the record; [merge-worklist.md](../merge-worklist.md) is the work list of waves 4 and 5: per folder the groups with their sources and sizes, the sittings of about 50 source files, the risks and what the readability rewrite must cover.

What this changes in the wave plan: **wave 4 and wave 5 each begin with one commit of renames** (`moves relocate`: 261 files that moved folder or name after wave 2c, nothing else), then work through the batches of the worklist, each batch a merge commit and a rewrite commit with the function-level fingerprint and the regress between them. The "1,156 `merge-into` rows" above are now 1,462 `merge-into` and 22 `split` rows over 908 targets; `cleanup_target_map.py verify files` is the check that the tree and the CSV agree at every step.


### Wave 3 (2026-11-16): the diagnostics layer: done, merged-ready (full regress result below)

The brief: one logging layer, tool code out of the production classes, the port-era noise out, the coded lines in ([target-structure.md](../target-structure.md) sections 9, 10 and 12, row 3). Four commits, each with its own gates; no behaviour changed (the game's output is identical except the printed lines listed below).

| step | commit | what |
|---|---|---|
| 3a | `ecfa002d` | `Gear/Logging`: `DebugSwitchTable.cpp` (162 `ZD_*` names with kind and description; 197 `getenv` sites became `Gear::switchGet`, which is `getenv`: the object code of the 74 files is identical), `ZOMBI --list-switches`, `docs/debug_switches.md` generated by `tools/debug_switches.py` (also a regress pre-check), `logCoded` / `codedLine`, `Trace.h` (one channel per `ZD_*_TRACE` / `ZD_*_LOG` switch), `zd_dump --check-log-format` (regress case `log_format`, new) |
| 3b | `c82ed2f3` | the old `Tools.cpp` of the gamecode's `Library` folder (83 members in 1,649 lines) split into `Rabbids/Inspection/` (the class `Tools.h`, the export, 8 inspector files) and `Rabbids/TestSupport/` (4 fixture files); `SectorSystem::print` to `VisibilityInspect.cpp`; `SoundWorld::list` and `scanBinds` to `SoundWorldInspect.cpp`; the CPU profile's reports to `Gear/Core/PerfReport.cpp` |
| 3c | `9165b088` | 20 "isn't implemented" runtime notes deleted (21 examined; the ledger: [wave3-notes-ledger.md](../wave3-notes-ledger.md)), `ZD_DBGMB`, the how-to-play line and the status tail; 76 trace statements onto the channels |
| 3d | `6da41fdb` | the exe's coded lines (13 of 19 written, 6 not mirrored, each with its reason) and 115 sites in the 9xxx range ([lyn-log-codes.md](../lyn-log-codes.md) 6); deviations 16 to 18; the one script that read a warning's prefix re-pointed; the output contract regenerated |

#### What I decided

1. **`Tools.cpp` goes to `Rabbids/Inspection/` and `Rabbids/TestSupport/`, not to the map's `Library/Tools/` (six parts).** The brief for wave 3 names `TestSupport`; the map review (merged the same day) planned six parts by what the getters read. One class cannot be cut into classes mechanically, so each part is a file of out-of-class member definitions of one class declared in `Tools.h`; the split by concern (getters, fixtures) is the brief's. The map's CSV row says so; wave 4's `Library` pass has nothing left of `Tools`.
2. **`$k%08X` keeps the name after it**: `object $k0123ABCD (Name.obj): the exception`. Dropping the name would lose the one thing a reader of a log has.
3. **The exe's lines are written once per cause where the exe writes at every call** (`[SNF]ERR1006`: once per field), and the spy lines only under `ZD_SND_LOG` ([I]).
4. **The Pilot hinge-frame note stays** (as `[Pilot]WAR9018`): `tools/check_sound_navlinks.py` counts it, which is the check that no shipped link needs the frame.
5. **No "dead" debug switch beyond `ZD_DBGMB` is deleted**: 21 more have no doc, script or case, but each still does something when set, and the `ZD_*` set is frozen; the list is in the ledger for the user.
6. **`LOG_INFO` status lines no switch guards stay** (`world %08X %s: %zu objects`, `sound: ...`): the brief asked for the notes, the leftovers and the traces.

#### Not done

- The 251 tool-only getters that sit on production classes (inspectors as friends of each class) are not a mechanical move: the classes still have them. 3b moved what is a whole file or function of tool code.
- `[Loading]ERR0006` and five spy lines: the code they sit in is not in the port (listed in lyn-log-codes.md 6.1).
- A pre-existing `check_doc_paths.py` baseline update: 15 misses come from the map review's docs (future paths), not from this wave.

#### Gates and the full regress

Per commit: a full build in its own directory (`engine/build-w3`, `-j2`): 0 errors, **0 new warnings** (the 31 unique warnings of the start state, none new); `cleanup_fingerprint.py`: 3a, 44 objects listed (40 callee-hash artefacts: `cleanup_asm_compare.py` 0 differing lines on every one; 4 where the new code is: `Main.cpp`, `DebugSwitches.cpp`, `Log.cpp`, `Dump.cpp`); 3b, the old `Tools.cpp`'s 115 function hashes: 114 appear unchanged in the new files; 3c, 207 objects listed (58 of the files that lost a print, 149 artefacts, a sample of 30 compiled to the same assembly); 3d, 428 listed (60 changed files, 368 artefacts, a sample of 41: 0 differing lines; `DebugSwitchTable.cpp` differs in its data only). The callee-hash artefacts grow with every shared inline function a changed header reaches (the known ones of wave 2 among them): the assembly is the judge. `check_comment_preservation.py --docs`: nothing lost; `cleanup_names.py validate`: 0 errors; `tools/format.sh --check`: clean; the include boundary; `python3 tools/test_cleanup_tools.py`: 37 OK; `tools/debug_switches.py check`: 162 names, table, sources and doc agree; `cleanup_output_contract.py check`: static 0 new (348 accepted), dynamic over the full logs 306 matched, 306 still match, 0 drifted. `check_doc_paths.py`: 15 misses that are not this wave's (the map review's future paths in `merge-worklist.md` and `target-structure.md`; the baseline is not mine to rewrite).

The ZD set: 163 names before, **162 after** (`ZD_DBGMB` removed on purpose, the ledger's section D); the regress case names: the same plus `log_format`.

**Full regress** on the last code commit (`6da41fdb`; `ZD_BIN=engine/build-w3 tools/regress.sh -j 2` against `out/regress/base`, never `--update`): 645 text cases (303 identical, **341 differ only by the lines that changed on purpose**, 1 new) and 256 renders; **0 failures**, the include boundary, the formatting and the switch table pre-checks `ok`. The 341: 2,754 lines carry the new 9xxx prefix (`[Pilot]WAR9001` 2,553, `[COB]WAR9003` 133, `[Pilot]WAR9002` 49, `[Pilot]WAR9003` 9, `[Rabbids]WAR9005` 7, one each of `[K3D]ERR9001`, `[WORld]WAR9003`, `[Pilot]WAR9017`) and 11 lines are the removed notes (`MDF_Setf parameter 102/103` in 5 cases, `the contact's turn` in 1); no `[GRP]ERR5029` or `[SNF]ERR1006` appeared (no shipped data reaches them) and no other line changed. The case list is the ledger's section F: **the user refreshes those baselines** (`tools/regress.sh --update --only <case>`; the main checkout's baselines were not touched). Renders: 21 differ by 1 to 286 pixels (the largest channel difference 255 in `ravens_arms_cloud_miss_mask`, 96 pixels), all under the script's 300-pixel threshold; they are the same drift between the stored baseline (2026-11-14) and this machine that wave 2c reported (`inventory_pickup_gone` gives the same 286 pixels with the main checkout's pre-wave-2 build). `tools/check_nursery_gas.py` and `check_saves.py` are not wired into `regress.sh` and were not run (`check_saves.py` could touch saves).


#### The 10 files to spot-check

1. `engine/src/Gear/Logging/Log.h`, `DebugSwitches.h` and `Trace.h` (the layer's three headers), then `DebugSwitchTable.cpp` (the table).
2. `engine/src/Rabbids/Inspection/Tools.h` and `PlayerInspection.cpp` (one inspector), `engine/src/Rabbids/TestSupport/FlowTestSupport.cpp` (one fixture file).
3. `engine/src/LyN/Objects/Object.cpp` (the constructor around `[GRP]ERR5029`).
4. `engine/src/LyN/Sound/SoundWorld.cpp`, `updateFields` (`[SNF]ERR1006`), and `LyN/Sound/SLib/SlibAI.cpp` (the spy lines).
5. `engine/src/LyN/World/WorldGroup.cpp` (the `[WORld]ERR9001` and `ERR9002`; there is no `[Loading]ERR0006` site: T260 (5)).
6. `tools/check_sound_navlinks.py` line 75 (the one re-pointed script).
7. `docs/deviations.md` rows 16 to 18, and `docs/after-finishing/lyn-log-codes.md` section 6.
8. `docs/after-finishing/wave3-notes-ledger.md` (every deleted note with its row) and `docs/open-traces/b.md` OT-1242.
9. `engine/src/LyN/Script/ScriptRuntime.cpp` around `traceText(Channel::ScrRule)`, or `LyN/Zones/Zone.cpp`, `Rabbids/Save/SaveManager/SaveManagerOptions.cpp`: a trace site after.
10. `docs/debug_switches.md` (generated) and `docs/conventions.md` section 8.

#### What waves 4 and 5 need to know

- **Where the Log API is**: `Gear/Logging/Log.h` (`LOG_INFO/WARN/ERROR` for text without a code, `Gear::logCoded` for an error or a warning with a key), `Gear/Logging/Trace.h` (`Gear::trace(Channel, ...)`, `traceOn`, `traceText`), `Gear/Logging/DebugSwitches.h` (`Gear::switchGet`, the table). A merged or rewritten function keeps its coded line, its `Gear::trace` call and the tag and code in its comment; a new warning takes the next free 9xxx code of its tag (the register is lyn-log-codes.md 6.2) and a new switch needs a row in the table first (`tools/debug_switches.py check`, run by `regress.sh`).
- **Test and inspection code does not go back into a class**: `Rabbids/Inspection/`, `Rabbids/TestSupport/` and the `Inspect` files beside a class (`VisibilityInspect.cpp`, `SoundWorldInspect.cpp`) are where a getter or dump goes; wave 4's `Library` and `Player` passes have no `Tools` to split.
- **Where the print was, the comment names the OT row** (`// ... (OT-0580)`): a merge keeps it.
- **A merged translation unit changes nothing in the log**: the fingerprint's callee-hash artefacts now include the files that include `Trace.h` (149 objects listed; a sample of 30 compiles to the same assembly).
