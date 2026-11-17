# The facelift: audit and plan for a readable codebase

Written 2026-11-14 for the user's refactor list (`todo for zombi decompilation.md`, lines 50 to 82). It extends [cleanup.md](cleanup.md), which stays right on the hierarchy, formatting and docs ideas and is superseded by this plan where the two differ (the order of work, the naming, the tooling). [README.md](README.md) has this folder's rules: nothing here is built before the faithful milestone, and nothing here may change behaviour.

This is an audit and a plan only. No source file was changed. Every number below comes from a script in `tools/` that anyone can rerun (the last section says how), so the same numbers can be compared after each wave.

Contents: 0 the summary and the decisions needed, 1 measurements, 2 the problems ranked, 3 where original names come from, 4 the proposed conventions, 5 the hierarchy, 6 tool entanglement, 7 tooling, 8 the waves, 9 quick wins, 10 what not to change, 11 how to rerun the scripts, 12 wave status.

## 0. Summary and decisions

### The state of the code in four sentences

The formatting is already decent (1.2% of lines over 120 characters, braces and spacing mostly fine) and the comments are rich (0.30 comment lines per code line; 37,144 address citations). What hurts is what the comments cannot fix: names (35% of identifier uses are 1 to 3 characters; 42% of parameters and 37% of locals), hex numbers standing for things we know (9,268 hex literals in code that sit outside any named constant), 1,083 distinct `zd_` names, a catch-all `tools` layer woven through the production classes (58 `ZD_*` environment variables read by engine and gamecode code, 251 functions that only the tools call), a few giant functions, and folders that hold several concepts (`puppet/`, `bunny/`, `drc/`). The fragmentation the user feels is real but narrower than "a hundred small files": 62 of the 143 files in `behaviours/` are under 40 lines, and 28 classes are spread over four or more `.cpp` files (236 files), but the median gamecode file is 89 lines and most splits follow the DLL's own classes. The engine side is consistent but cryptic in the same ways (single letters, hex), and its naming already follows LyN's module tags (25 of its 40 module folders are LyN tags verbatim).

### What the sources of original names give us (section 3)

Original names exist for classes, reflected fields, the 1,782 AI-table natives, the module tags and (from the Just Dance 4 ELF and the Wii U exe, names and structure only) LyN's file naming and class naming scheme. They do not exist for most functions: the DLL carries no function names and no RTTI. Of 535 gamecode type names, 206 (39%) are original names present in the DLL; of 12,393 function names, about 600 (5%) have an original name from any source. So "LyN naming" means taking LyN's scheme (module tags, `Module_Subject` file names, `[Module]ERR1234` log lines) and the game's class and field names where they exist, and describing everything else in words.

### Decisions the user has to make

Approved already: PascalCase types, camelCase functions and variables, descriptive names, no long snake_case identifiers.

**2026-11-14: the user approved D1 to D8** with the recommendations below, the plan's section 4 conventions as written, and one reservation: D7 is approved in principle only (installing clang-format is a download: it needs the user's separate yes, and nothing is installed until then). Section 4.8 is the final convention list; the open implementation consequences found while building wave 0's tools are noted where they apply.

| # | Decision | Recommendation | Why it needs a yes | Status |
|---|---|---|---|---|
| D1 | The `zd_` prefix: CLAUDE.md says borrowed or invented names get `zd_`. The user wants it gone. | Remove it from identifiers (1,083 names, 15,601 uses) and shaders (2 entry points). Track provenance in a committed names register (`docs/names.csv`: our name, original name, source, evidence) and in the header comment of each class (section 4.9). Keep `zd_` only in build target and tool names (`zd_dump`, `zd_sound`: they are command names the docs, `regress.sh` and the check scripts call; rename them in a later, separate step if wanted). Change the CLAUDE.md and conventions.md rule in the wave that removes the prefix. | It overturns a hard rule in CLAUDE.md. The prefix's job (telling an invented name from an original one) does not go away, it moves to the register. 28 of the 236 `zd_` types and 111 of the 648 `zd_` functions have a bare-name twin (`zd_Update` and `update`): those need a scope-aware rename and a few judgement calls, nothing else. | APPROVED 2026-11-14 |
| D2 | Data members. | `m_Name` (the DLL's exact spelling) for a member that mirrors a reflected game field; `name_` (trailing underscore, as now) for runtime state we recovered; plain `name` for fields of plain structs. The two markers tell the reader which state the game defines. | Today the game's field names live only in comments (2,950 comments cite an `m_` name; the members are `reload`, `ellipseList_`...). Adopting `m_` for reflected fields is what the user suggested and what makes Ghidra, the data docs and the code line up. It adds underscores to names (`m_speedRatio_Reload`): that is the game's spelling, so it is an exception to "no long snake_case". | APPROVED 2026-11-14 |
| D3 | File and folder names. | Files named after the class they hold, PascalCase, with the topic after it for split files (`HumanPuppetFPS.cpp`); the topic files of a split class go in a class folder named after it (`HumanPuppetFPS/Crouch.cpp`), where LyN itself would write `Module_subject.cpp`. Folders: LyN module tags and the game's family names stay lowercase (`k3d`, `gpe`, `drc`), class folders take the class name (`PlayableActor/`). | `foo_bar.cpp` is 72% of file names today and the user dislikes it. Case-only renames are a trap on macOS and Windows (case-insensitive file systems): the plan never renames `mth` to `MTH`; a class folder is always a new name. | APPROVED 2026-11-14 |
| D4 | The top-level names. | `engine/` becomes `lyn/` (the engine's real name; the exe's source paths read `g:\zombiu\proj\lyn\...`), `core/` becomes `gear/` (Gear is LyN's base library in the same paths: `extern\gear\inc\gear\core`, `memory`, `string`, `math`, `logging`), `rabbids` becomes `rabbids/`, `abi/` and `host/` stay. The system folders inside `engine/` (`physics`, `graphics`...) are our grouping, not LyN's: flatten to one folder per LyN module (about 40) and put the grouping in `docs/architecture.md`. | LyN's own tree is flat per module (JD4's 1,790 source file names are `K3D_*`, `SLib_*`, `ACT_*`...). It overturns the conventions.md text that groups modules by system. Ask before the biggest move wave. | APPROVED 2026-11-14 |
| D5 | Constants and enumerators. | Constants `kName` (1,163 already do), enumerators of an `enum class` PascalCase (`State::Loading`), unscoped enumerators `kName`. Today enumerators are 51% `kName` and 46% PascalCase. | Pure taste, but it must be one rule. | APPROVED 2026-11-14 |
| D6 | Names that are the game's own but not in our style (`AI_Spawner_Template`, `CAM_PlayableActorCamera`, `Weapon_Entity`, 52 such types). | Keep the game's exact spelling for a class the DLL registers; it is the key to the data, Ghidra and the docs. A rename map row says `source=dll-string` so nobody "fixes" it. | It is a deliberate exception to the PascalCase rule. | APPROVED 2026-11-14 |
| D7 | Formatting tool. | Install clang-format (`brew install clang-format`; this machine has none: Apple's toolchain ships clang, clangd and libclang but not clang-format, clang-rename or clang-tidy). Needed only for the final formatting pass; the facelift does not depend on it. | A download. | approved in principle 2026-11-14; the install needs the user's separate yes |
| D8 | Wave order: where tool separation sits (section 6). | Before the gamecode readability waves, so the classes the agents then rewrite no longer carry tool code. | It moves code the tools rely on; the user may prefer to do it last. | APPROVED 2026-11-14 |

## 1. Measurements

All numbers are for `engine/src` at commit `cb744c66` (2026-11-14): 1,935 files (1,055 `.cpp`, 844 `.h`, 36 `.mm`), 267,522 lines of which 205,036 are code, by `tools/cleanup_measure.py` (sizes, comments, functions, identifiers, naming style, headers, includes) and `tools/cleanup_hunt.py` (leftovers, clones, dead code, language habits, tool entanglement). Function lengths and identifier statistics are token heuristics (no compiler), good to a few percent.

### 1.1 By top-level folder

| folder | files | lines | median file | p90 file | files under 40 lines | longest function |
|---|---|---|---|---|---|---|
| `abi/` | 25 | 3,430 | 56 | 360 | 7 | table |
| `core/` | 16 | 909 | 43 | 130 | 7 | 52 |
| `engine/` (the exe) | 908 | 103,443 | 64 | 250 | 243 | 680 `Activation::run` |
| `gamecode` (the DLL) | 827 | 121,310 | 89 | 327 | 161 | 603 `zd_ProfileRecordsRegister` (a data table) |
| `host/` | 159 | 38,430 | 92 | 633 | 52 | 3,772 `headlessMain` |
| total | 1,935 | 267,522 | 75 | 303 | 470 (24%) | |

### 1.2 By gamecode subfolder (and the engine systems)

Comments per code line, share of functions with no comment in or just above them, share of identifier uses that are 1 to 3 characters (`f32`, `i32`... and `std` are not counted), functions over 100 lines, longest function.

| area | files | lines | median / p90 | files <40 lines | comments per code line | functions uncommented | 1-3 char ids | fns >100 | longest fn |
|---|---|---|---|---|---|---|---|---|---|
| gamecode root files | 22 | 3,786 | 67 / 400 | 6 | 0.18 | 48% | 50% | 2 | 139 |
| `behaviours/` | 143 | 11,588 | 44 / 184 | 62 (43%) | 0.35 | 18% | 36% | 8 | 264 |
| `bunny/` | 60 | 8,937 | 92 / 232 | 5 | 0.41 | 4% | 28% | 6 | 156 |
| `camera/` | 12 | 1,380 | 128 / 190 | 3 | 0.39 | 1% | 46% | 2 | 123 |
| `dialog/` | 6 | 714 | 88 / 137 | 0 | 0.39 | 8% | 25% | 0 | 49 |
| `drc/` | 87 | 17,369 | 151 / 379 | 3 | 0.31 | 8% | 26% | 15 | 322 |
| `entity/` | 15 | 2,880 | 203 / 360 | 2 | 0.45 | 3% | 33% | 1 | 109 |
| `flow/` | 64 | 10,409 | 95 / 364 | 14 | 0.29 | 21% | 20% | 6 | 228 |
| `gpe/` | 100 | 13,651 | 90 / 268 | 16 | 0.35 | 11% | 27% | 3 | 180 |
| `hud/` | 27 | 2,452 | 67 / 150 | 8 | 0.41 | 9% | 20% | 0 | 82 |
| `inventory/` | 2 | 546 | 273 / 394 | 0 | 0.34 | 14% | 22% | 0 | 29 |
| `managers/` | 78 | 11,289 | 85 / 353 | 12 | 0.38 | 10% | 26% | 5 | 166 |
| `missions/` | 5 | 1,249 | 234 / 655 | 0 | 0.33 | 15% | 29% | 0 | 65 |
| `music/` | 4 | 307 | 68 / 114 | 0 | 0.43 | 25% | 24% | 0 | 58 |
| `player/` | 57 | 13,263 | 169 / 449 | 5 | 0.45 | 6% | 28% | 11 | 448 `lookInput` |
| `projectiles/` | 20 | 2,502 | 86 / 267 | 4 | 0.40 | 9% | 31% | 0 | 96 |
| `puppet/` | 16 | 4,207 | 190 / 547 | 0 | 0.46 | 3% | 37% | 3 | 124 |
| `save/` | 6 | 1,074 | 94 / 204 | 1 | 0.09 | 36% | 1% | 2 | 603 (table) |
| `scripts/` | 37 | 4,257 | 81 / 254 | 5 | 0.35 | 8% | 25% | 0 | 79 |
| `sondra/` | 3 | 758 | 162 / 489 | 0 | 0.06 | 40% | 14% | 1 | 106 |
| `sound/` | 11 | 745 | 62 / 106 | 5 | 0.43 | 20% | 21% | 0 | 41 |
| `vfx/` | 24 | 2,997 | 84 / 241 | 7 | 0.34 | 10% | 29% | 0 | 81 |
| `weapons/` | 26 | 4,385 | 104 / 324 | 3 | 0.45 | 6% | 31% | 5 | 179 |
| `reflx/` | 2 | 565 | 282 / 423 | 0 | 0.14 | 65% | 24% | 0 | 39 |
| engine: `physics` | 261 | 25,539 | 56 / 206 | 88 (33%) | 0.29 | 25% | 51% | 4 | 159 |
| engine: `ui` | 155 | 17,382 | 70 / 276 | 39 | 0.18 | 44% | 36% | 11 | 680 |
| engine: `graphics` | 105 | 16,124 | 85 / 309 | 14 | 0.32 | 25% | 42% | 11 | 568 |
| engine: `sound` | 99 | 14,855 | 68 / 318 | 22 | 0.26 | 31% | 36% | 9 | 217 |
| engine: `world` | 62 | 9,636 | 74 / 313 | 15 | 0.31 | 35% | 37% | 5 | 441 |
| engine: `animation` | 78 | 7,962 | 63 / 222 | 19 | 0.30 | 19% | 37% | 4 | 203 |
| engine: `navigation` | 53 | 4,957 | 62 / 212 | 11 | 0.26 | 29% | 48% | 0 | 82 |
| engine: `base` | 43 | 2,938 | 47 / 169 | 17 | 0.27 | 31% | 64% | 1 | 191 |
| engine: `data` | 23 | 2,222 | 72 / 201 | 5 | 0.16 | 43% | 34% | 0 | 93 |
| engine: `ai` | 23 | 1,238 | 36 / 99 | 13 (56%) | 0.18 | 50% | 36% | 1 | 284 |
| engine: `video` | 6 | 590 | 59 / 137 | 0 | 0.14 | 64% | 18% | 0 | 28 |

Reading it: the gamecode is better commented than the engine, but its folders differ a lot. `behaviours/` is the only real over-fragmentation (43% of its files under 40 lines). `engine: physics` is also small-file heavy because MOTION's collision tests are one file each (88 files under 40 lines), which mirrors the original's own functions and is not a problem. The least explained areas are `sondra/`, `save/`, `reflx/`, `engine: ui` (44% of functions uncommented), `engine: ai`, `core/`, `host/`.

### 1.3 Functions, files and classes

- 12,959 functions found. Median 5 lines, 90th percentile 31. 165 are over 100 lines and 18 over 300.
- Longest 20 overall: `headlessMain` 3,772 (`host/tools/player.cpp:255`), `viewerMain` 1,221, `Activation::run` 680 (`lyn/fire/as/activation.cpp:488`, an ActionScript interpreter switch: 113 cases), `Renderer::Impl::encodeScene` 634, `scene.cpp main` 624, `vmCheck` 619, `zd_ProfileRecordsRegister` 603 (a field table written as code), `buildScene` 568, `zd_PlayerController::lookInput` 448, `Evaluator::run` 441, `APPAim::scanUpdate` 322, `zd_PlayerController::weaponControl` 308. In gamecode the next ones are `APPNotebook::zd_Update` 282, `AppInventory::screenUpdate` 276, `zd_BehaviourHitReaction::enter` 264, `APPMacroMap::input` 232, `SaveManager::treeUpdate` 228 and `treeRead` 225, `HumanPuppetThird::aimingIk` 226. The full top-20 per area is `tools/cleanup_measure.py`'s output.
- 112 files define four or more types; the extremes are `host/render/metal/renderer_impl.h` (71 types, 1,740 lines), `abi/tools.h` (44), `lyn/k3d/material.h` (25). In gamecode only `PlayerManager.h` (16) and `SaveManager.h` (15) pass 10.
- Headers: 844, median 46 lines, 14 over 500. The widest in gamecode: `PlayableActor.h` 1,051, `PlayerManager.h` 845, `bunny_actor.h` 706, `weapon_entity.h` 566, `puppet.h` 547, `drc_manager.h` 521, `app_inventory.h` 521.
- Class splits: 28 gamecode classes live in four or more `.cpp` files (236 files). The biggest: `PlayableActor` 23 files / 4,117 lines, `BunnyActor` 19 / 2,472, `TriggerExec` 16, `AppInventory` 13, `TriggerTest` 11, `MiniMap` 10, `HumanPuppetFPS` 10, `GameFlow` 10. 56 files under 60 lines sit inside such splits: those are the merge candidates. Of 533 gamecode `.cpp` files only 67 are under 40 lines; of 294 gamecode headers, 94 are (forward-declaration-sized headers, fine).
- Includes: no file-level include cycles (a good sign). `rabbids/interfaces.h` (the global engine interface pointers) is included by 379 files, `PlayerManager.h` by 201, `PlayableActor.h` by 176, `gear/types.h` 201, `gear/math.h` 163: hubs. At folder level the gamecode folders form one 53-folder cycle (every family includes the player and the managers). The engine/gamecode/abi/core/host include rule has no breaks.

### 1.4 Names

Identifier uses (comments and strings removed; 659,793): 35% are 1 to 3 characters. The commonest single-letter names: `i` 10,950, `m` 8,383, `x`, `p` 7,179, `r` 7,050, `s` 7,037, `y`, `z`, `c` 6,289, `a` 6,201, `t` 5,980, `e`, `v` 5,243, `b`, `d`, `n`. Of 15,274 parameters, 42% have 1 to 3 characters; of about 41,000 locals, 37% (heuristic). The abbreviation list uses (`obj` 1,130, `pos` 1,122, `inst` 796, `dir` 747, `pm` 684, `res` 608, `args` 581, `gm` 318, `cb` 318...) are small next to the single letters.

Naming style by category (distinct names):

| category | distinct | mix |
|---|---|---|
| types | 1,585 | PascalCase 80%, `zd_Pascal` 14%, `Mixed_Case` (the game's own) 3% |
| functions and methods (definitions) | 8,814 | camelCase 73%, one word 14%, `zd_Pascal` 7%, `Mixed_Case` 3% (the AI-table natives `ACT_CurGet`, correct), PascalCase 1% |
| data members | 4,202 trailing `_` | camelCase 71%, one word 27% |
| parameters | 1,823 | one word 65%, camelCase 32% |
| enumerators | 691 | `kName` 51%, PascalCase 46% (inconsistent) |
| namespaces | 96 | lowercase 75%, PascalCase 16% (`FIRe`, `TeXTs`, `sharedLib`: the game's), snake_case 6% (`ik_arm_detail`, `time_`, `save_detail`) |
| file names | 1,935 | snake_case 72%, one word 27% |
| folder names | 146 | one word 86%, snake_case 13% |
| macros | 4 | upper case |

So the code is far less snake_case than the brief feared: identifiers are camelCase; the long snake_case the user sees is the file names (1,395 of them), the `zd_` prefix, the globals (`g_ai_EngineInterface` 319 uses, `g_FIRe_FIRe_Interface` 180) and, in the data, the game's own `m_...` field strings.

`zd_`: 1,083 distinct identifiers, 15,601 uses. The census counts 1,097 function definitions (gamecode 619, engine 467, abi 11) and 236 types that carry it; the abi headers use it most densely (1,149 uses: `zd_OBJ`, `zd_MDF`, the vtable slots of `ai::Model` and the interfaces). In the docs: 69 files, 1,040 mentions, 508 distinct. In `tools/*.py` 47 files and `regress.sh` 110 lines mention a `zd_` name (mostly tool binaries).

### 1.5 Comments and explanations

- 61,295 comment lines over 205,036 code lines (0.30). Every file has a comment somewhere, but 445 files (23%) have no header comment in the first 14 lines (host 58, `engine: physics` 55, `engine: ui` 41, `behaviours/` 30, `gpe/` 28, `engine: world` 24, `engine: animation` 23, `flow/` 22).
- 22% of functions (about 2,850 of 12,959) have no comment inside them or on the four lines above; 47 of the 1,389 functions of 30 lines or more are uncommented (the plan's "no explanation" target is mostly about the others: addresses and the original's order are cited, what the code does in words is not).
- 37,144 address citations in the source (`0x` plus 5 to 8 hex digits), 1,299 `[V]`/`[I]` markers, 23,652 `+0xNN` field offsets in comments, 1,807 doc references, 669 bug and deviation references. 211 files have no address at all (mostly `host/`: 70, `engine: ui`: 42, `engine: sound`: 17, `core`: 12, `engine: ai`: 12, `engine: data`: 10). These are the numbers `tools/check_comment_preservation.py` must see unchanged after the facelift.
- Notes in comments: 112 mentions of TODO, FIXME, stand-in, placeholder, "not traced", "unknown"; 1,289 `[I]` marks (the largest: `drc` 101, `player` 105, `physics` 105).

### 1.6 Literal-decompile leftovers

| leftover | count | where |
|---|---|---|
| hex literals in code | 12,602; 9,268 outside a named constant, enum or case label; 4,742 with 5 or more digits (addresses, hashes, ids) | `engine: sound` 1,289 (1,222 unnamed), `drc/` 1,407, `player/` 1,226, `bunny/` 1,284, `save/` 578 (a registration table), `behaviours/` 697, `engine: ui` 700, `host` 991 |
| Ghidra local names in code (`fVar8`, `local_1c`, `param_2`) | 875 uses | all in one file: `lyn/k3d/occluder/occluder_narrow.cpp` (63 uses of `fVar8` alone); elsewhere the Ghidra names are only in comments (874: `DAT_`, `FUN_`, `bVar3`...) |
| `goto` | 16 | `engine: graphics` 10 |
| `switch` statements | 372 | 8 functions with 25 or more case labels; the largest: `Activation::run` 113, `actionName` 102, `headlessMain` 88, `HudBagItem::iconRank` 74, `Evaluator::run` 66 |
| deep nesting (6 or more levels inside a function) | 549 functions (host 146, `drc` 44, `flow` 41, engine 137 or more) | worst: `Renderer::Impl::texture` 24 levels, `Activation::runFunction` 24, `prepareEnvLights` 23 |
| runs of 4 or more near-identical lines (unrolled loops) | 121 runs, 714 lines | `save/` 16 runs (128 lines), `bunny/` 14, `drc/` 11, `engine: ui` 11 |
| floats with 6 or more decimals | 335 | `drc` 76 |
| `+0xNN` offsets in comments | 23,652 | the layout notes next to fields: correct, keep them |

### 1.7 Duplication and dead code

- Near-duplicate code (8 consecutive normalised lines occurring more than once): 7.7% of code lines (15,756). Mostly legitimate (parallel registrations, the `abi/` table, mirrored DLL functions); the clusters worth a look are `save/records_*.cpp` (34 + 27 + 26 repeated windows between the three files: the record registration), `drc/game_manual/*` against `drc/notebook/*` (24 + 16 + 12: the two GamePad apps are the same pages with different data), `mot/collision/CollideTriangle.cpp` against `PolytopeContacts.cpp` (14), `gpe/MovementAreas.h` against `MovementAreas.h` (11), `gpe/minimap/MiniMapElements.cpp` against `MiniMapElements.cpp` (12).
- Functions with no mention anywhere else (so no caller): 241 in `engine/` (4,754 lines), 240 in `gamecode` (1,459 lines), 2 in `core/`, 135 in `host/` (by name; a virtual override or a table entry can be a false positive, so every one needs a look before it is deleted). The biggest: `readInsert` (`lyn/snd/slib/set.cpp:11`, 156 lines), `wrapLine` (`lyn/fire/text_lines.cpp:87`, 124), `findLineCapsule` (`lyn/mth/wml.cpp:40`, 100).
- Production functions that only the tools mention: 175 in `engine/`, 76 in `gamecode`, 5 in `core/` (see section 6).
- Every `.cpp` is named in a CMake file (0 orphans): CMake lists all 1,103 sources by hand, so every move or rename edits `engine/CMakeLists.txt` (1,299 lines).

### 1.8 Language habits

| habit | count | note |
|---|---|---|
| C-style casts | 28 | physics 7, `host` 11, `gpe` 5: negligible |
| `new` / `delete` / `malloc` | 50 (physics 26) | raw owning pointers are rare |
| `reinterpret_cast` | 112 | `host` 36, `sound` 15, `graphics` 14, `world` 13 |
| `g_` globals | 129 | gamecode root 68 (the interface pointers), flow 14, managers 12 |
| function-local `static` state | 476 | hidden state: `gpe` 50, `ui` 34, `world` 30, `drc` 29 |
| `throw` | 544 | engine and `host` (world 108, `host` 162, graphics 60); the gamecode throws in `save/` (2) and `reflx` (8) only (`fatal`/`abort`: 89, mostly the `exit` method of a state, a false positive) |
| `printf`/`cout` | 1,162 | `host` 1,090; production code 72: `engine: sound` 15, `gpe` 15, `graphics` 11, `core` 10 |
| float spellings | `f32` 12,496, `float` 50, `double` 254 (host 129, `drc` 1, `player` 19) | consistent in the engine; the doubles are deliberate x87 mirrors in places |
| int spellings | `i32` 8,664, `int` 1,815 (`host` 767, physics 102, `graphics` 197, `sound` 154) | `int` is still the default in the older engine code |
| no-argument getters in headers | 2,996, of which not `const` 543 (18%) | a const-correctness backlog the compiler will not flag |
| by-value `std::string`/`vector` parameters | 74 | negligible |
| string literals repeated 5+ times | `" : "` 55, `"aiRef"` 47, `"state"` 34, `"not in any archive"` 22 | the reflection field names (`"m_..."`: 2,580 uses, 1,886 distinct) are the bulk and are data |

### 1.9 Tool entanglement (section 6 has the discussion)

- 58 distinct `ZD_*` environment variables are read by `core/`, `engine/` and `gamecode` code (core 19, engine 27 in 26 files, gamecode 13 in 14 files); `host/` reads 108. Total: 163 distinct names.
- `abi/tools.h` (1,014 lines, 42 types) and `rabbids/tools.cpp` (1,451 lines, 67 game-class includes) exist for the tools; `host/tools/` is 87 files and 20,431 lines (9% of the size of engine + gamecode + abi + core).
- 345 comment mentions of tools, tests, dumps, probes, census or command-line options inside production files (abi 62, engine 167, gamecode 116); 33 diagnostic-named functions with 134 uses in production code (`debugTraces` 22, `zd_DebugSerialGet` 18, `zd_LootTrace` 11, `zd_TestSurvivalSet`, `zd_TestChickenSet`, `zd_TestSequenceDone`...).
- `tools/*.py`: 226 scripts; 132 run the app, 102 of those parse its output with regular expressions, 122 name doc paths, 4 name source paths. The app's printed lines are an interface.

## 2. The problems, ranked

Ranked by how much they cost a reader who has to understand the code, with the evidence. The user's five points appear as P1 (not descriptive), P2 (organisation), P3 (over-split), P4 (literal decompile) and P5 (no LyN naming); the audit adds P6 to P14.

### P1. Names say nothing (the biggest)

35% of identifier uses are 1 to 3 characters. In a function the reader meets `a`, `b`, `c`, `p`, `m` and has to track them. Examples:

```cpp
// engine/src/rabbids/player/HumanPuppetFPSMotion.cpp:28-46 (a 40-line function, 7 locals named a, b, c, p, cc ...)
bool HumanPuppetFPS::headroomBlocked() {
    // 0x10077E10: from 0.4 m (the head sphere's radius + 0.05) over the feet to the head sphere's
    ...
    const f32 c = head_.radius + 0.05f;
    core::Vec3 a{0.0f, 0.0f, c};
    ai.OBJ_VecLocalToGlobal(object, &a, &a);
    const core::Vec3 p = position();
    a = {a.x + p.x, p.y + a.y, p.z + a.z};
    core::Vec3 b = head_.centre;
    ...
    if (std::fabs(b.x - a.x) <= 1e-07f && std::fabs(b.y - a.y) <= 1e-07f && std::fabs(b.z - a.z) <= 1e-07f) return false;
```

`c` is the sweep's start height, `a` and `b` its two ends, `1e-07f` is the zero-length test: all findable in the comment above, none in the code.

```cpp
// rabbids/gpe/InteractiveObjects.cpp:98-110
void InteractiveObjectsManager::update(f32) {
    if (templates_.empty()) return;
    playerCount_ = 0;
    if (PlayerManager* pm = PlayerManager::instance())
        for (int i = 0; i < 4 && playerCount_ < 4; i++)
            if (zd_Player* pl = pm->slot(i)) players_[size_t(playerCount_++)] = pl;
    for (int p = 0; p < playerCount_; p++) {
        zd_Player* player = players_[size_t(p)];
        if (!player || player->state == 1) continue;  // the selection left as it is
```

`pm`, `pl`, `p`, the 4 (players) written twice, `state == 1`, three nested braceless statements.

The census (`tools/cleanup_symbol_census.py`) lists 360 function names and 49 member names of 1 to 3 characters, and counts every one.

### P2. Folders mix concepts, and the structure is ours, not the game's

`rabbids/puppet/` holds `Puppet` and `HumanPuppet` (6 files for the first), but also `Steering` (863 lines, a movement controller), `SoftCol` (the characters' push-apart zone) and `GenericActionMap` (the actions' lookup table); `bunny/` has 60 files: `BunnyActor` (19 files), `BunnyController` (7), `BunnyPuppet` (8), `BaseEnemy_Puppet`, `CompassRose`, `ObstacleAvoidance`, `AI_Spawner_Template`, `ZombiTunning`, `HitActionMap` and `horde/`. The actors' base (`Actor`, `ActorDetector`, 9 files) sits in `entity/`. Section 5.3 has the worked reorganisation. The same pattern: `drc/` has 35 files at its root next to 10 class folders; `gpe/` 55 files at its root; `managers/` 69; `behaviours/bunny` 48.

At the top, `engine/src/engine/<system>/<module>` is our grouping; LyN's is flat by module. And `engine/` is not called LyN.

### P3. Fragmentation where it exists

`behaviours/`: 143 files, median 44 lines, 62 under 40; every behaviour is a header and a `.cpp`, and the `.cpp` is often a stub:

```cpp
// rabbids/behaviours/bunny/ZombieActions.cpp (24 lines in total)
void zd_BehaviourWaitUpright::enter(bool resumed) {
    // 0x10263520: the enemy puppet (vt+0xA4); the idle's generic (0x10000) becomes 0, then ...
    auto* body = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());
    if (generic_ == 0x10000) {
        generic_ = 0;
        if (body) generic_ = body->lyingPoseSet() ? 1 : 0;
    }
    zd_BehaviourGenericAction::enter(resumed);  // 0x10263630
```

The 12 smallest behaviour `.cpp` files (24 to 76 lines) are the same shape: a family (`behaviours/bunny/`: wait, fall, hit, burn, chase...) that reads best as a handful of files by family (action, hit reactions, movement, special). Class splits like `BunnyActor` in 19 files (`bunny_actor_burn`, `_decay`, `_difficulty`, `_explosive`, `_gamer_tag`, `_jammer`, `_links`, `_loot`...) follow the game's own responsibilities, but 19 is more than a reader can hold: group into 5 to 6 files by topic (state, damage, specials, loot and links, sound).

Also the opposite: 14 headers over 500 lines (`PlayableActor.h` 1,051, `PlayerManager.h` 845) that declare everything the class owns.

### P4. The decompile is still visible

- Ghidra's own variable names in code, in one file:

```cpp
// lyn/k3d/occluder/occluder_narrow.cpp:64-80 (the function is 278 lines)
        local_c = (L[1] - R[1]) * fVar13 + R[1];
        fVar8 = (L[0] - fVar10) * fVar13 + fVar10;
        fVar9 = 1.0f / R[3];
        local_60[0] = fVar8;
        local_60[1] = local_c;
        local_38 = 1.0f / ((1.0f / L[3] - fVar9) * fVar13 + fVar9);
        ...
                if (fVar13 == 0.0f) goto right_half;
```

- Magic hex with no name (9,268 of them): `(actions_.customFlags() & 0x40u) == 0 && actions_.action() != kGrabCrouchEscape` (`HumanPuppetFPSMotion.cpp:41`: what is custom flag `0x40`?), `generic_ == 0x10000`, `interactive template state == 1`, `0x1779` named only because someone did it. The game's flag names exist in reflection and docs for many of these.
- Registration written as code, 603 lines of `{"type", reflx::hashName("type"), 0x00200405, 0x00000000, 0}` (`rabbids/save/records_profile.cpp:6-21`): a table that should be data (a `constexpr` array of descriptors with named flag bits).
- Offsets, vtable slots and addresses as the only explanation: `vt+0xA4`, `+0x283 = +0x284 = 0`. Correct and necessary, but a reader needs the word next to it (`ragdollFlagsSet(false, false)` does carry one; many others do not).
- No explanation of intent: 22% of functions uncommented and 445 files with no header comment.

### P5. Format names and bland system names

`engine/` is not LyN; systems are named by file extension: `paf` (the damage message: `Callback_Paf`, `AI_Paffable` are the DLL's names), `anim` (`.trl` track lists), `eve` (`.tre`), `pam` (particles), `txd`/`oli` (dialogue texts), `mtn` (MOTION files), `res`, `cina`. The user's list in section 5.4 has the proposed names.

### P6. Tools woven into the game (section 6)

```cpp
// rabbids/drc/app_aim_scanner.cpp:401 and managers/interest_manager.cpp:122
const char* pcCorpses = std::getenv("ZD_PC_SCANNER_CORPSES");
...
static const bool trace = std::getenv("ZD_INTEREST_TRACE") != nullptr;  // tools: each stimulus added
if (trace) std::fprintf(stderr, ...
```

Environment reads and trace prints sit inside the game's classes, each with its own spelling and caching; `tools.cpp` is 1,451 lines of tool-side getters in the gamecode library (`zd_TestChickenSet`, `zd_PlayerStateGet`...).

### P7. Global state and hubs

`g_` interface pointers (129) behind a 379-includer header, 476 function-local statics, one 53-folder include cycle. Not a bug, but it hides what a class depends on. The facelift should name the dependency, not remove it: the original's path through the universe is the model ([cleanup.md](cleanup.md) 2).

### P8. Giant functions

18 functions over 300 lines and 165 over 100. Most mirror one original function; the rule (section 4.7) is to split along the original's own seams with the address ranges, and to turn data written as code into data.

### P9. Duplicated code

7.7% of lines are in repeated windows (section 1.7); a few clusters are real copies (the two GamePad apps, the three save record files).

### P10. Dead code and unused functions

481 functions with no caller by name in engine and gamecode (about 6,200 lines), to be confirmed one by one.

### P11. Inconsistent naming of the same thing

Enumerators `kName` against `Name`; members with and without trailing `_`; namespaces `time_`, `ik_arm_detail`; the same concept spelled `Weapon_Entity` (the game's) next to `WeaponHits` (ours); `g_FIRe_FIRe_Interface`; three spellings of "interface pointer" globals.

### P12. Const-correctness and types

543 non-const no-argument getters, 1,815 plain `int` (engine, `host`), 112 `reinterpret_cast`s. Low harm, easy wins later with the compiler's help.

### P13. Docs and code drift

3,169 path-like citations of source files in 60 doc files, 887 distinct file names, 508 distinct `zd_` names in the docs: every move and rename needs a doc update; today nothing checks it.

### P14. Test-only and stand-in things in the game

`[I]` marks (1,289) and `stand-in` notes (112) are the honest part; the ones that are tool fixtures (`zd_TestChickenSet`) should live on the tools side.

## 3. Where original names come from

Reading rules: the repo's hard rules apply (CLAUDE.md, conventions.md 4): no leaked Ubisoft source, and the Just Dance 4 ELF (`references/JD4/`) gives names and structure only, never byte layouts. The Wii U executables are the user's own files and were already used as a second witness ([../wiiu_map.md](../wiiu_map.md)). Nothing from these sources is committed except plain names and their source in the register (section 7.2). The PS4 build's `eboot.bin` and `Rabbids.orbis.f.prx` were studied afterwards ([ps4-names.md](ps4-names.md)): no symbols, a string pool 98.9% identical to the PC build's for the LyN-owned part, the gamecode registry identical to the DLL's; the register sources `ps4-eboot` and `ps4-prx` exist for the few PS4-only names.

### 3.1 What each source yields (counted on 2026-11-14)

| source | what it has | counts |
|---|---|---|
| `Rabbids.win32.f.dll` strings | the class registry's names, nested structs, the reflected field names; no RTTI (0 `.?AV` names), no source paths, no asserts, no log codes | 610 `rabbids::`/`rabbids_save::`/`sharedLib::` names (601 `::` names in all, 771 lines with `::`); 2,993 distinct `m_` field names |
| `ZOMBI.exe` strings | source paths of 82 files (all Gear, `videoplayer`, `ubiservices`: `g:\zombiu\proj\lyn\extern\gear\inc\gear\core\system.inl`, `contrib\k3d\sources\rendering2d\videoplayer\k3d_videorenderer.cpp`), 25 assert-like strings, 17 coded log messages (`[Sound]ERR6017: XAudio2 failed to find audio device !`, `[SNF]ERR1006`, `[GRP]ERR5029`, `[Loading]ERR0006`), 468 `::` strings (`FIRe::`, `reflx::`, `ai::`, `big::RefSerializer(...)`), 6 RTTI names (`videoplayer::Decoder_Bink`), 509 `m_` names | the module names LyN uses for its libraries (`gear`, `k3d`, `vid`), the exe's own namespaces |
| `data/abi_map.csv` (`AIFunctionsMapping.txt`) | the 1,782 AI-table natives with the real names and indices (`DYN_SpeedSet`) | 1,782, all implemented under their real names |
| `data/dll_interfaces.csv`, `data/names_exe.csv` | the DLL's 44 global interface slots, 39 exe functions we named from strings | 83 |
| the data's own names (`.reflx`, `.rflxi`, `.act`, `.ack`, `.tre`, the `Wor Descriptors`) | class names, field names, action names, object names, shader and material names | in `docs/formats/`, census scripts |
| PS4 `eboot.bin`, `Rabbids.orbis.f.prx` (2026-11-15, [ps4-names.md](ps4-names.md)) | no function, class or debug symbols (747 / 64 dynamic imports named by NID, 0 exports, no RTTI for the game's classes); a LyN string pool of 3,305 strings (98.9% already in the PC exe), 4 LyN source paths with their real casing (`C:\ZombiUDev\ZU_Code2012\LyN\Contrib\K3D\Sources\Rendering2D\...`), 3 coded log lines, 89 asserts (69 EDGE, 20 UbiServices, 0 LyN), the AI natives as a name table (1,772 of 1,782, none new), 48 engine object types, 38 `Implementation` class names, the save state machine; the prx's 715 class names and 2,997 fields equal the DLL's | names and structure only |
| `references/JD4/LynWiiRetail.elf` (Just Dance 4, the Wii build of LyN, Metrowerks mangling, not stripped) | 58,135 symbols, 29,726 functions with LyN's real function names (`SCR_*` 652, `IO_*` 621, `MTH_*` 484, `ACT_*` 314, `K3D_*` 266, `OBJ_*` 263, `DYN_*` 142, `SKL_*`, `NAV_*`, `SND_*`, `COB_*`, `CAM_*`, `STR_*`, `WOR_*`, `ZDE_*`...), 1,790 source file names (`ACT_node_action.cpp`, `BIG_read_buffer.cpp`, `COB_NavWall.cpp`, `K3D_*` 214 files, `SLib_*` 137), 670 class tags, 120 distinct coded log messages (`[K3D]FAT0014: Can't load %s info, too recent for this LyN version ...`, `[K3D]WAR1501`), a small DWARF (`.debug_info` 126 KB) | names and structure only |
| Wii U `LyN-Standalone_f.rpx` | 217 vtable class names (`GRD_Texture2D`, `K3D_SectorBV`, `SLib_AxVoiceUser`, `F2D_Allocate`, `OBJ_Interface`, `SCR_AIDll_Model`, `EVE_CameraOrder`, `ZON_ASlot_SNDFxBind`, `navigation::IActor`...), 219 source paths (Gear, RendezVous), 15 coded messages; symbol table without names | 217 + 160 vtable names in the gamecode `.rpl` |

What LyN's own tree looks like, from those paths: a root `LyN/` with `contrib/<module>` (`k3d`, `vid`), `extern/<library>` (`gear`, `ubiservices`, `RendezVous`), the engine's `src/<MODULE>`; Gear's folders are `core`, `memory`, `string`, `input`, `thread`, `container`, `math`, `serialization`, `xml`, `compression`, `logging`, `pattern`, `device`, `encryption`. LyN's own file naming: `MODULE_subject.cpp` (`ACT_node_action.cpp`, `ACT_apply_oldPipe.cpp`), function naming `MODULE_Subject` / `MODULE_b_Subject` (the leading `b_`, `u32_`, `p_` tell the return type: Hungarian), classes `MODULE_Class` (`K3D_RenderListPool`, `GRD_StreamDecl_Base`), namespaces for the newer libraries (`big::`, `ai::`, `navigation::`, `slib::`).

### 3.2 Coverage of our names

| our names | total | with an original name | how |
|---|---|---|---|
| gamecode type names | 535 | 206 (39%) | the name occurs in the DLL strings; another 8 `zd_` types are original names under a prefix (`zd_Player`, `zd_Entry`, `zd_InventoryLayout`...), so 40%. 158 are `zd_` (invented, no original name known); about 170 are helper types with neither the original name nor the prefix (`Candidate`, `Args`, `Binding`): locals of our design |
| reflected fields | 2,993 in the DLL | 1,886 distinct `"m_..."` literals used in code, 1,969 cited in comments (1,927 of those are in the DLL) | 100% of what we read has its original name; 885 of 5,207 header members carry it in a same-line comment, the rest are named by us without the link |
| AI-table natives | 1,782 | 1,782 | exact: `data/abi_map.csv` |
| gamecode function names | 12,393 | about 600 (5%) | 279 are table natives, 321 match a LyN name; the others have an address in their comment (7,220) and no name anywhere in the original |
| engine function names | 3,848 distinct | 494 (13%) share a name with a JD4 function, but most are generic words (`update`, `reset`): real matches are the natives (`MTH_*`, `ACT_*`...) and the `LyN_*` style functions | needs per-module checking |
| engine module folders | 40 | 25 are LyN tags verbatim (`act ani big cam cob dyn eve io k3d lyn mth nav net obj rdp scr skl snd str tbl time txt wor zde`...), the exe's own namespaces cover `ai`, `navigation`, `physics`, `reflx`, `savegame`, `fire` (FIRe), `snf`, `snk`, `snl`, `slib`, `loading`, `bootEnvironment` | the rest are our names: `anim` (Edge's track lists: JD4 has 8 `edgeanim*` files), `crt`, `mot`/`motion`, `pilot`, `res`, `vfx` (JD4: `EFF_*` 11, `PAR_*` 12, `PAM`), `edge` |
| file names | 1,935 | the DLL gives no file names; JD4 gives 1,790 LyN file names we can map by subject for the engine modules | a mapping table, per module |

### 3.3 The honest conclusion

- **Classes and fields**: use the game's. This is where the names are, and it covers the gamecode's surface (classes the data and docs talk about).
- **Engine modules**: LyN's tags are already ours. The extra LyN material is the file and class naming scheme from JD4 and the Wii U vtables. Use it for module and class naming where the same concept exists (names only, noted in the register as source `lyn-jd4` or `lyn-wiiu`, which satisfies the conventions.md rule that borrowed names are marked).
- **Functions inside classes**: no original names exist. Name them in words, in LyN's style where a LyN function with that job is known (`ACT_ItemSpeedGet` becomes `itemSpeedGet` inside `act::`, the native keeps its `ACT_` name at the ABI).
- **How a name is traced**: the register (`docs/names.csv`, section 7.2) has one row per renamed symbol and a `source` column: `dll-string`, `exe-string`, `reflx-field`, `abi-map`, `data-name`, `ps4-eboot`, `ps4-prx`, `lyn-jd4`, `lyn-wiiu`, `docs`, `invented`. A name with source `invented` is the old `zd_` set; a reviewer can filter by it to find what could still gain an original name.

### 3.4 What to call the engine layer

LyN is the engine's real name (the exe's source paths, the Wii U `D:\Perforce\LyN\Output\Cafe\exe\...`, the `LyN_cofig.xml` the exe refers to in a log message). So: the engine folder becomes `engine/src/lyn` (done in wave 1), the C++ namespaces stay the module tags (`k3d::`, `act::`), docs say "LyN" where they now say "the engine", and `docs/architecture.md` (wave 7) maps each LyN module to what it does and to the exe/JD4 names. The base library is Gear: `core/` became `gear/` (decision D4, wave 1). The gamecode keeps the DLL's own name for its project: `rabbids`.

## 4. The proposed conventions

Marked **A** (approved). Every **Y** of the first draft was approved on 2026-11-14 together with D1 to D8 and is now **A**; section 4.8 is the final list. These replace conventions.md section 4 ("Names and references") in the wave that removes the prefix (wave 2, see 4.6); until then conventions.md's text is what the code follows and its section 4 carries a pointer to this one. The rest of conventions.md stands.

### 4.1 Names (the normative list)

| thing | rule | example | status |
|---|---|---|---|
| namespaces | lowercase LyN module tag, or `rabbids` for the game; helpers in `detail`; no trailing underscores or snake case | `k3d`, `act`, `rabbids::detail` | A (tags exist); the snake_case ones (`time_`, `ik_arm_detail`, `save_detail`) are renamed |
| types (classes, structs, enums) | PascalCase; a class the DLL registers keeps its exact name (`AI_Spawner_Template`, `CAM_BaseCamera`, `Weapon_Entity`) | `PlayableActor`, `DamageInfo` | A; the exception for registered names is D6 (approved) |
| functions and methods | camelCase, a verb or a question for what they do (`crouchIsAllowed`, `headroomIsBlocked`), `isX`/`hasX` for tests | `flashLightUpdate` | A |
| AI-table natives | exactly the table's name, in the module's `natives` file | `ACT_CurGet`, `DYN_SpeedSet` | A (they are the ABI) |
| local variables and parameters | camelCase, a noun naming what it holds; no single letters except loop indexes `i`, `j`, `k` in a loop under 10 lines, vector components `x`, `y`, `z`, `w`, and `t` for an interpolation factor in a one-line formula | `toPlayer`, `headSphereRadius` | A |
| data members | `m_Name` for a member that mirrors a reflected game field (the DLL's exact spelling); `name_` for the runtime state we recovered; plain `name` in plain structs | `m_speedRatio_Reload`, `crouchApplied_` | A (D2) |
| constants | `kName` | `kGrabCrouchEscape` | A (D5) |
| enumerators | `enum class` values PascalCase; unscoped `kName` | `State::Loading` | A (D5) |
| macros | UPPER_SNAKE (there are 4; add none) | | A |
| globals | `g_` plus camelCase of what it is, no module doubled in the name: `g_engineInterface`, `g_physicsInterface`, `g_firInterface`; one `interfaces.h` becomes one header per dependency cluster | `g_aiEngineInterface` | A |
| files | the class name PascalCase (`PlayableActor.h`), a split's topic after it in the class folder (`PlayableActor/FlashLight.cpp`); a group of small things: the group's name (`BehaviourBunnyHit.cpp`) | | A (D3) |
| folders | LyN module tags and the game's family names lowercase (`k3d`, `gpe`, `drc`); class folders PascalCase | `rabbids/player/PlayableActor/` | A (D3) |
| shaders | the original `.fx` name as now (`.metal` of the same name and folder); `zd/` renamed `port/`; entry points without `zd_` | | A (D1) |
| invented names | no prefix; provenance in the register and the class header (4.9) | | A (D1) |

### 4.2 Abbreviations

Words, not shortenings: `index` not `idx`, `count` not `cnt`/`num`, `temporary` is never needed (name what it holds), `pointer`-suffixes dropped, `check` not `chk`, `manager` not `mgr`/`pm`/`gm` (`playerManager`), `callback` not `cb`, `context` not `ctx`, `config` not `cfg`, `buffer` not `buf`, `length` not `len`, `result` not `res`/`ret`, `value` not `val`, `current` and `previous` not `cur`/`prev`, `text` not `str`, `message` not `msg`, `source`/`destination` not `src`/`dst`, `position`, `velocity`, `direction`, `instance`, `description`, `arguments`, `deltaTime` not `dt`.

Allowed (they are the game's or LyN's own words, listed once in `docs/glossary.md`): `ai`, `dyn`, `cob`, `mdf`, `obj`, `drc`, `gpe`, `hud`, `fps`, `ik`, `uv`, `rgb`, `lod`, `bv`, `id`, `ui`, the module tags, and the original's own field names.

### 4.3 Magic numbers

A hex or decimal constant that means something gets a named `constexpr` (or an enum) next to its use, with the address or the doc that defines it: `constexpr u32 kCustomFlagNoCrouch = 0x40;  // custom flag: the action keeps the body up (0x10075D00)`. Flag bits of a reflected record become an `enum` with an `operator|`. Where the meaning is not known the number stays, with `// [I]` or "unknown" and a pointer to the open question in `docs/open-traces.md`. Table-like registrations become `constexpr` arrays.

### 4.4 Comments: what must be kept, what each file needs

Must be kept, word for word, through every move and rename (the scripted check, section 7.3): every exe or DLL address; every `[V]`/`[I]` marker with its sentence; every `+0xNN` layout note; every doc reference (`docs/player.md, Crouch`), bug number (`#58`, `OT-1219`) and deviation id (`T24`); every Ghidra function name in a comment (`FUN_10075D00`); every why-comment (a sentence that says why the original does something odd, for example "the aim's two are used the other way round from their names"). Comments may be re-wrapped and re-ordered, never shortened without a recorded reason.

Each file starts with a header comment of this shape (three to eight lines, plain words first):

```cpp
// PlayableActor: the player character. Each frame it resets its move command, runs the controller
// that picks walk, run, idle or crouch from the input, and resolves the command into the puppet's target.
// Original: rabbids::PlayableActor (PC_Actor.obj's AI, size 0x1038, registration 0x100E88A0); name from the DLL's strings.
// Mirrors: 0x10251910 (frame update), 0x100E7280 (start). Docs: docs/player.md (Movement, Behaviours, Camera).
// Open: [I] the stamina refill's order, docs/open-traces.md OT-0412.
```

Each class has a one-sentence summary; each function over 20 lines has a sentence on what it does and, over 60 lines, numbered steps in comments that follow the original's order; every function that mirrors an original function keeps `// 0xADDRESS` on its first line. A decision made by the original that looks like a bug stays commented as one (`known-bugs.md #NNN`).

### 4.5 Size guidelines

- Function: aim for 60 lines; 150 needs a reason in a comment. A function that mirrors one original function stays one function unless the original itself calls helpers; split along the original's own seams into private helpers named for what they do, each citing its address range. Data written as code becomes a table. A switch of 25 or more cases that is a dispatch table in the original stays a switch with a one-line comment per case group.
- File: aim for 100 to 600 lines; under 60 lines means "merge into the family's file" unless it is the one class's header; over 800 is a prompt to split by responsibility (conventions.md 1), not a limit. One class per public header.
- Header: expose a class's interface, not its tool access; over 500 lines means the class has several jobs (`PlayableActor`, `PlayerManager`): split the declaration into the main class and one internal header per topic (`PlayableActor/FlashLight.h`).
- Nesting: 4 levels inside a function is the target; 6 needs early returns or a helper.

### 4.6 Provenance replaces the prefix

With the `zd_` prefix gone (D1), a name's origin is in three places: the register row (always), the class header comment's "Original:" line (classes and registered structs), and the `m_` spelling of reflected fields (the exact game name is the provenance). A name that came from the JD4 ELF or the Wii U exe has `source=lyn-jd4` / `lyn-wiiu` in the register, which keeps the "names and structure only" rule auditable. CLAUDE.md's hard rule and conventions.md 4 change in the wave that removes the prefix.

> **NOTE (2026-11-14), until wave 2 lands:** D1 is approved, but CLAUDE.md's hard rule ("borrowed or invented names get the `zd_` prefix") and conventions.md section 4 are NOT changed yet: the prefix still exists in the code, and the rule is what keeps invented names marked until the register (`docs/names.csv`) and the class header comments carry that job. Wave 2 changes both documents in the same commit that removes the prefix. Until then new code follows the current rule; wave 0's dry run (`docs/names.csv`, the `music/` folder) is the only place the new conventions are already applied.

### 4.7 Engine and gamecode boundary

Unchanged: the gamecode reaches the engine only through the AI function table and the ABI interfaces; the table's names, the ABI headers' structure and the generated `ai_function_table.h` (from `tools/abi_table.py`) keep working. Names inside `abi/` that have `zd_` today (the `ai::Model` slots `zd_Reset`, `zd_Init`, `zd_Start`, `zd_Update`, the interface methods) are the boundary's own invented names for unnamed vtable slots: rename them in one commit, both sides at once, with the build as the check.

### 4.8 The final convention list (normative from 2026-11-14)

> **REVISION 2026-11-15:** the target tree, the namespaces (N1 becomes `LyN::<Module>` for the engine, one `Rabbids` for the gamecode, the exe's own spellings in `Abi`), the PascalCase folder names (N9, N10), the merge plan and the wave plan for the waves not yet done are in [target-structure.md](target-structure.md) and its CSV. Where this section and that one differ, that one wins; wave 2's order is now ABI slots, symbols, folders and files, namespaces, and waves 3 to 5 are diagnostics (with the logging layer), the gamecode merged, the engine merged.


This is what the code is brought to, by the waves; nothing in it is new relative to 4.1 to 4.7 above, which stay the detail. A reviewer or a rename-map row cites the rule by its letter.

| rule | text |
|---|---|
| N1 namespaces | lowercase LyN module tag, `rabbids` for the game, helpers in `detail`; the game's registered spellings (`FIRe`, `TeXTs`, `sharedLib`) stay |
| N2 types | PascalCase; a class the DLL registers keeps its exact spelling (D6: `AI_Spawner_Template`, `CAM_BaseCamera`, `Weapon_Entity`); the register row says `source=dll-string` and the validator refuses a rename of it |
| N3 functions and methods | camelCase, a verb or a question (`crouchIsAllowed`, `isX`, `hasX`); the AI-table natives keep the table's exact name (`ACT_CurGet`) |
| N4 variables and parameters | camelCase nouns that say what they hold; no single letters except `i`, `j`, `k` in a loop under 10 lines, the components `x y z w`, and `t` for an interpolation factor in a one-line formula; abbreviations spelled out (4.2) |
| N5 data members (D2) | `m_Name` for a member that mirrors a reflected game field, **in the game's exact spelling**: a reflected field that is not written `m_...` (`music_ID`, `music_Priority_Playing`, `AlreadyPlayed`, found in the dry run) keeps that spelling and the row says `source=reflx-field`; `name_` for runtime state we recovered; plain `name` in plain structs (the row's evidence says `plain-struct`) |
| N6 constants and enumerators (D5) | constants `kName`; the values of an `enum class` PascalCase (`State::Loading`); the enumerators of an unscoped `enum` `kName` |
| N7 macros | UPPER_SNAKE; there are 4 and none are added |
| N8 globals | `g_` plus the camelCase of what it is, the module not doubled (`g_engineInterface`, `g_firInterface`) |
| N9 files and folders (D3) | a file is named after the class it holds, PascalCase (`HumanPuppetFPS.cpp`), a split class's topic files in a PascalCase class folder (`HumanPuppetFPS/Crouch.cpp`); LyN module tags and the game's family names are lowercase folders (`k3d`, `gpe`, `drc`); no case-only renames (the file systems are case-insensitive), a class folder is always a new name; the lowercase one-word file is allowed with a warning (a module's `natives`) |
| N10 top level (D4) | `engine/` becomes `lyn/`, `core/` becomes `gear/`, `rabbids` becomes `rabbids/`, `rabbids/reflx` becomes `rabbids/reflx/`, `abi/` and `host/` stay; the system folders inside `engine/` are flattened to one folder per LyN module and the grouping moves to `docs/architecture.md` |
| N11 provenance (D1) | no `zd_` prefix on identifiers or shader entry points; build targets and tool names (`zd_dump`, `zd_sound`) keep it until a separate, later step; provenance is `docs/names.csv` (`source`: `dll-string`, `exe-string`, `reflx-field`, `abi-map`, `data-name`, `lyn-jd4`, `lyn-wiiu`, `docs`, `invented`) plus the "Original:" line of the class header comment (4.4) |
| N12 frozen | the `ZD_*` environment variable names, the launch options, `tools/regress.sh` case names and baselines, the printed lines the check scripts match (`output-contract.md`), the AI table's names and indices, `data/*.csv`, addresses and `[V]`/`[I]` markers in comments |
| N13 formatting (D7) | clang-format 23 (installed with the user's yes) with the committed `.clang-format`; `tools/format.sh` formats the files you changed, `--check` for CI and `regress.sh`; the whole tree was formatted in wave 1b (done: section 12), the shaders are not (clang-format does not know Metal) |
| N14 order (D8) | tool separation (section 6) comes before the gamecode readability waves (wave 3 before wave 4) |

The wave-0 tooling (`docs/after-finishing/facelift-tools.md`) enforces N1 to N7, N9 and N12 mechanically (`tools/cleanup_names.py validate`); the rest is review.

## 5. The hierarchy

### 5.1 The target tree (the game's source hierarchy as it would plausibly be)

```
engine/src/
  abi/              the AI function table and the interfaces (stays; header-only)
  gear/             LyN's base library (was core/): types, math, logging, random, diagnostics
  lyn/              ZOMBI.exe's LyN: one folder per LyN module, flat (was engine/<system>/<module>)
    act/ ani/ edgeanim/ eve/ skl/        animation (anim + edge merge into edgeanim, JD4 has the name)
    cam/ k3d/ rdp/ vfx/                  graphics
    cob/ dyn/ mot/ motion/ zde/          physics
    nav/ navigation/ net/ pilot/         navigation
    snd/ ...                             sound (snd with slib/ snk/ snf/ snl/)
    fire/ str/                           user interface
    obj/ scr/ tbl/ wor/                  world
    big/ res/ txt/ reflx/ savegame/      data
    io/ lyn/ mth/ crt/ time/ ...         base
    bink/                                video
  rabbids/          the game (was rabbids; the DLL's namespace)
    reflx/          the gamecode's reflection reader
    ...             section 5.3
  host/             platform, Metal, the app, tools (stays)
```

The system grouping (physics, graphics...) moves to `docs/architecture.md`. Includes become `#include "k3d/Material.h"`: module-relative as now.

### 5.2 Move map (folders)

| now | proposed | note |
|---|---|---|
| `core/` | `gear/` | Gear is LyN's real base library |
| `engine/<system>/<module>/` | `lyn/<module>/` | flatten; the system lists go to `architecture.md` |
| the `anim` and `edge` modules (done in wave 1) | `lyn/edgeanim/` | `.trl` track lists: `AnimationTrackList` |
| `rabbids/` | `rabbids/` | |
| `rabbids/reflx/` | `rabbids/reflx/` | gamecode-side reflection reader |
| `rabbids/tools.cpp`, `abi/tools.h` | `host/inspect/`, `abi/inspect/` | section 6 |
| `engine/shaders/zd/` | `engine/shaders/port/` | the shaders with no `.fx` counterpart; the original layout stays |
| `rabbids/behaviours/` | `rabbids/behaviours/` split by family (6.3) | |
| `rabbids/puppet/`, `rabbids/bunny/`, `rabbids/entity/` | section 5.3 | the worked example |
| `rabbids/drc/` | `rabbids/drc/` with `apps/` per app and `GamePadManager` in its own folder | the GamePad's applications: keep `drc` (the DLL's `DRCManager`, the Wii U GamePad's codename), explained in its README |
| `rabbids/managers/` | one folder per manager that has more than 2 files; the `Enum*Manager`s into `managers/enums/` | |
| `rabbids/flow/` | split `flow/` by game flow (`main_menu`, `loading`, `save`, `developer_menus`) as now plus the game flow classes at its root into `game_flow/` | |

### 5.3 Worked example: `puppet/`, `bunny/` and `entity/`

Today (`rabbids/`): `puppet/` (16 files: `Puppet` and 6 topic files, `HumanPuppet`, `Steering`, `SoftCol`, `GenericActionMap`), `bunny/` (60 files, mixed), `entity/` (15 files: `Entity`, `Actor` in 7, `ActorDetector` in 3, `EntityCommand`).

Proposed (class folders; each class's header and its topic files together):

```
rabbids/
  entity/
    Entity/           Entity.h/.cpp, EntityCommand, EntityHandle
    actor/            Actor + its topics (Burn, Corpse, Damage, Fall, GroundMaterial);  ActorDetector (Perception)
  characters/         what the DLL calls a puppet's parts, shared by the player and the zombies
    puppet/           Puppet.h/.cpp + Actions, Effects, Ragdoll, Signals, Water;  HumanPuppet
    steering/         Steering          (the puppet's m_Steering: move commands into a velocity)
    soft_collision/   SoftCollision     (sharedLib::SoftCol: how characters push each other apart)
    action_maps/      GenericActionMap, HitActionMap   (generic id -> action; hit kind -> reaction)
  bunny/              the zombie (the game's own word)
    BunnyActor/       BunnyActor.h/.cpp, State, Damage, Specials (burn, explosive, jammer, screamer, spitter, virucide), LootAndLinks, Sound
    BunnyController/  BunnyController + FinishHim, Scream, Spit, States, Stuck, Teleport
    BunnyPuppet/      BunnyPuppet + Effects, GenericActions, Helmet, Jammer, Stuck, AntiPenetration
    BaseEnemyPuppet/  BaseEnemy_Puppet + LookAt
    navigation/       CompassRose, ObstacleAvoidance
    horde/            AI_Horde, Wave, EnemyInWave
    spawner/          AI_Spawner_Template, ZombiTunning
```

The class file and the topic files are grouped by what the original class does, class names keep the game's spelling, and a reader who knows the DLL's classes finds each in one folder. `Steering` (863 lines) stays one file: it is one class; the folder only says what it is.

### 5.4 Format-named systems and proposed names

The rule: name a system by its LyN/game name when it has one; when the only name we have is a file extension, use a word for what it does, and keep the extension in the header comment and the register.

| now | what it is | proposed | note |
|---|---|---|---|
| `paf` (`rabbids/paf.*`, `zd_PafBodyPart`) | the gamecode's damage message: whoever hurts an object sends one to its listeners (`Callback_Paf`, `AI_Paffable` are the DLL's names) | `DamageInfo`, `DamageInfoBodyPart` (the user's suggestion; `Paffable` stays as the registered class name and is listed in the register) | |
| `anim` (`.trl`) | the Edge animation an action plays: its track list, speed, duration, signal lists | `AnimationTrackList` in `edgeanim/` | |
| `eve` `track_list` (`.tre`) | the event track list: the timeline of a cinematic or an event | `EventTrackList` (module tag `eve` is LyN's: stays) | |
| `pam` (`vfx/pam.cpp`) | a particle emitter's definition | `ParticleEmitterDefinition` | JD4 has `PAR_*` (12 files) |
| `txd`, `oli` (`lyn/txt`) | dialogue text entries and their per-language lines | `DialogTexts`, `DialogLines` | |
| `mtn` (`motion/mtn`) | a MOTION physics-setup file | `MotionSetup` | |
| `cina` | a nested cinematic-camera track | `CinematicCameraTrack` | |
| `res` | the resource container (header, data, reference table) | `ResourceContainer` | |
| `zde` | zones (`.zde`) | keep the tag (`ZDE_*` natives, 82 symbols in JD4); classes `Zone`, `ZoneModifier`, `ZoneShape` | |
| `ack`, `act` | action kits and actions | keep (`ACT_*`) | |
| `snf`, `snk`, `snl` | sound fields, kits, links | keep (the exe's namespaces) | each gets a one-line README |
| `drc` | the Wii U GamePad's applications | keep `drc`, name the app folders by app (`AppInventory`, `APPAim`...: original names) | |
| `gpe` | gameplay elements | keep (`GPE_*` in the DLL) | |
| `tbl` | object groups and shapes (the survivor's outfit) | keep (`TBL_*`) | |
| `sondra` | `Sondra`: the DLL's own class | keep | |

Also the worst "what is that" names inside classes: `zd_ProfileRecordsRegister`/`zd_WorldRecordsRegister` (the save records), `s_XP_WeaponModifiers`, `zd_Oasis`, the `APP*` classes, the `Callback_Paf`. Each gets a plain-word name and the original in the register.

### 5.5 The shaders

The shader port to HLSL for SDL3 GPU through SDL_shadercross comes after the facelift and the optimisation pass. The facelift's shader wave only changes what must change with the prefix and keeps the layout that mirrors the original `Shaders/` folder (one `.metal` per `.fx`, same names, same folders), so the later port can start from a one-to-one list. No shader is rewritten, renamed beyond the two `zd_` entry points and the `zd/` folder, or moved.

## 6. Tool entanglement

### 6.1 What is woven in (counts in 1.9)

1. **Environment switches in production code**: 163 `ZD_*` variables; production code reads 58 of them, each with its own `getenv`, its own caching (`static const bool trace = getenv(...)`) and its own spelling of "on". Some change behaviour (`ZD_PC_SCANNER_CORPSES` restores the DLL's close, deviation 12), most only print.
2. **A tools export in the gamecode library**: `abi/tools.h` (the tool-side view of every class: 42 types) and `rabbids/tools.cpp` (1,451 lines; `zd_PlayerStateGet`, `zd_SurvivorLookGet`, `zd_DrcGet`, `zd_WorkbenchGet`...). It includes 67 game-class headers: the tools' reach is the whole gamecode.
3. **Test fixtures on game classes**: `zd_TestChickenSet`, `zd_TestSurvivalSet`, `zd_TestSequenceDone`, `zd_TestActivatorDone` on the save manager and others (the fixtures the check scripts need).
4. **Tool-only getters and hooks** (251 functions that only `host/` mentions): `worldFrameEnd`, `buildScene`'s tool paths, `scanBinds`, `voices`...
5. **Trace and debug prints inside classes**: 72 `printf`/`cerr` in production code, `debugTraces` 22 uses, probe code in `lyn/snd/slib/system_keyed_probes.cpp` (22 mentions of tools in one file), `abi/tools.h` (59).
6. **Output formats as interface**: 102 check scripts parse the app's printed lines by regular expression; renaming a printed word breaks a check silently.
7. **`host/tools/`**: 87 files, 20,431 lines, five executables (`zd_dump`, `zd_sound`, `zd_physics`, `zd_fire`, `zd_nav`, `zd_scr`, `zd_bink`, `zd_scene`) and the `zd_play` library; plus the `ZOMBI --headless` mode.

### 6.2 How to separate them without losing a check

Principle: the game's classes should read as the game. Everything a check needs stays, but moves behind one named layer that production code does not read.

1. **One switch layer**: `gear/diagnostics/` (`core/debug_switches` grows into it): every `ZD_*` variable is declared once in a table (name, meaning, default, who reads it), read through one function (`diagnostics::enabled(Switch::InterestTrace)`), and listed by `ZOMBI --list-switches`. The variable names do not change. A switch that changes behaviour (deviations) is marked so in the table and stays out of the "trace" group.
2. **One trace layer**: `LYN_TRACE(module, severity, code, fmt, ...)` writing LyN-style lines (`[Interest]MSG1001: stimulus added ...`, section 8, wave 8), compiled out by `ZD_DIAGNOSTICS=0` at configure time (default on for development builds, so every check still works); the current prints become channels with their present text, byte for byte, until the check scripts are re-pointed.
3. **Inspectors instead of getters**: for each system a `<System>Inspector` (in `rabbids/<system>/inspect/`, built into a separate object library that is linked into the same dylib, so the exported tool entry point and every check keep working) that the class befriends. The getters leave the class's public interface; `tools.cpp` is split into one inspector file per system and `abi/tools.h` into `abi/inspect/<System>.h`.
4. **Fixtures behind one interface**: `TestSupport` (host side) with the fixtures' setters; the game classes expose the state, not the fixture.
5. **A freeze list of tool-visible output**: a generated table (`docs/tool-outputs.md`) of every printed line a check script matches (a script extracts the regular expressions from `tools/check_*.py` and greps the sources for the text). A rename that touches a listed line is a deliberate edit of the script in the same commit. The regress texts stay byte-identical, which is the check.
6. **`host/tools` stays** as the developer tools folder; its executables are the project's, not the game's. Naming there follows the same conventions; the 3,772-line `headlessMain` splits by command (a table of commands, one file each).

### 6.3 Order

D8: before the gamecode readability waves (wave 3), so classes shrink first. Risk: it touches every class with a getter; hence the sequential rule and the full regress after.

## 7. The tooling plan

### 7.1 Feasibility, tested here

- **Compile database**: `cmake -S engine -B engine/build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON` configures in 20 s and writes `compile_commands.json` with 1,334 entries (no build needed). The gamecode library compiles against a generated include directory (`build/gamecode_include`, `ZD_GAMECODE_INCLUDE` in `engine/CMakeLists.txt`), so a rename that moves gamecode files regenerates it.
- **clangd rename works.** Apple's `clangd` is installed (`/usr/bin/clangd`). A small JSON-RPC client (`textDocument/rename`) renamed `HumanPuppetFPS::crouchAllowed` to `crouchIsAllowed` and returned the five edits (the header declaration and the four uses) instantly, after 30 s of index warm-up. `clang-rename`, `clang-tidy` and `clang-format` are not installed (D7); `libclang.dylib` is, without Python bindings.
- **AST dump works**: `clang++ -fsyntax-only -Xclang -ast-dump=json` gives declarations with locations, useful to disambiguate (it does not locate type uses, so it is a check, not the renamer).
- **Limits**: clangd's cross-file rename relies on its index (the background index must have seen every file, and the check after the rename covers a miss: the old name must no longer appear as a whole word, then the build must pass); a rename inside a macro or across a generated header is not reached (`abi/ai_function_table.h` is regenerated, so its generator changes instead); it cannot rename a file, a folder, a CMake target or a name in a comment or the docs. Those are the rename tool's own passes.

### 7.2 The rename map

One CSV, `docs/names.csv` (committed, it is also the names register):

`scope, old_name, new_name, kind, old_file, new_file, original_name, source, evidence, reason, status`

- Generated, not typed: `tools/cleanup_symbol_census.py --csv` writes the seed (it exists; run today: 23,571 rows: 12,393 functions, 5,207 members, 1,936 types, 1,935 files, 1,163 constants, 691 enumerators, 146 folders, 96 namespaces, 4 macros) with the old name, kind, file and line, the style, the length, whether it carries `zd_`, and the best known original name with its source (`reflected-comment` 885 members, `abi-map` 279, `dll-string` 261, `lyn-list` 71, `address` 7,220: a function whose comment cites an address, `none` 14,855). The generator is then extended with proposals: the abbreviation table (section 4.2) for locals, the style rules for the kinds, the user's decisions for `zd_`.
- Reviewed in batches by area: a reviewer (an agent for the area plus the user's spot-check) fills `new_name` and `reason` for every row the rules do not decide; rows with the same `source` and the same rule are generated and only sampled. Nothing is applied from an unreviewed row.
- The applier (`tools/cleanup_rename.py`, built in wave 0) takes the map, drives clangd `rename` per symbol (types, functions, members, constants, enumerators, namespaces, globals), handles files and folders itself (`git mv`, the `#include` lines, CMake, `abi_table.py`'s output path), rewrites the names in comments and the docs in a separate token-aware pass, and writes a log of every edit. It refuses a row whose new name already exists in the scope.
- Locals and parameters (about 56,000, 36% short) are not mechanical: they are renamed by an agent reading the function with the doc, inside the folder-by-folder waves (wave 4), through clangd's local rename once the new name is chosen.
- Collisions: `zd_Update`/`update` (111 functions) and the 28 types are decided by the reviewer; the compiler is the final judge.

### 7.3 Verification, per wave

| check | what | where it applies |
|---|---|---|
| comment preservation | `tools/check_comment_preservation.py snapshot before.json --docs` before the wave, `compare before.json --docs` after: every address, `[V]`/`[I]`, doc reference, bug reference, `+0x` offset and Ghidra name keeps at least its count (63,134 address tokens, 2,976 markers... today). A merge that legitimately drops a duplicate goes in an `--allow` file with a reason. Prototyped and run (below). | every wave |
| symbol census diff | `tools/cleanup_symbol_census.py --csv after.csv`; the set of changed names must equal the map's rows (nothing renamed that is not in the map, nothing in the map left) | waves 1, 2 |
| identical code | object code compared by function with names masked: per function, the `otool -tvV` text with symbol names and addresses replaced by placeholders, hashed; the multiset of hashes must be equal before and after. Expected equal for pure renames and moves; not for merges and splits (inlining across a merged translation unit can change code), where regress is the check. A sibling check lists the exported symbols of the gamecode dylib and the engine (`nm -gU`, demangled, names masked through the map) | waves 1, 2 (strict), 4 to 6 (report) |
| `git diff --stat -M` | a move commit shows only renames plus the include and CMake lines | waves 1, 5 |
| the regress suite | `tools/regress.sh` complete (renders and texts) identical, never `--update`; run once per wave at `-j 2`, plus the part a wave touches after each batch inside the wave | every wave |
| doc paths | a link checker over the docs for repo paths and `file.cpp` names (3,169 citations in 60 files today), run in the same commit as a move; fix by the map | waves 1 to 7 |
| environment and case names | a script diffs the sorted set of `ZD_*` names and `regress.sh` case names against the baseline; both must be unchanged | every wave |
| build | zero new warnings; the engine and the dylib link; `tools/regress.sh` boundary check passes (it reads `engine/src/rabbids`: its paths are updated in the wave that moves them) | every wave |
| generated header | `tools/abi_table.py` run; `abi/ai_function_table.h` byte-identical or changed only as the rename map says | waves 1, 2 |

### 7.4 What was prototyped (committed under `tools/`)

- `tools/check_comment_preservation.py`: snapshot, compare, census. Today's tree: 63,134 address tokens (15,372 distinct) in source and docs, 2,976 markers, 1,807 doc references, 669 bug references, 23,652 offsets, 761 Ghidra names. Verified: comparing the tree with its own snapshot is clean; a snapshot with one extra `0x10077E10` made the compare print the loss and the files that hold it, exit 1.
- `tools/cleanup_symbol_census.py`: the census and the rename-map seed (`--csv`, `--summary`, `--dll-strings`, `--lyn-names`). Run over the tree; the summary above is its output.
- `tools/cleanup_measure.py` and `tools/cleanup_hunt.py`: this document's numbers; rerun after each wave and compare.

Built in wave 0 (2026-11-14; [facelift-tools.md](facelift-tools.md) documents each, `tools/test_cleanup_tools.py` tests them): the rename map's generator and validator (`tools/cleanup_names.py`, `docs/names.csv`), the clangd rename applier (`tools/cleanup_rename.py`), the file mover (`tools/cleanup_move.py`), the object-code fingerprint (`tools/cleanup_fingerprint.py`), the doc link and path checker (`tools/check_doc_paths.py`) and the output-format extractor and checker (`tools/cleanup_output_contract.py`, `output-contract.md`). They were exercised end to end on the `rabbids/music/` folder.

## 8. The wave plan

> **REVISED 2026-11-15:** waves 0, 1 and 1b are done as described; for wave 2 onwards the plan is [target-structure.md](target-structure.md) section 12 (wave plan v2). The table below is kept as the original estimate.

Rules: waves run one after another with one writer at a time (a rename touches everything; a parallel branch would conflict on every file). Within a wave, areas are done in sequence by one agent at a time, each ending in a commit that builds and passes its checks. A session here is one long agent run (about 5,000 to 8,000 lines read and rewritten, or one mechanical batch with its verification); the estimates are for the whole facelift: 40 to 50 sessions. Before wave 0 starts, finish and merge every open fidelity branch (the post chain and the rest); nothing else may be in flight during waves 1 and 2.

| wave | work | sessions | verification | risk |
|---|---|---|---|---|
| 0 | tooling: the clangd applier, the object fingerprint, the doc link checker, the output-format list, the names register seed; baseline snapshots (regress baselines are never rewritten; comment snapshot; census; both measure scripts); one end-to-end rename of a leaf symbol | 2 | the tools reproduce an identity run (rename a symbol, then back; everything compares equal) | tools disagree with the build; keep them read-only until proven |
| 1 | mechanical moves: `core/` to `gear/`, `engine/` to `lyn/` flat, `rabbids` to `rabbids/`, `tools.cpp`/`abi/tools.h` untouched; CMake lists and include roots regenerated; `regress.sh`'s boundary patterns, `abi_table.py`'s output path and the 7 other `engine/src` mentions in `tools/` (5 files) updated; the docs' paths fixed from the move map | 2 | `git diff -M` pure renames; object fingerprint identical; regress identical; link check clean | biggest blast radius: do it in 4 or 5 commits by top folder, never a mixed commit; macOS is case-insensitive: no case-only renames |
| 2 | names of types, functions, members, constants, enumerators, namespaces, globals: engine and abi first (1,100 `zd_` there), then gamecode; `zd_` removed; register filled | 4 | census diff equals the map; object fingerprint identical (function names masked); regress identical | `zd_Update` against `update` style collisions; ABI renamed on both sides in one commit; generated header |
| 3 | tool separation (section 6): switch layer, trace layer, inspectors, fixtures | 3 | regress texts byte-identical (the printed lines are the contract); every `tools/check_*.py` still passes; the `ZD_*` list unchanged | every class with a getter is touched; do the gamecode folder by folder |
| 4 | the gamecode, folder by folder (below): local names, magic numbers, comments, merges and splits, file and folder names per D3, the class folders | 18 to 22 | each folder: build clean, regress texts for gameplay folders and renders for visual ones, comment check, spot-check list | the largest wave; behaviour must not change, merges can change inlining (regress is the check); every folder commit is reviewable alone |
| 5 | the engine, module by module (lighter: names and hex, the Ghidra names in `occluder_narrow.cpp`, the giants) | 6 to 8 | as wave 4 | engine already reads better; do not touch the exe-mirroring order of operations |
| 6 | `host/`: `tools/` split by command, `renderer_impl.h`, the app; consistent names | 3 to 4 | regress; the tools still build; the 226 scripts' commands unchanged | the tools' command-line options and printed lines are an interface |
| 7 | docs: `docs/architecture.md` (the map from LyN and game concepts to folders), `docs/glossary.md`, split big docs, fix every cited path and name from the register, update CLAUDE.md and conventions.md for D1 to D6 | 3 | the link checker over all docs; the names in docs equal the register | docs are 5.2 MB: a very large edit; start it alongside wave 1 for paths only |
| 8 (later, after the facelift) | LyN-style logging layer and parity with LyN's own files and options | 3 to 4 | below | not part of the facelift's identical-output rule: it changes printed text deliberately |
| 9 (later) | shader layout and names mirror the original `.fx` files | 1 | renders identical | none; the HLSL port is a separate project |
| after | the optimisation pass (P2-D, F, G, the thermal work), then the HLSL / SDL_shadercross port | | | |

### 8.1 Wave 4 order (gamecode, smallest and most isolated first, the hubs last)

Sizes are from section 1.2.

1. `sondra/`, `music/`, `sound/`, `dialog/`, `inventory/`, `missions/` (3,000 lines in all, 1 session): small, little shared state; learn the pattern. Risk: low.
2. `hud/`, `vfx/`, `camera/`, `projectiles/` (9,300 lines, 2 sessions): visual: renders are the check.
3. `entity/`, `puppet/`, `bunny/` with `behaviours/bunny` (16,000 + 3,500 lines, 4 sessions): the worked example (5.3); `BunnyActor`'s 19 files regrouped; gameplay texts are the check (the zombie checks: `zombies`, `grabs`, `hit reactions`).
4. `weapons/` and `gpe/` (18,000 lines, 3 sessions): `Door`, `InteractiveTemplate` family; many doc references.
5. `behaviours/` common and `behaviours/player` (about 5,000 lines, 1 session): the tiny-file merges.
6. `scripts/` (4,300 lines, 1 session): trigger executors and tests, the scripted checks cover them.
7. `managers/` (11,300 lines, 2 sessions): `GameManager`, `AIManager`...
8. `flow/` and `save/` (11,500 lines, 2 sessions): `SaveManager` and the records (the 603-line table becomes data); the save checks, and never run a check against the user's real saves (known save-clobber incident): every check runs under an isolated `ZD_SAVE_DIR`.
9. `drc/` (17,400 lines, 3 sessions): the GamePad applications, `AppInventory` first; the two apps that are the same pages.
10. `player/` (13,300 lines, 3 sessions): `PlayableActor`, `PlayerManager`, `HumanPuppetFPS`, `PlayerController`: the hub types, so last; every other folder includes them.

### 8.2 Spot-check lists for the user (10 files after each wave; the user reads these and says yes before the next wave)

- Wave 1: `lyn/k3d/` listing, `rabbids/player/` listing, `engine/CMakeLists.txt` head, `tools/regress.sh` boundary section, `docs/engine.md` layout section, `rabbids/entity/Entity.h`, `gear/Types.h`, `abi/AiFunctionTable.h`, `host/app/Main.cpp`, one moved doc's links.
- Wave 2: `abi/AiModel.h`, `rabbids/player/PlayableActor.h` (member names), `rabbids/managers/GameManager.h` (`m_` against `_`), one `natives` file, `docs/names.csv` (20 rows by source), the enumerators of one `enum`, a `zd_` removed class's header comment, `rabbids/interfaces` replacement, the namespaces list.
- Wave 3: `gear/diagnostics/` headers, the switch table, one inspector (`PlayerInspector`), the new `drc/AppAimScanner.cpp` around the removed `getenv`, `host/inspect/`, `docs/tool-outputs.md`, `InterestManager.cpp`, `trigger.cpp`, one check script before/after.
- Wave 4 (after each folder): the folder's biggest class header, its longest function, a merged file, a table that became data, a header comment, one function before and after side by side, the folder's `README`.
- Waves 5 to 7: the same shape, plus `docs/architecture.md` in full.

### 8.3 Risks and mitigations

| risk | mitigation |
|---|---|
| host and platform code (`.mm`, Metal, SDL) is outside clangd's easy reach (Objective-C++) | rename in `.mm` through clangd too (it handles `.mm` with the compile database); verify by building; host is wave 6, last |
| generated headers (`abi/ai_function_table.h`) | the generator `tools/abi_table.py` is the unit; the rename changes it, and the header's diff is checked |
| docs full of paths and names | the link checker and the register; docs updated in the same commit as the move or rename that breaks them |
| `tools/*.py` referencing file paths or symbol names (4 name source paths; 102 parse printed lines) | the output-format list, `grep` of the tools for each renamed symbol and path before the commit |
| regress case names and `ZD_*` names | frozen: a script compares the sorted sets before and after each wave |
| git history and blame | moves are separate commits that contain only moves (`git log --follow`); add `.git-blame-ignore-revs` listing every mechanical commit; one logical change per commit |
| the user's real saves | known clobber (2026-11-12): every agent runs checks with an isolated `ZD_SAVE_DIR`, back up saves before each wave |
| an agent "improving" behaviour while renaming | the identical-output checks, and the rule that a diff touching an expression, not a name or a comment, is a flag for review |
| build breakage from merged translation units (inlining, ODR, static-init order) | merges only inside one class or one family; regress after each folder; no merge across modules |
| two writers | one at a time; fidelity branches merged first |

### 8.4 Later waves in short

- **Wave 8, logging and LyN parity (after the facelift):** the exe and JD4 show the original's logging: lines of the form `[Module]SEV####: text` (severities `MSG`, `WAR`, `ERR`, `FAT`; modules `K3D`, `SNF`, `Sound`, `GRP`, `Loading`, `ZON`, `EVE`, `ACT`, `Script`, `BIG`...; 17 messages in the PC exe, 120 distinct in JD4, 15 in the Wii U exe, e.g. `[K3D]WAR1501: Max Visible Sector reached. (max = %d)`). The exe's own prints, the JD4 messages and the cause each describes give the log layer's categories; it sits in `gear/diagnostics` behind the `LYN_TRACE` macro of section 6, with a per-module level, a sink to a file in the original's log folder and the debug window, and the current ad hoc prints (one of them is a how-to-play line) either become a channel or are deleted. Printed text changes deliberately here, so it is logged in `deviations.md` and the check scripts are re-pointed in the same wave.
- **Parity with LyN's own files and options:** `AIFunctionsMapping.txt` (our `data/abi_map.csv` is the same table; the engine reads the real file at start like the exe), the shader `Cache` folder (the exe compiles shaders at start into a cache; ours uses prebuilt metallibs: the cache layout and its invalidation rules, then the port to HLSL fits it), the launch options (`/Region:`, `/maxdtframes:n`... the exe's own switches: `ZD_EXE_FLAGS` carries a few today), and `LyN_cofig.xml` named in the K3D log message. The "weird junk" the user wants gone is the set of `ZD_*` switches that do the same as a retail option: the register for it is `docs/debug_features.md`.
- **Optimisation** (P2-D/F/G and the thermal work) and then the shader port come after wave 7 and wave 9; nothing in the facelift makes either harder: the layout mirrors the `.fx` files, and the diagnostics layer can be compiled out for performance builds.

## 9. Quick wins (low risk, do first, each its own commit)

1. Commit the measurement and census scripts (done here) and baseline their output.
2. `tools/check_doc_paths.py`: the link and path checker over `docs/` (3,169 citations): it protects every later step. Half a session.
3. Move the 58 production `ZD_*` reads behind one `core::debugSwitch` table (no rename, no behaviour change); the `ZD_` names stay.
4. Replace the Ghidra names in `lyn/k3d/occluder/occluder_narrow.cpp` (875 uses; one function, 278 lines): name each of the ~20 temporaries by what it holds (edge parameters of the occluder's near-plane clip). The only file in the tree where Ghidra's variable names are in code.
5. The 8 `zd_` types whose bare name is a DLL name (`zd_Player`, `zd_Entry`, `zd_InventoryLayout`, `zd_Oasis`, `zd_ShortcutItem`, `zd_WeaponState`, `zd_ZombiTunning`, `zd_GrabBiteParams`): rename them to the DLL name now, since the original name is certain.
6. Unify the enumerator style (`kName` or PascalCase) once decided (D5): 691 names, mechanical.
7. Add a header comment to the 445 files that lack one (host and engine mostly): half a session by an agent reading each file and its doc.
8. Delete the dead functions that are confirmed dead (481 candidates; start with the 20 longest, each checked by hand): about 6,000 lines.
9. Make the 543 non-const getters `const` where the compiler allows.
10. Rename the snake_case namespaces (`time_`, `ik_arm_detail`, `save_detail`, `msvc_sort`, `loot_trace`, `macro_map`): 6 names.
11. `.git-blame-ignore-revs` file in place and documented, before the first mechanical commit.
12. Turn the `records_*.cpp` registration code into tables (`save/`, 1,000 lines to about 300) in wave 4's `save/` step, or earlier alone: it is the single largest cluster of copied code, and it carries the largest block of unnamed hex.

## 10. What not to change

- **The boundary.** The engine and the gamecode talk only through the AI function table and the interfaces in `abi/`; the gamecode includes only `abi`, `core` (`gear`), `reflx` and `rabbids`. The table's names (`DYN_SpeedSet`...), their indices and `data/abi_map.csv`, and `tools/abi_table.py`'s role. Names of the vtable slots may change only in one commit on both sides.
- **The data tables**: `data/abi_map.csv`, `data/dll_interfaces.csv`, `data/names_exe.csv`, `data/serializer_labels.csv`, the Ghidra scripts under `tools/ghidra/`; their addresses are the evidence.
- **The `ZD_*` environment variable names** (the 163 of them), the launch options (`--map`, `--headless`, `--play`...), `ZD_EXE_FLAGS`, and the printed lines the check scripts match.
- **`tools/regress.sh` case names** and baselines (never `--update` in the facelift: a difference is a mistake).
- **The original's function boundaries, the order of float operations and the order of calls**: a mirrored function stays one unit (conventions.md; cleanup.md section 0).
- **Addresses, `[V]`/`[I]` markers, offsets, doc references, bug and deviation ids** in comments (section 4.4).
- **The game's own names**: registered classes, reflected `m_` fields, natives.
- **Names the tools and docs depend on, unless the docs and tools are updated in the same wave**: the binary names `zd_dump`, `zd_sound`... (renamed later, separately), the `ZOMBI` app and its modes, the `engine/build` layout the scripts read, `docs/` file names that other docs and the roadmap link to (split with redirects or an index, as cleanup.md section 3 says).
- **Behaviour**: any difference in a regress output is a mistake to be fixed in the facelift commit, never re-baselined; the only deliberate output changes are in the later logging wave.

## 11. Reproducing the numbers

```
python3 tools/cleanup_measure.py               # all tables of section 1 (--area gamecode|engine to narrow, --json)
python3 tools/cleanup_hunt.py                  # leftovers, clones, dead code, habits, tool entanglement (--section ...)
python3 tools/cleanup_symbol_census.py --summary
python3 tools/cleanup_symbol_census.py --csv out.csv --dll-strings <strings output of the DLL> --lyn-names <list>
python3 tools/check_comment_preservation.py snapshot before.json --docs      # then, after a change:
python3 tools/check_comment_preservation.py compare before.json --docs
```

Each takes 1 to 7 seconds. The original-name inputs used here were made with `strings` over `ZOMBI.exe`, `Rabbids.win32.f.dll`, the Wii U executables (decompressed by `tools/wiiu_rpx_to_elf.py`) and a symbol-table reader for the JD4 ELF; they stay outside the repo (the register keeps plain names and their source only). `compile_commands.json` for clangd comes from the CMake configure above (in `engine/build`, git-ignored).

## 12. Wave status

### Wave 0 (2026-11-14): done

The tooling ([facelift-tools.md](facelift-tools.md)) and the `rabbids/music/` dry run; merged.

### Wave 1 (2026-11-14): the mechanical top-level moves: done, merged-ready (full regress result below)

Four commits on the branch, one top-level folder each (the hashes are in `.git-blame-ignore-revs`). Nothing was renamed but folders and files: no namespace, symbol, CMake target, `ZD_*` variable or regress case changed.

| commit | move | files | `#include` lines rewritten | build |
|---|---|---|---|---|
| 1 | the `core` folder becomes `engine/src/gear` | 16 | 596 in 549 files (the `core` include prefix becomes `gear`) | 1,112 steps |
| 2 | the engine's `<system>/<module>` folders become `engine/src/lyn/<module>` (the 11 system folders vanish) | 909 in 40 module folders | 0 (module-relative includes keep their text) | 574 steps |
| 3 | the `anim` and `edge` modules merge into `engine/src/lyn/edgeanim` | 10 | 30 in 23 files | 61 steps |
| 4 | the gamecode's `rabbids` folder becomes `engine/src/rabbids`, its `reflx` reader becomes `engine/src/rabbids/reflx` | 827 | 135 in 135 files (`"reflx/reflection.h"` becomes `"rabbids/reflx/reflection.h"`) | 728 steps |

In all, `git diff -M --stat` against the wave's start: 1,752 renames (a file moved twice counts once) and 141 modified files, 3,323 insertions and 3,309 deletions: the lines are includes, CMake paths, doc paths and the hand edits listed below. Beyond the sources, the moves rewrote the CMake source lists (about 1,900 path edits), `tools/regress.sh`, `tools/abi_table.py` (the generated `ai_function_table.h` include), the comments of `tools/zombi/light.py` and `rendersettings.py`, `tools/check_crt_rand.py`, 3 data tables under `docs/sound_audit/`, about 1,000 path mentions in 60 docs and 9 source comments.

#### What I decided (the plan left it open)

1. **Per-module and per-file move rows, never a folder row for `core`, `engine`, `anim`, `edge` or a system.** `tools/cleanup_move.py` spells a moved folder also relative to every include root, which for a folder named `core`, `engine` or `anim` is the bare word: a folder row for `core` found 7,268 mentions (every `core::Vec3`) and would have rewritten them. Commit 1 used 16 file rows, commit 3 10 file rows, commit 2 40 module-folder rows through a wrapper that drops the root-relative spellings of a moved module; the wrapper is not committed (it was a 60-line script around the tool).
2. **`lyn/` is flat by module in one commit** (core, engine/flatten, edgeanim, rabbids: four commits, as the plan's "4 or 5"). The flatten did not go system by system: the middle state (`lyn/<system>/<module>`) has no value and every commit costs a rebuild.
3. **`anim` and `edge` merged into `edgeanim` in wave 1** (the plan's 5.2 lists it among the folder moves; JD4 has `edgeanim*` files; no file name clashes; the namespaces `anim::` and `edge::` stay).
4. **The gamecode's `reflx` include alias is gone.** The gamecode's reflection reader becomes `rabbids/reflx/` (N10), and the gamecode now includes `abi/`, `gear/` and `rabbids/` only (`"rabbids/reflx/reflection.h"`). That also ends the double meaning of `"reflx/..."` (the engine's `lyn/reflx` module against the gamecode's reader). `tools/regress.sh`'s boundary regex is `(abi|gear|rabbids)`, and `ZD_GAMECODE_INCLUDE` links only those three folders. The three include roots on the old gamecode folder (`zd_play`, `zd_dump`, `ZOMBI`) are removed (`src` serves them).
5. **Kept for later waves:** the namespace `core::` (its folder is `gear/` now; wave 2 decides the namespace with the rest of the names), the CMake targets (`zd_core`, `zd_engine`, `zd_reflx`: build target names keep `zd_` until the separate step of D1), the shader folder `engine/shaders/zd/` (wave 2), `rabbids/tools.cpp` and `abi/tools.h` (wave 3), file names inside the moved folders (snake_case: wave 2 and 4).
6. **The old system grouping lives in `docs/engine.md` (Layout)**, as the plan said it would until `docs/architecture.md` (wave 7); `tools/cleanup_measure.py` keeps its area names (engine: physics, ...) through a table, so wave-to-wave numbers compare.
7. **Tools changed as a side effect of the moves** (committed with them): `tools/cleanup_fingerprint.py snapshot --like BEFORE.json --map MAP` (see below), the default include roots of `cleanup_move.py` and `check_doc_paths.py`, the area names of `cleanup_measure.py` and `cleanup_hunt.py`, `tools/test_cleanup_tools.py` (the fake repository uses the new layout), and a real find: `tools/check_player_ui.py`'s `dps` census read the old gamecode folder (its count in the `player_ui_census` baseline would have changed silently) and now reads `engine/src/rabbids`.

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
  host/                             platform, Metal, the app, our tools (unchanged)
    app/ debugfeatures/ overlay/ platform/ render/ tools/
```

#### The 10 files to spot-check (this wave's list from 8.2)

1. `engine/src/lyn/k3d/` (a listing: the flat module folder) and `engine/src/lyn/edgeanim/` (the merged one, 10 files).
2. `engine/src/rabbids/player/` (a listing: the gamecode keeps its folders; only its address changed).
3. `engine/CMakeLists.txt`, the first 60 lines (`zd_core` on `src/gear`, the gamecode include root with three links) and lines 500 to 515 (`src` and `src/lyn` as the engine's roots).
4. `tools/regress.sh`, lines 50 to 65 (the boundary check; it fails when a planted `#include "k3d/x.h"` sits in `src/rabbids`: tried).
5. `docs/engine.md`, the Layout section (the new tree and the old system grouping).
6. `engine/src/gear/types.h` and the first lines of `engine/src/abi/ai_function_table.h` (`#include "gear/math.h"`; the file is generated: `tools/abi_table.py` was changed, not the header).
7. `engine/src/rabbids/player/playable_actor/playable_actor.h` (includes: `gear/`, `rabbids/reflx/reflection.h`; a hub file whose include lines changed).
8. `engine/src/rabbids/save/` listing and one of its files (135 `reflx` include lines in the whole gamecode changed; the save records use it most).
9. `engine/src/host/app/main.cpp` (untouched in content: `host/` does not move; its includes `gear/...`, `rabbids/...` and `lyn` modules still read the same, which is the point).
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
| tools, then `abi_table.py` | `tools/cleanup_density.py`, `tools/cleanup_paragraph.py` with its tests; the generator writes `// clang-format off` into `ai_function_table.h` | | | |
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
9. **Line citations moved with the lines.** The docs, the comments and the tools cite `file.cpp:123` about 1,200 times (the open traces, `marker-sweep.md`, the sound-audit tables). `tools/cleanup_line_refs.py` maps them through the diff of each commit: 61, 514, 759, 411, 562, 445, 184 and 146 citations rewritten per commit (in 10 to 16 files); 36 are left alone because the bare name exists in more than one folder (`modifier.cpp`); none points past a file's end. It must run once per commit, before committing (afterwards the docs hold the new numbers).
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

1. **A new mode, `cleanup_rename.py --token-only`, for the prefix removal** ([facelift-tools.md](facelift-tools.md), Wave 2 notes). A `zd_` spelling means one thing everywhere, so the clangd per-symbol pass (about 4 minutes per batch) was not needed; clangd was used for every rename that depends on scope (the collision renames, the enumerators, the members).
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

The brief: the target structure of [target-structure.md](target-structure.md) as approved (D1 to D17): the five top folders, the 39 LyN module folders and the 18 gamecode families, the file names of every `move` row of [target-structure.csv](target-structure.csv), the READMEs, and then the namespaces. No behaviour, CMake target, tool binary name, `ZD_*` variable, regress case name, printed line or AI-table name changed; no function was edited. 55 commits on the branch from `a565f4d2` (the hashes are in `.git-blame-ignore-revs`).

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

1. **The action vocabulary.** A `move` row takes its new path; a `merge-into` or `split` row goes into the folder of its new path and **keeps its file name** (the merge is wave 4 or 5). 1,156 merge-into rows and 8 split rows are in that state: they sit in their final folder with their snake_case name. Two files that would take one name in one folder (`obj/modifier.h` and `obj/group/modifier.h`, both going into `LyN/Objects`) keep the name of the one in the parent folder; the other is `group_modifier.h` (rule in `cleanup_target_map.py moves`). `PlayableActor.h` and `PlayerManager.h` (two split rows each) take the first row's folder. Where a header and its source pair are one `move` and one `merge-into` (`track_list.cpp` is `AnimationTrackList.cpp`, `track_list.h` waits for its merge; `files.h` is `SaveImplementation.h`, `files.cpp` waits), the pair is split by name until the module's merge in wave 5; two rows of the register stay `proposed` for that reason.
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
2. **The `::FIRe::` trap** happened as predicted: `LyN::FIRe` hides the exe's `FIRe::FIRe_Interface` for all of LyN (8 uses in `Interface.h`, `Interface.cpp` and `localizer.cpp`, now `::FIRe::`). The fix is in the `fire` commit.
3. **Not renamed on purpose**: the nested helper namespaces of the gamecode (`rabbids::save_detail`, `loot_trace`, `macro_map`), which the code uses bare inside `Rabbids`; `dyn`'s `flag` and `contact` (nested in `dyn`, used bare); `ActionScript::x87` and `arith`; `Gear::perf`; the DLL's registered `sharedLib`, `sharedLib::exec` and `rabbids_save`; the two top-level helpers `ik_arm_detail` and `msvc_sort`; the gamecode's own `reflx::` reader namespace (`Rabbids/Reflection`, the exe's spelling). `slib`, `snf`, `snk` and `snl` have no engine half, so there is nothing to move.
4. **No docs were rewritten for namespaces.** The docs cite the exe's own names (`big::`, `mth::`, `snf::`, `navigation::Implementation`...) next to ours and the two cannot be told apart by a tool; `docs/engine.md` (Layout) has the old-to-new table.
5. **Registry strings and RTTI**: the fingerprint's sections are compared (the RTTI name strings of a polymorphic type contain its namespace, so `sections differ` is expected and listed); the only `typeid` in the code compares two dynamic types (`Triggers/TriggerExecObjects.cpp`), the only demangler prints the dev-only `ZD_BENCH` site names, whose text now carries the new namespaces (no check script matches it).

#### Gates, per commit

2c, every commit: full build with 0 errors and 0 new warnings (the 26 unique warnings of the start state, none new); `cleanup_fingerprint.py compare` against the pre-wave snapshot (1,092 objects, 29,123 functions) with `snapshot --like` and the move ledger: IDENTICAL after every step (the five objects of wave 2 that differ in callee order are IDENTICAL here too); `check_comment_preservation.py --docs`: nothing lost; `cleanup_names.py validate`: 0 errors; `format.sh --check`: clean (the paths that lengthened a trailing comment were moved by `cleanup_paragraph.py --rules trailing`); the include boundary; `cleanup_target_map.py verify` (the committed map against the tree: top, dirs, files); a case-sensitive resolution of every quoted include and a case-exact comparison of the index with the disk; regress texts and renders identical. 2d, every commit: format clean and a syntax-only pass of all 1,092 translation units (`cleanup_collisions.py`, 3.5 minutes) for the shared namespaces and the batches; the full build and the fingerprint (names masked) at the end.

#### The fingerprint after the namespaces, and the five objects of wave 2

At the end of the wave (the last build, every namespace and every move together) the object fingerprint compares 1,092 objects and 29,123 functions: 175 objects have `sections differ` (the RTTI name strings of polymorphic types and the local constants carry the namespace, so the section sizes grow with the longer names) and **30 objects `DIFFER` by one to twenty functions**, all of the callee-hash-order kind that wave 2 found for five (`APP_CCTV`, `BehaviourLadderGrab`, `Hud`, `HudDrc`, `GPE_Destructible_Gen`). `tools/cleanup_asm_compare.py`'s method, run on all 30 (the old tree from `git archive 88b783fc`, each translation unit compiled from its old path and from the new one with the same flags, every mangled symbol masked): no instruction differs; the only differing lines are name strings and local-constant labels. The 30 are the five of wave 2 (their callee chains now go through longer names), `viewer.cpp`, `Movie.cpp`, `manager.cpp`, `fire.cpp` and the other users of the `std::variant` over FIRe's display-list records, a few tools' check functions and the renderer's `Renderer::Impl` methods that name `Gear::Vec3` or `LyN::K3D` types.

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

- **Files that wait in their folders under their old names** (1,156 `merge-into` and 8 `split` rows): the READMEs say so; `cleanup_target_map.py moves` and the CSV give the target of each. Waves 4 and 5 take them folder by folder; the `obj/group/modifier.h` clash is `LyN/Objects/group_modifier.h`.
- **`tools/cleanup_target_map.py check` and the generator read the tree before wave 2c** (lowercase folders); the committed CSV is the record now, and `verify files` compares it with the tree. A merge wave updates the CSV rows it completes.
- **Namespaces**: a merged file keeps its module's namespace. The Abi's half of a shared namespace is written `::ai::`, `::physics::`, `::navigation::`... Nested helpers (`save_detail`, `flag`, `contact`, `x87`...) are the module's own business in waves 4 and 5.
- **A build is slow when the machine is shared** (`-j2`, load 6 to 10 from other sessions: about 1.5 hours for a full build); the syntax-only pass (`cleanup_collisions.py`, 3.5 minutes for all translation units) is the quick check for a rename of any size.

### Map review (2026-11-16): the plan for waves 4 and 5 changed

The user's review of the tree after wave 2 named three faults of the map: merge targets that did not read as one name each, small files that nothing folded together (and, in the first version of the review, merges that glued unrelated things), and classes in the wrong family. [target-structure.md](target-structure.md) section 16 has the rule (one class of 400 lines or more alone, a family of small things into two to six files by sub-topic, no target over 1,250 lines, no folder with one thing), the 45 or so classes that changed family (`Sondra` to `Gameplay`, the managers to what they manage, `Inventory` to `Player`...) and the numbers: **908 files instead of 1,155** (gamecode 375, engine 416, host 89, base 9, boundary 19), the stems under 150 lines 147 to 20, no folder of 30 or more files. The CSV, its relocations file and `tools/cleanup_target_map.py` (`lint`, `report`, `moves relocate`) are the record; [merge-worklist.md](merge-worklist.md) is the work list of waves 4 and 5: per folder the groups with their sources and sizes, the sittings of about 50 source files, the risks and what the readability rewrite must cover.

What this changes in the wave plan: **wave 4 and wave 5 each begin with one commit of renames** (`moves relocate`: 261 files that moved folder or name after wave 2c, nothing else), then work through the batches of the worklist, each batch a merge commit and a rewrite commit with the function-level fingerprint and the regress between them. The "1,156 `merge-into` rows" above are now 1,462 `merge-into` and 22 `split` rows over 908 targets; `cleanup_target_map.py verify files` is the check that the tree and the CSV agree at every step.


### Wave 3 (2026-11-16): the diagnostics layer: done, merged-ready (full regress result below)

The brief: one logging layer, tool code out of the production classes, the port-era noise out, the coded lines in ([target-structure.md](target-structure.md) sections 9, 10 and 12, row 3). Four commits, each with its own gates; no behaviour changed (the game's output is identical except the printed lines listed below).

| step | commit | what |
|---|---|---|
| 3a | `ecfa002d` | `Gear/Logging`: `DebugSwitchTable.cpp` (162 `ZD_*` names with kind and description; 197 `getenv` sites became `Gear::switchGet`, which is `getenv`: the object code of the 74 files is identical), `ZOMBI --list-switches`, `docs/debug_switches.md` generated by `tools/debug_switches.py` (also a regress pre-check), `logCoded` / `codedLine`, `Trace.h` (one channel per `ZD_*_TRACE` / `ZD_*_LOG` switch), `zd_dump --check-log-format` (regress case `log_format`, new) |
| 3b | `c82ed2f3` | the old `Tools.cpp` of the gamecode's `Library` folder (83 members in 1,649 lines) split into `Rabbids/Inspection/` (the class `Tools.h`, the export, 8 inspector files) and `Rabbids/TestSupport/` (4 fixture files); `SectorSystem::print` to `VisibilityInspect.cpp`; `SoundWorld::list` and `scanBinds` to `SoundWorldInspect.cpp`; the CPU profile's reports to `Gear/Core/PerfReport.cpp` |
| 3c | `9165b088` | 20 "isn't implemented" runtime notes deleted (21 examined; the ledger: [wave3-notes-ledger.md](wave3-notes-ledger.md)), `ZD_DBGMB`, the how-to-play line and the status tail; 76 trace statements onto the channels |
| 3d | `6da41fdb` | the exe's coded lines (13 of 19 written, 6 not mirrored, each with its reason) and 115 sites in the 9xxx range ([lyn-log-codes.md](lyn-log-codes.md) 6); deviations 16 to 18; the one script that read a warning's prefix re-pointed; the output contract regenerated |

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
3. `engine/src/LyN/Objects/group_modifier.cpp` (the constructor around `[GRP]ERR5029`).
4. `engine/src/LyN/Sound/SoundWorld.cpp`, `updateFields` (`[SNF]ERR1006`), and `LyN/Sound/SLib/SlibAI.cpp` (the spy lines).
5. `engine/src/LyN/World/Loading.cpp` (the `[WORld]ERR9001` and `ERR9002`; there is no `[Loading]ERR0006` site: T260 (5)).
6. `tools/check_sound_navlinks.py` line 75 (the one re-pointed script).
7. `docs/deviations.md` rows 16 to 18, and `docs/after-finishing/lyn-log-codes.md` section 6.
8. `docs/after-finishing/wave3-notes-ledger.md` (every deleted note with its row) and `docs/open-traces/b.md` OT-1242.
9. `engine/src/LyN/Script/ScriptRuntime.cpp` around `traceText(Channel::ScrRule)`, or `LyN/Zones/ZoneWorld.cpp`, `Rabbids/Save/SaveManager/SaveManagerOptions.cpp`: a trace site after.
10. `docs/debug_switches.md` (generated) and `docs/conventions.md` section 8.

#### What waves 4 and 5 need to know

- **Where the Log API is**: `Gear/Logging/Log.h` (`LOG_INFO/WARN/ERROR` for text without a code, `Gear::logCoded` for an error or a warning with a key), `Gear/Logging/Trace.h` (`Gear::trace(Channel, ...)`, `traceOn`, `traceText`), `Gear/Logging/DebugSwitches.h` (`Gear::switchGet`, the table). A merged or rewritten function keeps its coded line, its `Gear::trace` call and the tag and code in its comment; a new warning takes the next free 9xxx code of its tag (the register is lyn-log-codes.md 6.2) and a new switch needs a row in the table first (`tools/debug_switches.py check`, run by `regress.sh`).
- **Test and inspection code does not go back into a class**: `Rabbids/Inspection/`, `Rabbids/TestSupport/` and the `Inspect` files beside a class (`VisibilityInspect.cpp`, `SoundWorldInspect.cpp`) are where a getter or dump goes; wave 4's `Library` and `Player` passes have no `Tools` to split.
- **Where the print was, the comment names the OT row** (`// ... (OT-0580)`): a merge keeps it.
- **A merged translation unit changes nothing in the log**: the fingerprint's callee-hash artefacts now include the files that include `Trace.h` (149 objects listed; a sample of 30 compiles to the same assembly).


### Wave 4 (2026-11-17): the gamecode's merges: in progress (`Rabbids/Behaviours`, `Entity`, `Puppet`: 4.1a to 4.1d; `Rabbids/Bunnies`: 4.2a and 4.2b; `Rabbids/Weapons`: 4.4a; `Rabbids/Gameplay`: 4.5a and 4.5b, done; `Rabbids/Triggers`, `Rabbids/Managers`: 4.6a and 4.6b)

The brief: [merge-worklist.md](merge-worklist.md) section 4.1, a merge commit and a readability-rewrite commit per batch, each with the function-level fingerprint and the regress.

#### Step 0: the relocations (one commit of renames)

`cleanup_target_map.py moves relocate` gave 261 pairs; 260 were applied with `cleanup_move.py --via-temp --moves-file` (2,113 edits in 731 files: 1,153 `#include` lines in 669 files, 737 path mentions in CMake, scripts and the sound-audit tables, 171 in docs, 51 in comments); the 261st, the old `Tools` of `Library`, had already been split in wave 3b. Three things the review's relocation file did not say and the tree now does: the `Nmob/modifier.{h,cpp}` of `NavigationModifier` take the name `nmob_modifier` (the map's clash rule: `modifier` is the module's old `nav/modifier`, now `NavModifier`), the two wave-3 files `log_format_check.{h,cpp}` are `LogFormatCheck` (the lint wants a PascalCase target), and the CSV has `move` rows for the 21 files wave 3 added (`Inspection/`, `TestSupport/`, `Trace`, `PerfReport`, `VisibilityInspect`...), so `cleanup_target_map.py verify files` is clean (1,965 files, 0 differences, no relocation pending) and `lint` has no error (`Activation.cpp`, 1,254 lines since wave 3's trace sites, is a documented giant now). The relocations file holds its header only. Docs that named a folder the review folded away (the inventory's and the sound helpers' old folders, among others) point at the folder the files went to; the worklist lost its "(from `X`)" marks.

Gates: full build in `engine/build-w4a`: 0 errors, 0 new warnings (the 26 unique of the start); `cleanup_fingerprint.py snapshot --like` with the ledger against the snapshot of the start (1,110 objects, 29,171 functions): `IDENTICAL`; comment preservation `--docs`: nothing lost; `cleanup_names.py validate` 0 errors (three folder rows of the review were `proposed` and are `applied` now) and the census check 21,574 names, 0 absent, 0 unexpected; `check_doc_paths.py`: 11 misses not in the baseline (15 at the start of the wave: the map review's future paths), none of them new; `tools/format.sh --check`, the include boundary, `debug_switches.py check`, the 41 tool tests (`MergeTool` and the by-function fingerprint test are new).

#### Tooling of the wave

`cleanup_fingerprint.py compare --by-function --scope TEXT` (the multiset of name-masked function hashes of a folder, listed as CHANGED, DISAPPEARED and APPEARED by name), `cleanup_asm_compare.py FILE --merged-from OLD...` (the assembly judge for a merged translation unit), `cleanup_merge.py` (the merge of a group): [facelift-tools.md](facelift-tools.md) sections 4 and 7.

#### 4.1a, the merge commit: `Behaviour`, `ActionBehaviours`, `DeathBehaviours`, `HitBehaviours`, `PlayerArms`, `PlayerInteraction`, `PlayerTraversal`

`cleanup_merge.py` merged 43 files (22 headers, 21 sources; 4,364 lines) into 14 (7 headers, 7 sources; 4,191 lines; the 173 lines that went are the repeated includes and the helpers that the parts each had: `make` in the two tables, `nonNull` in three traversal files, `kSnapBox1`, and a second `kTakeOut`). `BehaviourManager` only keeps its name. 28 other files had their includes pointed at the merged headers (duplicates dropped), 34 files' path mentions and 24 line citations were mapped. Two things the first run found: (1) **`-ffp-contract=off`**: the arithmetic files are listed by name in `set_source_files_properties` blocks of `engine/CMakeLists.txt`; a merge that leaves an old name there silently drops the flag from the merged file (CMake ignores a source that does not exist), and neither the fingerprint nor the assembly compare sees it (both compile with the new file's flags). `cleanup_merge.py` now rewrites those lists, reports a group that mixes flagged and unflagged files (`ActionBehaviours`: `behaviour_paired_action` was flagged, `behaviour_action` not; `PlayerTraversal`: the ladder, the obstacle and the commode, not the deep water), and `cleanup_asm_compare.py --merged-from` compiles every old file with the options it had at the base commit; with the merged file flagged, the unflagged parts compile to the same assembly (no fusable operation in them). (2) **The register**: a name that a merge drops (an identical helper) is a `removed:` row of `docs/names.csv` and a name that a rewrite adds (a constant, a step function) is an `added:` row; `cleanup_names.py validate` and `census-check` know both (the census check excuses a new or a missing name only when a row says so).

Gates: build 0 errors, 0 new warnings; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Behaviours/` against the snapshot before the merge (70 objects, 827 functions before, 56 objects, 810 after): 107 CHANGED, 4 DISAPPEARED, 12 APPEARED by name, all of them judged with `cleanup_asm_compare.py --merged-from` on the seven merged files: 191 functions compile to the same assembly (symbols and local labels masked), 9 differ: the vtable of `BehaviourHitLanding`, `BehaviourHitSurface` and `BehaviourAfterRaise` is now addressed directly (the class's key function is in the same translation unit), `BehaviourHitLanding::enter` and `BehaviourHitSurface::initSurface` have `BehaviourHit::enter` and `init` inlined (they are in the same unit now), `BehaviourHitLanding::configure` is rescheduled around that, and the zombies' table lambda has `BehaviourTable::add` inlined; the rest of the list is the callee-hash-order artefact and the `make<T>` instances' per-unit copies. Comment preservation `--docs`: nothing lost (the one `0x9BD6CFAB` of the deduplicated `kSnapBox1` is in `docs/after-finishing/comment-preservation-allow.txt`); names `validate` 0 errors, census check 21,574 names, 0 absent, 0 unexpected (4 `removed:` rows); `check_doc_paths.py` 11 (none new); format, include boundary, switch table, 41 tool tests; 236 text cases identical (`player_`, `zombie_`, `scanner_`, `backpack`, `pistol_`, `shotgun_`, `hunter_`, `melee`, `mounted`, `fatal`, `bed_`, `aim`, `death`, `grab`, `reload`).

#### 4.1b, the merge commit: `PlayerPosture`, `PlayerMovement`, `PlayerShooting`, `PlayerWeapons`, `PlayerHit` (and `PlayerPaired`, `PlayerFinishHim` renamed, not merged)

47 files (24 headers, 23 sources; 2,403 lines) became 10 (5 headers, 5 sources; 2,209 lines; the lines that went are repeated includes and `moveToward0`, which the crouch-in's and the slide's files each had). Two decisions the merge forced, both about `-ffp-contract=off` (the CMake lists name the arithmetic files, and a few files have the `#pragma clang fp contract(off)` after their own includes instead):

- **`PlayerPaired` and `PlayerFinishHim` stay two files** (the map had them as one, `PlayerPaired`): the paired player's source is on the CMake list (the flag covers its headers too), the finishing blow's is not (its pragma comes after the includes, so the header's inline functions it uses, `matrixSlerp` and `quatFromMatrix` of `Rabbids/Math/Matrix.h`, are built with fused multiply-adds). In one flagged file the 117 fused instructions of `BehaviourFinishHim::update`'s inlined copies would become separate multiplies and adds: a (tiny) numeric change in a merge that must change nothing. The CSV rows are `move` rows to `PlayerPaired` and `PlayerFinishHim`, with the reason in their notes.
- **`PlayerPosture` keeps the contraction of its unflagged half**: `BehaviourCrouched::areaFind` (the crouched source was not on the list) had a fused sum of squares; in the flagged merged file it was a multiply and an add. The part is wrapped in `#pragma clang fp contract(on)` ... `contract(off)` and the assembly is the same again. `PlayerMovement` (three flagged files, four not) and the other groups compile to the same assembly with the flag on the whole file, so they need nothing. (The linked `matrixSlerp` / `quatFromMatrix` are the same fused copies in the old and the new `librabbids`: 12 and 3 fused instructions; the linker keeps one copy of an inline function.)

Gates: build 0 errors, 0 new warnings; `compare --by-function` against the 4.1a snapshot (56 objects, 810 functions before; 38, 787 after): 13 CHANGED, 2 DISAPPEARED, 9 APPEARED by name (the callee-order artefact in `BehaviourSlide`, `BehaviourSleep` and the `std::vector` copies for `WeaponHit` and `HitEnvironment`, the vtable addressing of `BehaviourMeleeAttack`/`BehaviourShoot` destructors); `cleanup_asm_compare.py --merged-from` on the five merged files: 162 functions equal, 2 differ (the `BehaviourMeleeAttack` destructors: the vtable is addressed directly now that its key function is in the unit); the three objects outside the scope that the compare lists (`PlayerControllerWeapon`, `weapon_entity_hand_to_hand_sweeps`, `weapon_entity_press_hits`) compile to the same assembly as before. Comment preservation `--docs`: nothing lost; names `validate` 0 errors, census 21,570 names, 0 absent, 0 unexpected; format, `check_doc_paths.py` (11, none new), 191 text cases identical (`player_`, `pistol_`, `shotgun_`, `hunter_`, `melee`, `mounted`, `fatal`, `bed_`, `aim`, `reload`, `weapon`, `bat_`, `rifle_`, `throwable`, `pad_`, `crossbow`, `zombie_finish`, `zombie_grab`, `scanner_`, `water_player`, `safehouse_`).

#### 4.1a and 4.1b, the readability rewrite (one commit per batch, built and gated together)

The 17 merged files and the two that were only renamed (`BehaviourManager`, `PlayerFinishHim`/`PlayerPaired`; 30 files in all, headers and sources) went from 7,390 to 8,862 lines (the file comments, the named constants and the blank lines; 6 lines were over 120 columns before and are the same 6 comments now). The work, by what the worklist asks for:

- **Locals and parameters are words** (`puppet`, `actor`, `standPoint`, `rungHeight`...); no decompiler name was left in these files; the members that other families use (`m_UseHeadHealth`, the reflected and shared ones) were not renamed (one agent renamed `m_UseHeadHealth` and the zombies' build caught it).
- **Literals**: the lines of the 30 files that carry an unnamed hex literal went from 246 to the table rows and the enum definitions themselves (`Behaviour.cpp`'s two slot tables, `BehaviourId`, the record flags: the DLL's values, each with a header row or a comment). The register gained 316 constants and 87 enumerators (`added:` rows: action and generic-action ids, signal lists, bone hashes, masks, tolerances, counts, the states of the state machines). The behaviours' slot ids are one enum, `BehaviourId` in `Behaviour.h` (every class of the player's table and of the zombies' has an enumerator: 4.1c replaces the literal in its `id()` with it), and `id()` of every merged class returns its enumerator. The tables' priority, channel and blocked-channel columns stay hex: the channel bits have no known names.
- **Three functions were cut at their seams, in the original's order**: `BehaviourFinishHim::update` (190 lines; 7 steps, `FinishAction` and `Pull`), `BehaviourInteraction::walkIn` (148; 6 steps) and `BehaviourScanner::update` (174; one function per arm of its switch and three sub-steps). `BehaviourBackpack::update` (111) has no seam and stays whole. **`BehaviourPairedAction::align` (139) stays whole, on purpose**: its first cut (5 steps) changed the game: four regress cases (`zombie_roam`, `door_push_zombie`, `zombie_door_bash_barricaded`, `zombie_type_super`) moved by a few thousandths from tick 800 on, and the cause is in the compiled code, which neither the per-function hashes nor the float-op counts showed. `ActionBehaviours.cpp` is on CMake's `-ffp-contract=off` list, so the header's inline functions (`mulRows`, `inverseRows`) built in that unit are unfused; the original `align` *called* them, and the call lands on the copy that the linker keeps, which another (unflagged) unit built with fused multiply-adds (16 and 17 fused instructions in the linked `librabbids`). The steps made the compiler inline them, so the unfused local copies ran instead. Rule for the later batches: **in a unit built with `-ffp-contract=off`, do not cut a function that calls an inline header function (`mulRows`, `matrixSlerp`, `rotationAbout`...) unless the assembly compare shows the same calls and no function `DISAPPEARED`**; `align` is the one case so far, and the whole-function rewrite compiles to the same instructions.
- **One statement per line**, the one-line `if (a) { b; c; }` forms expanded, the long boolean conditions wrapped where the formatter allows; nested ternaries became `if` chains where they compile to the same code (one could not: the `moveBlend_` clamp of `BehaviourObstacle::vault` compiled to selects instead of branches in every other form; it stays, with a comment saying why).
- **Names register**: 442 `added:` rows, 5 renames (`kPush` to `kPushAction`, `kSlideUnder` to `kSlideUnderGenericAction`, `kept` to `keptWhilePlaying`, `letsGo` to `letsGoOfGrab`, `f0C_` to `scareUpdate_`) and 2 `removed:` rows. The rows were made from the census (`census-check` lists every name that is new or gone; a script wrote one row per name from the two seeds), so the register and the code agree by construction.

How it was checked, since the rewrite must compile to the same code: every function of the 30 files has the same instructions as before (symbols and local labels masked, each old file compiled with its own options), except the three cut functions and their steps: `cleanup_asm_compare.py FILE --base HEAD --merged-from FILE` (the file against itself at the base commit) says 0 differing functions for every file but `PlayerInteraction.cpp` (`walkIn`, `BehaviourScanner::update`) and `PlayerFinishHim.cpp` (`update`); the float operations of the cut functions were counted against the originals by the agents (the same `fmul`/`fadd`/`fmadd` counts; the register allocation differs), and all three live in units that are not on the `-ffp-contract=off` list, where the inlined header functions are built fused like the linked copies. The full text regress (648 cases: 644 identical on the first run; the four that differed were the `align` cut, above, and are identical without it; after that fix the 215 cases of the families that reach the changed code were run again, all identical, and the player and zombie renders: 0 pixels differ by more than 2) covers their behaviour (the finishing blow, the scanner, the interactions, the paired animations).

#### 4.1c, the merge commit: `ZombieHitReactions`, `ZombiePursuit`, `ZombieActions`, `ZombieGrabs`, `ZombieEnvironmentGrabs`, `ZombieSpecials`, `ZombiePathMove`, `ZombiePathMoveLinks`

47 files in `Rabbids/Behaviours/Zombies/` (23 headers, 24 sources; 4,820 lines) became 15 (7 headers, 8 sources; 4,645 lines; the lines that went are repeated includes and `playGeneric`, which the spit's and the scream's files each had: a `removed:` row in `docs/names.csv`). Three decisions the map did not foresee, two of them about `-ffp-contract=off` (the merged file takes the flag, and what the asm compare says decides):

- **The grab family is two files, not one.** The map had `ZombieGrabs` (the grab-bite, the environment grabs, the paired bunny, the finish-him freeze). `behaviour_grab` and `behaviour_paired_bunny` were on CMake's `-ffp-contract=off` list, `behaviour_environment_grab` and `behaviour_finish_him_freeze` were not. In one flagged file the unflagged half changed (`BehaviourFinishHimFreeze::update`, `BehaviourCrouchGrab::update` and `BehaviourLadderGrab::begin` lost their fused multiply-adds); wrapping the half in `#pragma clang fp contract(on)` fixed the freeze but not the other two, because they inline `Gear::dot`, `Gear::length` and `Gear::normalize` (header functions, built with the unit's own contraction, which a pragma further down does not change). So the flagged half is `ZombieGrabs` (grab, paired bunny) and the unflagged half `ZombieEnvironmentGrabs` (the crouch-area and ladder grabs, the freeze); each compiles to the same assembly as its old files (the one difference is the vtable of `BehaviourGrab::pair`, addressed directly once the key function is in the unit).
- **`ZombieActions` loses its flag**: `behaviour_generic_action` was on the list, the other four sources (`play_action`, `delayed_action`, `wait_upright`, `fall`) were not. Compiled without the flag the merged file gives the same instructions as the five old files (`BehaviourFall::update` keeps its fused sum of squares, the generic action has no fusable operation), so the file is off the list. (The flagged alternative changed `BehaviourFall::update`, and no pragma helps there: `Gear::normalize` is inlined.)
- **`ZombiePathMove` and `ZombiePathMoveLinks` stay two sources** (the map merged them: 988 lines before the rewrite, over the soft cap of 900): the follower and its navigation links, one class header (`ZombiePathMove.h`), both flagged. `ZombieSpecials` (the punch flagged, the other three with `#pragma` inside) and `ZombieHitReactions` (pragmas only) compile to the same assembly merged.

Gates: full build in `engine/build-w4b`: 0 errors, 0 new warnings; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Behaviours/Zombies/` against the snapshot before the merge (23 objects, 280 functions before; 8, 248 after): 37 CHANGED, 12 DISAPPEARED, 9 APPEARED by name, judged with `cleanup_asm_compare.py --merged-from` on the merged sources: every function equal except 6 (`BehaviourScriptedMove::enter`, `exit` and `configure` have `BehaviourMoveAndPlay`'s functions inlined, `BehaviourDelayedAction::update` and the two `BehaviourGenericAction` functions have `BehaviourPlayAction`'s inlined: same unit now, no float instruction differs; `BehaviourGrab::pair`: the vtable); the two objects outside the scope with another multiset (`ActorDamage.cpp`, `BunnyControllerStates.cpp`) compile to the same assembly. Comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 22,003 names, 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); format, the 41 tool tests, `debug_switches.py check`; text regress (`zombie_` 76 cases, `ladder`, `door_`): identical.

#### 4.1c, the readability rewrite (one commit, built and gated with the merge's gates)

The 15 files of `Rabbids/Behaviours/Zombies/` went from 4,645 to 5,802 lines (the file comments, the named constants and the blank lines; the register gained 300 `added:` rows (15 of them the enumerators of `BehaviourId`), 15 renames and one `removed:` row). By what the worklist asks for:

- **Slot ids**: `BehaviourId` (`Behaviour.h`) gained the 15 slots of the zombies' table that had no enumerator (`kBehaviourIdle`, `kBehaviourReaction`, `kBehaviourPrepareGrab`, `kBehaviourPreparePunch`, `kBehaviourWolfTrap`, `kBehaviourEat`, and `Slot04`, `Slot05`, `Slot0C`, `Slot1F`, `Generic06`, `Generic51`, `WolfTrap40`, `WolfTrap41`, `Revive`: the last group named by number or neighbour and marked `[I]`); the table in `Behaviour.cpp` and every `id()` of the zombies' files now name their slot (no hex literal is left in the table's ids, in `generic<>` and `prepare<>`, or in an `id()`). The 8 `[I]` families are one row of `docs/deviations.md`, T358.
- **Literals**: no line of the 15 files has a bare hex literal outside a `constexpr` definition (the grab's 40 generic-action ids, the phases of the grab and of the ladder and crouch grabs as private enums, the follower's 14 float immediates, the link types and crossing states, the hit reaction's bone hashes, weapon types, paf bits and armour bits, the specials' sound items and avoidance types).
- **Locals, parameters and the follower's members are words** (15 renames of `BehaviourPathMove`'s protected members: `cur_` is `currentPoint_`, `work_` is `submittedCommand_`...; nothing another file reads was renamed).
- **Three functions were cut at their seams** (`BehaviourHitReaction::enter`, 300 lines, 13 steps; `BehaviourPathMove::command`, 130, 6 steps; `BehaviourPathMove::follow`, 171, 7 steps), each step carrying its own `#pragma clang fp contract(off)` where the original's function had one. `BehaviourGrab::update` (216 lines) stays whole: its per-phase cut made the compiler inline `PlayerManager::held`, `changed` and `grabInventory` and so their out-of-line copies vanished from the unit (the brief calls any vanished function a failure); it keeps the phases as a named `switch` with paragraphs and a comment saying why.
- **Two nested ternaries stay** (the bite's action choice in `ZombieGrabs.cpp`; the ladder's tables keep their function-local names because a renamed local table changes the compiler's label for it): each says why in a comment.

Checks: every function of the 8 sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 28, 30, 31, 37, 48 and 9 functions equal, 0 differ, in `ZombiePursuit`, `ZombieActions`, `ZombieGrabs`, `ZombieEnvironmentGrabs`, `ZombieSpecials` and `ZombiePathMoveLinks`) except the cut functions and their steps (`ZombieHitReactions`: 41 equal, `enter` differs, 13 steps and the out-of-line copies of `CharacterVFX::boneStick` and two `std::vector<int>` helpers gone from the unit, none with float code; `ZombiePathMove`: 18 equal, `command` and `follow` differ, 13 steps; the float operations of the cut `command` are the same per mnemonic, `follow` has the same ones except two `fadd` forms the vectoriser turned into `faddp` and one `fccmp`, no fused instruction in the flagged unit). Text regress: `zombie` (83 cases), `ladder`, `door_`, `molotov`, `melee`, `finish`, `crossbow`: identical.

#### 4.1d, the merge commit: `Actor`, `ActorDamage`, `ActorDetector`, `Entity` (header), `ActionMaps`, `PuppetEffects`, `PuppetRagdoll`, `EnumManagers`, `Shape_Manager`

32 files (Entity, Puppet and Puppet/Outfits; 3,958 lines) became 11 (4 headers, 7 sources; 3,903 lines; the lines that went are repeated includes and three identical helpers: `validPlayers` of the detector's two sources, `enumValue` of the six enum managers (four copies went) and the second `kTable` of the shape manager: `removed:` rows in `docs/names.csv`). `Puppet`, `EntityManager`, `CharactersCyclingManager` and `EntityCommand` only keep their names. What the merge showed:

- **A case-only rename defeats the merge tool.** the old `actor`, `entity` (header) and `shape_manager` sources and their targets `Actor`, `Entity` and `Shape_Manager` are the same files to macOS: the tool wrote the target, then `git rm`ed the old name, which deleted the target. Those three groups were merged to a temporary name (`ActorMerged`, `EntityMerged`, `Shape_ManagerMerged`, by editing the map's rows) and renamed with `cleanup_move.py --move` after the old files were gone (it rewrites the CMake lists, the includes and the docs). A merge into a name that differs only in case from a source needs this: facelift-tools.md, "Wave 4 notes".
- **`Entity.h` holds `EntityHandle` first**: the old entity header included the handle's header, the merge removes that include, and the entity uses the handle.
- **The `-ffp-contract=off` groups** (`Actor`: `actor` flagged, the ground material not; `EnumManagers`: the list and object managers flagged, four not; `Shape_Manager`: the shape manager flagged, its channels not; `ActorDetector`: both flagged; `ActionMaps`, `ActorDamage`, `PuppetRagdoll`: pragmas only): the merged files take the flag and every old file compiled with its own options gives the same assembly (63, 50, 58, 19, 11, 19, 66 and 64 functions equal), so no pragma and no split was needed.

Gates: full build in `engine/build-w4b`: 0 errors, 0 new warnings; `cleanup_fingerprint.py compare --by-function` against the snapshot before the merge (`Rabbids/Entity/`: 11 objects, 273 functions before, 6 and 265 after; `Rabbids/Puppet/`: 20 objects, 486 functions before, 11 and 434 after), judged with `cleanup_asm_compare.py --merged-from` on the eight merged sources: every function equal except 10 (the `__MergedGlobals` offsets of the two action maps' `get` and their cold parts, four `Shape_Manager` functions whose switch table label carries a lambda's name now, `channelMapBuild` with its lambda made a function of its own, `ActorDetector::attackerLearn` with a callee inlined: no float instruction differs); the 23 gamecode objects outside the two scopes with another multiset (the users of `Entity.h`: the zombies' behaviours, `BunnyActor`, `BunnyPuppet`, the humans' generic actions, `Puppet.cpp`...) compile to the same assembly. Comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 22,301 names, 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); format, the 41 tool tests, `debug_switches.py check`.

#### 4.1d, the readability rewrite (one commit)

The 23 files of `Rabbids/Entity/` (`Actor`, `ActorDamage`, `ActorDetector`, `Entity`, `EntityCommand`, `EntityManager`), `Rabbids/Puppet/` (`ActionMaps`, `Puppet`, `PuppetEffects`, `PuppetRagdoll`) and `Rabbids/Puppet/Outfits/` (`CharactersCyclingManager`, `EnumManagers`, `Shape_Manager`) went from 7,717 to 8,788 lines; the register gained 233 `added:` rows, 4 renames and 2 `removed:` rows. `HumanPuppet`, `PuppetActions`, `SoftCol` and `Steering` of `Puppet/` are not in the worklist's table and were not rewritten (a later batch, or wave 6's cleanup). By what the worklist asks for:

- **Literals**: every hex literal outside a constant definition is named, except the DLL's own tables kept with header comments (the family-to-manager table of the cycling manager, the channel bones of the shape manager) and the `0xFFFF` default of the puppet's viewport mask (commented): the paf-type bits of the actor's damage, the detector's capacity bits and slot flags, the puppet's draw-mask bits and signal-list ids, the ragdoll's effector commands and stance rows, the water's materials and SFX ids, the shape manager's body parts and list types. Of these, 4.1d's `[I]` ones are added to `docs/deviations.md` T358.
- **Headers**: the hubs `Actor.h`, `Entity.h` and `Puppet.h` changed only in comments, parameter names and two constants (`Entity`'s `kEveryView`, `kEveryViewMask`; `Puppet::kPafImmuneSignalList`); `ActorDetector.h` and `Shape_Manager.h` gained private step declarations.
- **Two functions were cut**: `ActorDetector::perceptionUpdate` (129 lines, 8 steps) and `Shape_Manager::puppetSetup` (185, 7 steps). **`Puppet::waterUpdate` (139 lines) and `Puppet::signalsPlay` (162) stay whole**: both use protected members of `Puppet`, so a step would be a new member declared in `Puppet.h`, which five agents read at the same time and the worklist does not let a rewrite reshape; they have paragraphs and named constants (a first cut of the water's material chains made the compiler emit selects: reverted). A later step may add the two step declarations.
- Two things that changed the compiled code and were undone: a `value_or(kColorAbsent)` with a `const u32` lvalue instead of the literal changed a constructor's exception cleanup (`u32(kColorAbsent)` is a prvalue, as the literal was), and a local constant array renamed in `Actor`'s constructor changed the object's local symbol (`levelNames` stays `level`, with a comment).

Checks: every function of the 23 files, and of the 22 other gamecode objects whose multiset of function hashes changed (the users of the three hubs), has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`), except `perceptionUpdate` and its 8 steps (`ActorDetector`: 58 equal; the float instructions of the old function against the new function and its steps differ in three counts only, all inlining: one `fmul` merged, an inlined timer step's `fsub` and two `fcmp`; the unit is built with `-ffp-contract=off`, no fused instruction either way) and `puppetSetup` with its 7 steps (`Shape_Manager`: 64 equal; the three lambdas and the colour lambda `$_1` (`ucvtf` / `fdiv` of a byte over 255.0f, no contraction) are inlined into the steps, so their out-of-line copies are gone; `spawnDataOf` calls the unit's `enumValue` helper instead of a local lambda). Text regress after the 4.1d rewrite: the full text set (648 cases, `--texts -j 2`): all identical (`door_async_load` timed out twice in subset runs under `-j 2` load, in the merge's and the 4.1c rewrite's, and is identical alone and in the full run); the full render set (256 cases): all pass, 34 with a few differing pixels below the threshold of 300 (`zombie_stuck_reach` 269, `inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `minimap_pip_arrow` 260...), of which the two zombie cases give the same 269 and 137 pixels with the main checkout's build, which has none of these changes (the baselines are a little older than the main build, or the GPU is not bit-stable); `cleanup_output_contract.py check` over the full log set (texts and renders): 309 regexes matched, 0 drifted; `check_doc_paths.py` 11 (none new); format, 41 tool tests, `debug_switches.py check`.

#### 4.2a, the merge commit: `BaseEnemy_Puppet`, `ZombieNavigation`, `EnemyManager`, `InterestManager`, `BunnyActor`, `BunnyActorDamage`, `BunnyActorSpecials`, `BunnyActorLoot`

31 files of `Rabbids/Bunnies/` and `Rabbids/Bunnies/BunnyActor/` (4,524 lines; `BaseEnemy_Puppet.h`, `EnemyManager.h` and `BunnyActor.h` only keep their names) became 10 (4 headers and sources of the merged pairs and 6 sources; 4,410 lines; the lines that went are repeated includes). What the merge showed:

- **The merge tool did not know a file that opens with its comment and then its includes** (all of `BunnyActor/`'s satellites do): it kept those parts verbatim, with their includes in the middle of the merged file and an include of a header that the target does not have. `tools/cleanup_merge.py` now takes the comments and `#pragma` lines among the includes as the part's leading comments, and writes the target's own header include only when that header exists or is itself a target of the run. It also loses the old file names in the "Folded together" comment (its path rewrite renames them): the lists were restored by hand from the map.
- **One name clash the tool did not list**: `kNeck` in `BaseEnemy_Puppet.cpp` (`i32` for the follow mode in the first part, `u32` for the look-at's joint in the second): the second is `kNeckBone` (same value, nothing else changes).
- **`-ffp-contract=off`**: `base_enemy_puppet`, `base_enemy_puppet_look_at`, `compass_rose` and `obstacle_avoidance` were all on the list (the merged files stay on it). `EnemyManager` (the methods' file was not), `InterestManager` (`interest_point`) and `BunnyActor` (burn, decay, difficulty, push, sound, stuck) mix. Every old file compiled with its own options gives the merged file's assembly except in one function: `BunnyActor::smellSoundUpdate` (the old sound file was unflagged: its sum of squares was fused, in the flagged unit it was a multiply and an add), whose function is wrapped in `#pragma clang fp contract(on)` ... `contract(off)`; the old file-level `#pragma clang fp contract(off)` of `bunny_actor_push` (last part), `jammer`, `screamer`, `spitter` (parts 3 to 5 of `BunnyActorSpecials`) and `virucide` (first of `BunnyActorLoot`) reach only parts that have no fusable operation. The satellites' `BunnyActor::body()` is inlined now that it is in the same unit (the other assembly differences of `BunnyActor`, no float instruction).

Gates: full build in `engine/build-w4c`: 0 errors, 0 new warnings; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Bunnies/` against the snapshot before the merge (57 objects, 1,477 functions before; 38, 1,449 after): 137 CHANGED, 8 DISAPPEARED, 13 APPEARED by name (the `std::vector` length-error helpers and the two `std::function` helpers of the virucide callback, the callee-order artefact), judged with `cleanup_asm_compare.py --merged-from` on the eight merged sources: every function equal except the ones that differ only by an inlined `body()` or by the addressing of a global of the same unit (`GOTPAGE` against `PAGE`: `BaseEnemy_Puppet` constructor, five `EnemyManager` natives, three `InterestManager` functions), no float instruction different (`BunnyActorSpecials` `evolvedSet`/`superZombieSet` have an inlined health step: a `fsub`, a `fadd` and compares); the seven objects outside the scope with another multiset (`ZombieSpecials`, `ai_interactive_object_callback_use`, `sondra`, `ZombieInspection`, `Library`, `PlayerTestSupport`, `ZombieTestSupport`) compile to the same assembly. Comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 22,527 names, 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); format, the 41 tool tests, `debug_switches.py check`.

#### 4.2a, the readability rewrite (one commit)

The 13 files of 4.2a (`BaseEnemy_Puppet`, `ZombieNavigation`, `EnemyManager`, `InterestManager`, `BunnyActor` with its header, `BunnyActorDamage`, `BunnyActorSpecials`, `BunnyActorLoot`; headers and sources) went from 5,609 to 6,405 lines (five agents, one per about 1,000 lines); the register gained 241 rows (`added:` rows for the constants, steps and one private header constant, `kNeck` to `kSoundFollowBone` and `kZde` to `kZdeClass` as renames). By what the worklist asks for:

- **Literals**: every hex literal outside a constant definition is named (the actor's perception capacity bits, puppet categories, turn generics and push filters; the damage's paf types, weapon types, generic-action ids and sound items; the loot's link types, serum generics and crawl-drop actions; the specials' body categories, bone hashes and paf bits; the puppet's look-at weights and lying-pose rows; the managers' sound parameters, switches and debug-text layout; the navigation's compass generics and avoidance ray parameters), except the DLL's own tables (the pathfinding link-type list of `linkTypesSet`, the weapon-type `case` tables of the hit sound). The `[I]` ones (names by use, the lying-pose rows, the link-type families, the generic ids of the hit reactions) are in `docs/deviations.md` T358. `BunnyActor.h` gained one public constant (`kDeathGenericAction`).
- **One function was cut**: `BunnyActor::hitAction` (145 lines, in the unflagged `BunnyActorDamage.cpp`) into three file-local steps and a switch helper (`hitGenericOfLiveZombie`, `pushGeneric`, `hitSound`, `attackerWeaponSwitch`: no private member is touched by them; the decapitation release stays in the function). The assembly compare lists only that function as different (integer instructions only: no float mnemonic differs; the compiler inlines the steps and the helper) and `attackerWeaponSwitch` as new. `BunnyActor::tuningTake` (128 lines, in the flagged `BunnyActor.cpp`) was tried in three steps and left whole: the compare said the same, but `cleanup_tucheck` listed twenty callee-order artefacts. `specialsTake` (118), `reset` (104), `managerUpdate` (114) and the constructor stay whole with paragraphs.
- **What the compiler refused** (undone): in `EnemyManager` the easing clamp's if chain and the named distance in `actorsWithin` (other instructions), in `InterestManager::select` a named timer local (the zombie pointer was stored in another order), `push_back` of a named constant in `linkTypesSet` (it takes the constant's address: `u32(kLinkTypeLadder10)` keeps the literal's shape).
- **Comments**: the generated file comments are real ones with a `Was:` line; the comment-preservation check lost 7 hex tokens that were written at several places and are now one named constant each (`comment-preservation-allow.txt`) and one docref that a trailing period had changed.

Checks: every function of the eight sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 49, 19, 57, 63, 120, 83, 40 and 37 functions equal) except `hitAction` (above); the two objects outside the scope with another multiset (`ai_interactive_object_callback_use`, `PlayerTestSupport`) compile to the same assembly. Text regress: see the end of the 4.2b entry.

#### 4.2b, the merge commit: `BunnyController`, `BunnyPuppet`, `BunnyPuppetSpecials`, `BunnyPuppetActions`, `AI_Horde`, `EnemyInWave`, `AI_Spawner_Template`, `PlayerZombieSpawner`, `Section_LD`

36 files of `Rabbids/Bunnies/BunnyController/`, `BunnyPuppet/`, `Horde/` and `Spawning/` (4,278 lines; `BunnyControllerStates.cpp` and the headers `BunnyController.h`, `BunnyPuppet.h`, `EnemyInWave.h`, `Section_LD.h` only keep their names) became 12 (4,169 lines: 9 sources and the 3 merged headers `AI_Horde.h`, `AI_Spawner_Template.h`, `PlayerZombieSpawner.h`; the lines that went are repeated includes and three identical helpers: `living` of the controller's scream and teleport, `kPointBusy` of the horde's filter and spawn, `trace` of the section's two files: `removed:` rows in `docs/names.csv`). What the merge showed:

- **Case-only targets** (`AI_Horde` header and source, the `AI_Spawner_Template` and `Section_LD` sources: the old `ai_horde`, `ai_spawner_template` and `section_ld` are the same files to macOS) were merged to a temporary name (the map's rows edited: `AI_HordeMerged`, `AI_Spawner_TemplateMerged`, `Section_LD_Merged`) and renamed with `cleanup_move.py --apply --move` (one call per file; the tool needs the file in the index and the destination free). The two sources lost their own-header include to the name change: put back by hand as the first line.
- **Headers need their types in order**: `AI_Horde.h` puts `Wave` before the horde that holds a `std::vector<Wave>`, `AI_Spawner_Template.h` puts `ZombiTunning` before the spawner that uses it (the tool keeps the order of the map; 4.1d's rule).
- **One more clash the tool listed and one it did not**: the director's and the horde's `g_methods` tables (different: the director's is `g_directorMethods` now); the three identical helpers above (one copy stays, a pointer comment in the other place keeps the `vt+0xAC, +0x1B4` citation).
- **`-ffp-contract=off`** (`bunny_controller`, `bunny_puppet`, `enemy_in_wave_spawn`, `ai_spawner_template` and `BunnyControllerStates` were on the list; their satellites were not): every old file compiled with its own options gives the merged assembly except where an unflagged part had fused arithmetic. `BunnyController::stuck*` (the old stuck file) and `EnemyInWave`'s filter are wrapped in `#pragma clang fp contract(on)` ... `contract(off)` (the assembly is the same again). **`BunnyPuppet` is two files**: `BunnyPuppetEffects`' `effectSpawnSignal` inlines `rotateLocalZ` (`Rabbids/Math`, a header inline function), whose fused instructions a pragma further down cannot restore in a flagged unit (facelift-tools.md "Wave 4 notes" 8): `BunnyPuppet` (the flagged core, `bunny_puppet`) and `BunnyPuppetSpecials` (the super zombie's map, the effect signals, the stuck, jammer and helmet parts: unflagged, the old pragmas inside), each equal to its old files.

Gates: full build in `engine/build-w4c`: 0 errors, 0 new warnings; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Bunnies/` against the snapshot before the merge (38 objects, 1,450 functions before; 18, 1,390 after): judged with `cleanup_asm_compare.py --merged-from` on the nine sources (`BunnyController` 510 equal and 15 differing, `BunnyPuppet` 52 and `BunnyPuppetSpecials` 21 equal, `BunnyPuppetActions` 10, `AI_Horde` 48 and 10, `EnemyInWave` 31 and 2, `AI_Spawner_Template` 51 and 23, `PlayerZombieSpawner` 45, `Section_LD` 40 and 1): the differing ones are the unit's own callees inlined and the lambda names of `BunnyController::init` renumbered (`$_N`), with no differing float mnemonic except an `fcmp` or two that an inlined status test brings; the six objects outside the scope and the unmerged zombie sources compile to the same assembly. Comment preservation: nothing lost (the `0x20000000` of the deduplicated `kPointBusy` is in `comment-preservation-allow.txt`); names `validate` 0 errors, census 22,810 names, 0 absent, 0 unexpected (3 `removed:` rows); `check_doc_paths.py` 11 (none new); format, the 42 tool tests, `debug_switches.py check`.

#### 4.2b, the readability rewrite (one commit)

The 20 files of 4.2b (`BunnyController`, `BunnyControllerStates`, `BunnyPuppet`, `BunnyPuppetSpecials`, `BunnyPuppetActions`, `AI_Horde`, `EnemyInWave`, `AI_Spawner_Template`, `PlayerZombieSpawner`, `Section_LD`; sources and headers) went from 6,067 to 7,013 lines (six agents; `BunnyControllerStates` is 1,392 lines now, below the 1,500 at which the worklist cuts a file by sub-topic, above the soft cap: its states are one function each, a later cut could put the combat states (engage, back off, prepare punch and grab) in a file of their own); the register gained 261 rows (`added:` rows, five renames, two `removed:` rows). By what the worklist asks for:

- **State machine**: the controller's states and events have names (`kStateStuck`, `kEventGoTo`..., the numbering of the DLL in each comment, in `BunnyController.cpp` for the transition table and in `BunnyControllerStates.cpp` for the dispatch sites: the two files each hold their block, a later step can move it into the header), the behaviour ids are the `BehaviourId` enumerators, the generic actions, stimulus masks, categories and timers are named.
- **Literals**: no bare hex literal outside a constant or the DLL's tables (the replacement tables of the super and jammer maps, the stuck maps' action lists, the horde's method tables, each with a header row of names). The `[I]` names are in `docs/deviations.md` T358.
- **One function was cut**: `BunnyController::engageDecide` (182 lines in the flagged `BunnyControllerStates.cpp`) into three file-local steps (`facingCosine`, `attackLineClear`, `punchChosen`); the assembly compare lists only `engageDecide` as different (the compiler vectorises some pairs of float operations of the long function: `fmul`/`faddp`/`fabd` for scalar `fmul`/`fadd`/`fabs`+`fsub`: the same operations in the same order; no fused instruction either way in the `-ffp-contract=off` unit) and the two helpers as new; no function disappeared (no header inline function vanished). `antiPenetration` (147 lines, a pragma inside it) and the others stay whole. One helper the compiler refused was undone (`avoidLimits` of the prepare states).
- **Comments**: file comments with `Was:` lines, parameter names in the headers (no member renamed), `docs/` references kept; the comment check lost 8 hex tokens that are now existing named constants (`comment-preservation-allow.txt`).

Checks: every function of the ten sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 525, 59, 52, 18, 10, 58, 33, 74, 45 and 41 functions equal) except `engageDecide` (above), the three stuck maps of `BunnyPuppetSpecials` (the local action arrays have names now: only the label of a constant differs) and one `std::make_unique<BehaviourGenericAction>` instance (the argument is a `BehaviourId` enumerator now: the instance has another name).

#### 4.2, the folder is `Rabbids/Bunnies` (a decision of the user, 2026-11-17)

The gamecode folder `Zombies` became `Rabbids/Bunnies/` in one commit after 4.2b ("bunny" is the game's own word for the enemy classes: `BunnyActor`, `BunnyController`, `BunnyPuppet`; the DLL's folder was `bunny`). 31 files moved (`cleanup_move.py --moves-file ... --folders --docs rewrite --comments rewrite`: 475 edits in 124 files, 204 `#include` lines, the CMake lists, the READMEs, the docs, `docs/names.csv` and the map); the move also rewrote the 4.2 entries above, which therefore say `Rabbids/Bunnies` for the folder that was called `Zombies` when they were made. **Not renamed**: `Rabbids/Behaviours/Zombies/` and every `Zombie*` file or class (the game says "zombie" there: `ZombieBehaviourTable`, `ZombiePathMove`, `ZombiTunning`). The namespace stays `Rabbids`.

#### 4.3a, the merge commit: `GPE_TorchLight`, `HumanPuppetFPS`, `HumanPuppetFPSArms`, `HumanPuppetFPSMotion`, `HumanPuppetThird`, `PlayableActor`, `PlayableActorHealth` (and `PlayableActorState`)

27 files of `Rabbids/Player/` (5,211 lines; `Inventory` and `PadRumble` only keep their names) became 10 (5,131 lines; the lines that went are repeated includes): the torch's header and source got their final names, the five first-person sources and the three third-person sources became their cores and satellites, and the actor's five core and six health sources became two sources. The class header (`playable_actor`) is `PlayableActor.h` now (a rename by `cleanup_move.py --move`; the 153 files that include it were rewritten), and its three plain records (`MoveTweakData`, `RotationTweakData`, `ControlInput`) are `PlayableActorState.h` (the table's "split into parts"). The nested records of the class (`SpoolableAction`, `GrabBiteParams`, `Shake`, `HitIndicator`, `FlashLightUser`) stay in the class: they are private and a hoisted copy would rename them for every user; the class header is 1,190 lines after the split (documented giant, one class). What the merge showed:

- **`-ffp-contract=off`** (CMake's list names `human_puppet_fps_footsteps`, `idle_variations`, `crouch`, `recoil`, `arms`, `playable_actor_breath`, `blood`, `hit_indicators`, `shakes`; the tool's mixed-flag report was wrong for two groups, so the compile database and the assembly compare decided): `HumanPuppetFPSMotion` (all four flagged) and the torch, the third-person and the first-person core compile to the same assembly as their old files. **`human_puppet_fps_hand_ik` went into `HumanPuppetFPS` and not into `HumanPuppetFPSArms`** (the map had it with the arms): it was unflagged, `Arms` is flagged, and its `armSolve` and `mulRows` (a header inline function) lost their fused instructions in the flagged unit (1,955 differing lines in `armSolve`); in the unflagged core it is equal again. In `PlayableActor` (only the breath flagged) `updateRunningZoom`'s fused sum is wrapped in `#pragma clang fp contract(on)` ... `contract(off)`, in `PlayableActorHealth` (blood, hit indicators and shakes flagged, health, spit and water not) the same for `ladderGrabFallDamage`; the `PlayableActor::update` and `pafReceive` differences that remain are inlinings of unit-local callees (the float mnemonics of the differing lines: one `fcmp` each way in `handIk`; `+fsub`, `+fmaxnm`, `+fcmp` in `update`; `-fmov` in `pafReceive`; no fused instruction).
- **The register**: the census check is clean without a `removed:` row (no helper was duplicated).

Gates: full build in `engine/build-w4d` (the first one was the full 1,325-object build): 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Player/` against the snapshot before the merge (53 objects, 1,073 functions before; 35, 1,054 after): 83 CHANGED, 3 DISAPPEARED, 17 APPEARED by name (callee-order artefacts of the merged callers and the `std::vector` length-error helpers), judged with `cleanup_asm_compare.py --merged-from` on the seven merged sources: every function equal except `HumanPuppetFPS::init` and `HumanPuppetThird::init` (a global addressed `PAGE` instead of `GOTPAGE`, now in the same unit), `Puppet::footstepPlay` (the label number of a switch table), `HumanPuppetFPS::handIk` (the unit's `armSolve` inlined: one `fcmp`), `PlayableActor::update` and `pafReceive` (above); the 20 objects outside the scope with another multiset (the users of `PlayableActor.h`, the 6 generated or unrelated ones among them) compile to the same assembly. Comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 23,082 names, 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); format, the 42 tool tests, `debug_switches.py check`; text regress: `player_` (the whole family), `backpack`, `inventory`, `rumble`, `torch`, `hud`, `blood`, `hand_ik`, `fall`, `spit`, `breath`, `landing`, `footsteps`, `idle_variation`, `crouch`, `recoil`, `heartbeat`, `water_player`, `stamina`: identical.

#### 4.3a, the readability rewrite (one commit)

The 16 files of 4.3a (`GPE_TorchLight`, `Inventory`, `PadRumble`, `HumanPuppetFPS` with its header, `HumanPuppetFPSArms`, `HumanPuppetFPSMotion`, `HumanPuppetThird` with its header, `PlayableActor` with its header and `PlayableActorState.h`, `PlayableActorHealth`; headers and sources) went from 6,647 to 7,678 lines (seven agents, one per about 1,000 lines; the header of the actor alone went to a seventh); the register gained 257 `added:` rows (constants, six steps of `ik`). By what the worklist asks for:

- **Literals**: the player's literals are named: the pad rumble's modes and scale, the inventory's item-type ranges (`kWeaponTypeCount`, the ammunition types, the Prepper Pad items), the torch's two effect templates, the first-person puppet's hand-IK exclusion list (the weapon types), custom flags, step types, the player's PC_Gen_Sfx items and bone hashes, the recoil's generator constants, the third-person puppet's FX components and parameters, the actor's log codes, stamina kinds and bands, the paf types, shake ids and death-action ids of the health file. The `[I]` ones (a name by use) are in `docs/deviations.md` T358.
- **One function was cut**: `HumanPuppetFPS::ik` (219 lines, unflagged `HumanPuppetFPS.cpp`) into six private steps (`ikViewBlend`, `ikHips`, `ikRunRoll`, `ikArmsOffsets`, `ikViewPitch`, `ikDeepWaterShoulders`: private members declared in `HumanPuppetFPS.h`, since they read the puppet's state). The assembly compare lists only `ik` as different and the six steps as new; no function disappeared (`mulRows`, `inverseRows` and `matrixSlerp` calls are unchanged); the float mnemonics of the old `ik` against the new `ik` and the steps: `fmadd` 277 and 277, `fmul` 34 and 34, `fsub` 13 and 13, the vector forms equal; the rest (`fcmp`, `fcsel`, `fmov`, `fdiv`) differ by one inlined copy of `ikViewBlend` (a branch became a select), none is arithmetic. The constructor of `PlayableActor` (182 lines) stays whole (a field read and its order must not move); the other long functions are below the bar or have no seam.
- **What the compiler refused** (undone): a nested ternary of `handIk`'s attach choice as an if chain, an early return in `ikArmsOffsets`, a named `bool` in `HumanPuppetThird::fxRainPhase`, a hoisted `first` in `pafReceive` (`unique_ptr` destructor inlined differently). In the header of the actor the multi-line chained assignment of `crouchAreaSet` / `Clear` stays one line (the name census reads a statement that begins `name_ =` as a new member).
- **Headers**: `HumanPuppetFPS.h` (a hub) gained the six private step declarations and one constant (`kLootAction`); `PlayableActor.h` only constants (`kHitGenericAction`, the slot counts of its arrays...), parameter names and paragraphs; `Inventory.h`, `PadRumble.h`, `HumanPuppetThird.h` comments, parameter names and a constant each. No member or type another file uses was renamed.
- **Comments**: file comments with `Was:` lines; the comment check lost 8 hex tokens that are now one constant each (`comment-preservation-allow.txt`).

Checks: every function of the eleven sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 21, 52, 22, 82, 12, 31, 79, 69, 51 functions equal) except `ik` (above) and the constructor of `PlayableActor` (eight lines: the labels of two renamed local tables, `prefix` and `suffix`); the objects outside the scope that include the changed headers compile to the same assembly (`cleanup_tucheck.py`: `IDENTICAL`).

#### 4.3b, the merge commit: `PlayableActorWeapons`, `PlayableActorSenses`, `PlayableActorFlashLight`, `PlayableActorHud`, `PlayableActorInventory`, `PlayableActorPuppets`, `PlayerManager` (+State header), `PlayerManagerLists`, `PlayerManagerInput`, `PlayerManagerMiniMap`

22 sources of `Rabbids/Player/PlayableActor/` and `Rabbids/Player/PlayerManager/` (6,905 lines with the manager's header) became 12 (6,893 lines; the lines that went are repeated includes). The manager's header (the old `player_manager` header, now `PlayerManager.h`, a hub of 207 files) was renamed with `cleanup_move.py --move` and its top-level records (the key table's `action` ids, `Options` and `Player` with its nested `SeenItem` and `WeaponState`: 170 lines) are `PlayerManagerState.h`; the manager's own nested records (`Survivor`, `Identity`, `MinimapEntry`, `Touch`... : private, used through the class) stay in the class, and the header is 821 lines. `PlayerManagerInput` is 1,126 lines (the keys', the pad's and the touch's reading: one topic, under the hard cap; the rewrite decides whether it is cut). What the merge showed:

- **The map's State rows are plain files** (`verify files` reads `git ls-files` and only the first row of an old path): `PlayableActorState.h` and `PlayerManagerState.h` have a row of their own (old path = new path, "new in wave 4"), as the wave-3 files have; the two `split` rows of the generator are gone. 4.3a's rewrite commit also held a stray scratch file of one agent (`HumanPuppetFPSMotion.cpp.tok`, a token dump): removed here.
- **`-ffp-contract=off`**: `PlayableActorSenses` (both flagged), `PlayableActorFlashLight` (the one) and the other unflagged files compile to the same assembly as their old files. `PlayableActorPuppets` mixes (the landing and the stimuli flagged, the puppets and the reset not): every function equal except three whose switch-table label number changed (`serializerMask`, `reset`, `lookSet`), no fusable operation in the unflagged half, so no pragma and no split was needed. `PlayerManager`, `PlayerManagerLists` and `PlayerManagerInput` are unflagged (the pragma inside the manager's source stays).

Gates: full build in `engine/build-w4d` (221 objects: the manager's header is a hub): 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Player/` against the snapshot after 4.3a (35 objects, 1,060 functions before; 23, 1,053 after), judged with `cleanup_asm_compare.py --merged-from` on the ten merged sources: every function equal except the three label-only functions of `PlayableActorPuppets`, `PlayerManager::createPlayer`, `Player::weaponProgressionRestore` and `Player::itemSeen` (the unit's own callees inlined: integer instructions only), and `PlayerManager::controllerRenew` and `padGroup` (an inlined callee, a switch-table label): no float mnemonic differs in any; the 60 objects outside the scope with another multiset (the users of `PlayerManager.h`: the save manager, the GamePad applications, the minimap, the HUD...) compile to the same assembly. Comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 23,357 names, 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); format, `debug_switches.py check`; text regress: `player_`, `backpack`, `inventory`, `hud`, `rumble`, `torch`, `minimap`, `pad_`, `mouse`, `reload`, `drop`, `weapon`, `cinematic`, `survivor`, `camera`, `drc`, `options`, `keys`, `touch`, `save_weapons`, `mounted`: identical.

#### 4.3b, the readability rewrite (one commit)

The 12 files of 4.3b (`PlayableActorWeapons`, `PlayableActorSenses`, `PlayableActorFlashLight`, `PlayableActorHud`, `PlayableActorInventory`, `PlayableActorPuppets`, `PlayerManager` with its header, `PlayerManagerState.h`, `PlayerManagerLists`, `PlayerManagerInput`, `PlayerManagerMiniMap`; `PlayableActor.h` was done with 4.3a) went from 6,893 to 8,301 lines (seven agents; the register gained 454 `added:` rows and 4 `removed:` rows: file-local helpers renamed or folded: `event`, `hud`, `lowerAction`, a local `kOn`). By what the worklist asks for:

- **Literals**: every hex literal outside a constant is named: the weapons' action ids, weapon types, refire ratios and drop-ray masks; the torch's switch modes and sounds; the senses' template types and stick constants; the HUD's element flags, ammunition icons and notice kinds; the reload's shotgun stage actions; the puppets' kinds, blood channels and stimuli; the manager's action groups, key slots, template ids and modifier types; the input's key table (a header row), the pad masks (an `XboxGroup` enum for the 28 groups) and the touch flags (composed from named bits and checked against the original literals by `static_assert`s); `PlayerManager.h` (a hub) gained public class constants (`kMenuActionBase`, `kGroup2ActionBase`, `kGroupActionCount`, `kPadGroupCount`, `kDpadRightMask`...) and its multi-declarator members were split one per line. The `[I]` ones are in `docs/deviations.md` T358.
- **Three functions were cut**: `PlayableActor::hudUpdate` (135 lines, unflagged: `weaponLevelNotice` and `healthBarStep` as file-local steps, the battery and ammunition gauges stay inline since they call private members; the one differing function, with the same float mnemonics and one register renamed), `PlayerManager::readPadActions` (151: `padGroupDown`, `applyGroupToActions`) and `PlayerManager::pointerUpdate` (157: `trackPress`, `releasePointer`, `doubleTapWindow`, `pointerAllowed`, `displayPointer`; the float operations tally equal: `fmadd` 2 and 2, `fmul` 2 and 2, `fsub` 3 and 3, `fsqrt` 1 and 1). **`PlayableActor::moveInput` (158) and `flashLightUpdate` (203) stay whole**: both live in `-ffp-contract=off` units and every cut changed the compiled arithmetic (nine steps of `moveInput`: `fmul` 39 to 43, `fadd` 12 to 13; the matrix placement of the torch: `bl` 4 to 6 as the compiler stopped inlining the matrix helpers; a beam-lights step made a branch a float select); `setupPuppets` (151) needs private members and stays whole, as do `reset`, `PlayerManager::createPlayer` and the constructor of 4.3a. A cut of `PlayerManagerInput.cpp` into keys, pad and touch (about 400, 550 and 520 lines) is the plan if it passes 1,500; it is 1,476 lines now.
- **What the compiler refused** (undone): an `isWeaponType` helper (five functions of the lists file), a named bool in `throwableFinished` and in `weatherWeaponApply`, an if chain for `puppetTemplate`, `puppetOfContext` and `readActions`' held test (107 differing lines for the first), a `PointerButton` struct in `pointerUpdate` (it inlined the lambda: a function "only before").
- **Comments**: file comments with `Was:` lines; the comment check lost 3 hex tokens that are now composed or named constants (`comment-preservation-allow.txt`).

Checks: every function of the ten sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 35, 19, 23, 25, 26, 93, 33, 39 functions equal, and 47 and 10 with the cut functions) except `hudUpdate`, `readPadActions` and `pointerUpdate` (above) and the renamed file-local `event` of the HUD file (`sendHudEvent`: listed as only before and only after); the 17 objects outside the scope that include the changed headers compile to the same assembly.

#### 4.9a, the merge commit: `Music`, `SoundPlayers`, `Library`, `MsvcRuntime`, `Vector`, `InverseKinematics`, `Reflection`

23 files of `Rabbids/Audio/`, `Library/`, `Math/` and `Reflection/` (1,457 lines; `SoundManager`, `StateMachine`, `Matrix` and the sources `Library.cpp` and `Reflection.cpp` only keep their names) became 8 (1,343 lines; the lines that went are repeated includes): the music manager and player are `Music`, the five sound helpers `SoundPlayers`, the class registration and the engine interfaces `Library.h`, local time, the MSVC algorithm and the random generator `MsvcRuntime`, the curves live in `Vector.h`, the arm's and the chain's IK are `InverseKinematics.h`, and `Tuning` is part of `Reflection.h`. The merge rewrote 381 `#include` lines (the four hubs: `Library` 379 files, `Reflection` 148, `MsvcRuntime` 68, `Vector` 58); the files of `Math` and `Reflection` are headers only (a header merge changes what each includer compiles, not a function of its own). What the merge showed: nothing needed a pragma or a split (every merged `.cpp` is unflagged; `SoundManager` stays on its own); no name clashed (the census check has no `removed:` row), and the merged `Reflection.h` kept its old shape because the tool did not know it (one block of includes; the two parts are in the order of the map).

Gates: full build in `engine/build-w4d` (423 objects: the four hubs): 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Audio/` (and `Library/`, `Math/`, `Reflection/`: 12 objects, 409 functions before and after): 15 CHANGED, 2 DISAPPEARED, 2 APPEARED by name, judged with `cleanup_asm_compare.py --merged-from` on `Music.cpp`, `SoundPlayers.cpp` and `MsvcRuntime.cpp`: every function equal except `MusicPlayer::update`, `SoundAction::update`, `init` and `stopCallback` (the unit's own callees inlined and a lambda of `SoundAction::update` out of line: the float mnemonics of the differing lines are balanced, `fmov` and `fcvtzs` one each way, none fused); `Library.cpp`, `Reflection.cpp`, `SoundManager.cpp` and `StateMachine.cpp` (their include lines changed) compile to the same assembly, and so do the 14 objects outside the scope with another multiset (the includers of the merged headers). Comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 23,807 names, 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); format, `debug_switches.py check`; text regress (`sound`, `music`, `library`, `registration`, `tower`, `player_`, `zombie_`): identical.

#### 4.9a, the readability rewrite (one commit)

The 17 files of 4.9a (`Music`, `SoundPlayers`, `SoundManager`, `Library` with its header, `MsvcRuntime`, `StateMachine`, `Vector`, `InverseKinematics`, `Matrix`, `Reflection`; headers and sources) went from 3,765 to 4,443 lines (four agents); the register gained 129 `added:` rows and one `removed:` row (the file-local `kSounds` of the sound action, now `kSoundSignalList`). By what the worklist asks for:

- **Literals**: the music's log kinds and states, the sound players' component classes, signal flag bits (in, out, cut: from the table's note on `ACT_CurSignalFlagsGet`) and the 4 player slots, the sound manager's reverb ids, area uids, pair items and weapon types, the MSVC runtime's table and sort limits, the library's two log codes and the AI modifier type, the reflection reader's node layout, container bits, node types, UTF-16 and UTF-8 limits and log codes; the math headers' constants are function-local (`kPi`, `kHalfPi`, the slerp epsilons, `kGimbalLock`). `[I]`: the three melee weapon types of the impact sounds (T358). `Library.cpp`'s registration list has group heading comments; the order of every call is unchanged (the stripped text equals the old one).
- **No function was cut and no member renamed.** The math headers were the risk of the batch (inline functions that other units compile, some built with `-ffp-contract=off`): they keep every expression shape (`mulRows`, `inverseRows`, `matrixSlerp`, `quatFromMatrix`, `rotationAbout` and the IK solver), and all 98 `.cpp` files outside the folders that include one of the three headers were checked with `cleanup_tucheck.py` (`IDENTICAL`) and 12 of them (the flagged and unflagged users: the actions, the torch, the finishing blow, the first-person puppet, the bunny puppet, the path follower, the third-person camera, posture, Sondra's aim, the third-person IK, the aiming helper, the arms) with the assembly compare (equal, and the `quatFromMatrix`, `matrixSlerp`, `vecSlerp` and `chainSolve` copies equal where they are emitted).
- **What the compiler refused** (undone): the nested ternary of `vecSlerp`'s length clamp as a lambda (34 differing lines, only the schedule: kept with a comment).
- **Comments**: file comments with `Was:` lines (the generated list in `Reflection.h` with its `Tuning` entry replaced; the empty `namespace Rabbids {}` stub the fold left is gone).

Checks: every function of the three merged sources and of the six unmerged ones has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 38, 49, 31, 163, 2, 29, 84 functions equal, 0 differ), and the objects that include the changed headers compile to the same instructions (`cleanup_tucheck.py`: `IDENTICAL`).

#### 4.3 and 4.9a, the full regress at the end of the three batches

The full text set (648 cases, `ZD_BIN=engine/build-w4d tools/regress.sh --texts -j 2`, isolated save and config folders): all identical (`door_async_load` included); the full render set (256 cases): all pass, 20 with a few differing pixels below the threshold of 300 (the same known ones as after 4.1d: `inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `minimap_pip_arrow` 260, `scanner_mask` 220, `safehouse_navmesh` 227, `zombie_hair_band` 137...); `cleanup_output_contract.py check` over the full log set: 309 regexes matched, 0 drifted; `check_doc_paths.py` 11 (none new); format, 42 tool tests, `debug_switches.py check`. Totals of the three batches: 4.3a 27 files (5,211 lines) to 10 (5,131) and 16 files rewritten (6,647 to 7,678); 4.3b 22 sources (6,905) to 12 files (6,893) and 12 files rewritten (6,893 to 8,301); 4.9a 23 files (1,457) to 8 (1,343) and 17 files rewritten (3,765 to 4,443).

#### 4.4a, the merge commit: `AimingHelper`, `DamageInfo`, `WeaponUpgrades`, `Weapon_Puppet` (+ `WeaponPuppetCartridges`), `Effect_Base`, `Effect_Explosion`, `ProjectileKinds`, `WeaponEntityHolder`, `Weapon_Entity_HandToHand`, `WeaponEntityShots`

44 files of `Rabbids/Weapons/` (headers and sources; 6,012 lines) became 18 (5,894 lines; the lines that went are repeated includes and one identical alias, `using P = WeaponPerkForUpdagrade;`, kept once in `WeaponUpgrades.cpp`). `Weapon_Entity.cpp` and `Weapon_Entity_Disposable.cpp` are case-only renames of the class's whole source (`cleanup_move.py --move --via-temp`); the reload pair (`WeaponEntityReload`) belongs to 4.4b. What the merge showed:

- **Case-only targets** (`Weapon_Puppet`, `Effect_Base` header and source, `Effect_Explosion`): merged under a temporary name (`...Merged`, by editing the map's rows) and renamed with `cleanup_move.py --move`, as in 4.2b; the "Folded together" lists name the old files again (the merge tool writes the target's name for every part), and the own-header include was put back as the first line.
- **`Weapon_Puppet` is two files, not one.** `weapon_puppet_cartridges` was on CMake's `-ffp-contract=off` list, `weapon_puppet` and `weapon_puppet_idle` were not. In one unflagged file `Weapon_Puppet::cartridges` lost its fused arithmetic (41 `fmadd` fewer, 19 `fmul` more); in one flagged file `casingEject` and `muzzleFlash` gained unfused instructions, and a `#pragma clang fp contract(on)` in those two did not bring `casingEject` back (23 differing lines: it inlines header functions of `Rabbids/Math`). So `Weapon_Puppet` (the core and the idle effects, unflagged) and `WeaponPuppetCartridges` (the shotgun's shells, flagged) are each equal to their old files. A `contract(off)` pragma placed in front of the shells' part of one unflagged file did not help (438 differing lines with and without it: the arithmetic of `cartridges` is in the header functions `mulRows` and `inverseRows`, which a pragma after the includes does not reach). A pragma at namespace scope does work for the statements written after it (4.4b: `CharacterVfxSpecials.cpp`).
- **Header parts in dependency order**: `WeaponPerkForUpdagrade` comes before `WeaponStats` (which holds one) in `WeaponUpgrades.h`.
- **`AimingHelper` stays flagged** (all four of its sources were); the five functions that differ (`AimingHelper::init`, the destructors, `callbackBeforeDestroy`) have the unit's own callees inlined: no float mnemonic differs.

Gates: full build in `engine/build-w4e`: 0 errors, no new warning (the `missing field 'velocity' initializer` ones are the old ones); `cleanup_fingerprint.py compare --by-function --scope Rabbids/Weapons/` against the snapshot before the merge (32 objects, 994 functions before; 17, 931 after): 155 CHANGED, 12 DISAPPEARED, 7 APPEARED by name (the callee-order artefact and `std::vector` helpers), judged with `cleanup_asm_compare.py --merged-from` on the twelve merged and renamed sources: every function equal (40, 49, 114, 51, 28, 9, 62, 23, 49, 49, 6, 250 and 41 functions) except `AimingHelper` (five, integer code only), `Effect_BulletImpact::target` (`Effect_Base::effectsApply` inlined: `fadd` and one `fcmp` more, no fused instruction), `Effect_BulletImpact`'s constructor, `Effect_Zone`'s constructor and `Projectile_Arrow::impactEnter` (integer code only); the four objects outside the scope with another multiset (`PlayerInspection`, `PlayerControllerLook`, `app_inventory_keys`, `AppWorkbenchPerks`) and the unmerged `Projectile_SentFromHand`, `Projectile_Base`, `weapon_entity_reload`, `weapon_entity_special_reload` compile to the same assembly. Comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 23,935 names, 0 absent, 0 unexpected; `check_doc_paths.py` (11, none new); format, `debug_switches.py check`; text regress (`weapon`, `projectile`, `explosion`, `molotov`, `melee`, `crossbow`, `aim`, `pistol`, `shotgun`, `rifle`, `hunter`, `bullet`, `throw`, `bat_`, `trap`, `perk`, `workbench`, `damage`, `puppet`, `grenade`, `fire`, `shoot`, `snap`, `sight`, `ammo`): identical.

#### 4.4a, the readability rewrite (one commit)

The 23 files of 4.4a (`AimingHelper`, `DamageInfo`, `WeaponUpgrades`, `Weapon_Puppet` with its header, `WeaponPuppetCartridges`, `Effect_Base`, `Effect_Explosion`, `ProjectileKinds`, `Weapon_Entity` with its header, `WeaponEntityHolder`, `Weapon_Entity_Disposable`, `Weapon_Entity_HandToHand`, `WeaponEntityShots`; headers and sources) went from 7,035 to 7,957 lines (seven agents; the register gained 267 `added:` rows and 17 `removed:` rows: the file-local `kMask`, `kNames`, `add`, `sub`, `mul`, `len`, `row`, `dotOf` and the private members `a80_`, `factor_`, `matAnim_`, `timer_`, `timer234_`, `wait_`, `weaponType2_` renamed). By what the worklist asks for:

- **Locals, parameters and private members are words**; no decompiler name is left in these files. Members that other files read (`DamageInfo`'s `f2C`, `f30`, `f50`, every reflected `m_` field) were not renamed.
- **Literals**: the weapon types, the paf type words, the query masks, the particle modifier numbers, the events and states of `Weapon_Entity` and `Effect_Zone`, the sound items, the hit-type and body-part masks and the float immediates are named constants (`kWeaponTypeGrenade`, `kPafTypeExplosion`, `kQueryMaskDefault`, `kEventShoot`, `kSoundItemDryClick`, `kFilterClass`, ...). The DLL's two bone-hash tables of `Weapon_Entity` keep their hashes with a header row: naming forty hashes would be inventing names. The names that are ours, read from the code's use of the value, are `[I]` and in docs/deviations.md T358 (4.4a's list).
- **Two functions were cut at their seams**: `Weapon_Entity::crosshairUpdate` (135 lines: `crosshairAlphaUpdate`, `crosshairFrameUpdate`; the aim's-end block stays inline because its own function changed the compiler's sharing of `f32(crosshairFrameMin_)` and added `fcmp`, `fmadd` and `scvtf`; the float mnemonic counts of the old function and of the two steps together are equal) and `Weapon_Entity_HandToHand::capsuleHits` (146: `swingCapsule`, `sweepSwing`, `wallImpulse`, `swingEntityHit`; the arithmetic mnemonics are equal, the compare instructions are not byte-equal: three `fccmp` became `fcmp`, two `fmaxnm` appeared for the three `fabs(x) > epsilon` terms, no fused instruction exists in the unflagged file). One helper was cut out of `Weapon_Entity::pressHits` (199 lines, which stays whole with its pragma): `pelletDirection`, with its own `contract(off)` pragma (the asm differs in 21 lines, one lane shuffle and registers; `fadd`, `fmul`, `fsub` counts equal). `HandToHand::pushHits` (116) stays whole (its cut turned a two-lane multiply into two scalar ones and changed `shotHits`), as do `Effect_Explosion::state8Enter` (111) and `pafPass` (106), `Effect_BulletImpact::target` (85) and `AimingHelper::record` (101), which are under the limit.
- **Shapes that stay on purpose, with a comment**: the nested ternary of `Weapon_Entity::puppetOfContext` and of `clipSet`, `Weapon_Entity::ammunition()` (an if chain changed the copies inlined into four callers), the "looping gun" test of `Weapon_Entity.cpp` (a shared helper changed a bit-mask test into a compare chain), and the nested ternary of the disposable's `shootingEnter`; the cut-out of the casing angle's ternary in `Weapon_Puppet::casingEject` into an if chain compiles equal.
- **Outdated-comment fix** (untraced-audit.md): `ProjectileKinds.cpp`'s trail comment says that `SFX_ParticuleAutoDestroy` is mirrored and only the `0x1011FDF0(0, 0)` call is not made.

Checks: every function of the 13 sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 45, 49, 116, 51, 29, 8, 61, 23, 48, 49, 6, 250 and 41 functions equal) except the cut functions and their steps (`crosshairUpdate`, `capsuleHits`, `pressHits`); the objects that include the changed headers (all other objects of the build) have unchanged function multisets. Text regress (`weapon`, `projectile`, `explosion`, `molotov`, `melee`, `crossbow`, `aim`, `pistol`, `shotgun`, `rifle`, `hunter`, `bullet`, `throw`, `bat_`, `trap`, `perk`, `workbench`, `damage`, `puppet`, `grenade`, `fire`, `shoot`, `snap`, `sight`, `ammo`, `crosshair`, `push`, `hud`, `mounted`, `zombie_`, `player_`): identical.

#### 4.4b, the merge commit: `WeaponEntityReload`, `SFXManager`, `CharacterVFX`, `CharacterVfxSpecials`, `CharacterVfxHits`, `LightEffects`, `BaseCameras`, `CAM_PlayableActorCamera`, `ViewportManager` (+ `ViewportManagerLayout`)

40 files of `Rabbids/Weapons/Weapon_Entity/`, `Effects/` and `Camera/` (headers and sources; 5,427 lines; `WeatherManager`, `SFX_ParticuleAutoDestroy` and `CAM_PlayableActorCamera.h` only keep their names) became 14 (5,287 lines; the lines that went are repeated includes and the second copy of six bone-hash constants in `CharacterVfxHits.cpp`: `removed:` rows for `kHead` and `kLeftForeArm` in `docs/names.csv`). What the merge showed:

- **`CAM_PlayableActorCamera.cpp` is a case-only target**: merged under a temporary name (`Merged` after the stem) and renamed with `cleanup_move.py --move`; the "Folded together" lists name the old files again and the own-header include is the first line.
- **`ViewportManager` is two files**: `ViewportManager` (the core, built with `-ffp-contract=off`) and `ViewportManagerLayout` (the display modes and the layout, which were not): in one flagged file `layout`, `mainRect`, `cameraPut`, `screensCameras` and `viewsDefault` lost their fused arithmetic (`fmsub` became `fmul` + `fsub`); each file is equal to its old files.
- **The mixed-flag groups that compile equal merged**: `SFXManager` (the material setup and `MatAnimGroup` have no fusable operation), `CharacterVFX` (the gore log), `BaseCameras` (the cinematic camera and the mode parameters), `CAM_PlayableActorCamera` (its custom part was reported unflagged by the merge tool but the compile database has it flagged: all five parts are) and `CharacterVfxHits` (both flagged). The merge tool's mixed-flag report is read from the compile database, not from its message.
- **The file-level pragma of an old file after its includes** (the decay's) is carried into the merged file where its part is, and from there it holds to the end of the file (facelift-tools.md, Wave 4 notes 23): the decay part is last in `CharacterVfxSpecials.cpp`, so that it reaches nothing else; the camera parts' ones are in a flagged file and do nothing. The asm compare is equal.
- **Header parts in dependency order**: `CharacterVFX.h` puts `Dismemberment`, `FadeParams` and `HitEntry` before `CharacterVFX`, which holds vectors of them.

Gates: full build in `engine/build-w4e`: 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function` against the snapshot before the merge (`Rabbids/Effects/`, `Camera/`, `Weapons/`): callee-order artefacts and `std::vector` helpers only, judged with `cleanup_asm_compare.py --merged-from` on the ten merged sources: every function equal except `CAM_CinematicCamera::reset`, `CAM_PlayableActorCamera::init`, `CharacterVFX::decayStart` and four functions of the reload files (the unit's own callees inlined: no float mnemonic differs); the 22 objects outside the scope with another multiset (the users of `CharacterVFX.h`, `SFXManager.h` and `ViewportManager.h`: the zombies' hit reactions, the inventory screens, the HUD, the inspection and test support, `Weapon_Entity.cpp`, `FIRe/Interface.cpp`) compile to the same assembly. Comment preservation `--docs`: nothing lost (one `0x530EC1CB` of the dropped copy is in `comment-preservation-allow.txt`); names `validate` 0 errors, census check 24,185 names, 0 absent, 0 unexpected; `check_doc_paths.py` (11, none new); format, `debug_switches.py check`.

#### 4.4b, the readability rewrite (one commit)

The 18 files of 4.4b (`WeaponEntityReload`, `WeatherManager` with its header, `SFXManager`, `CharacterVFX`, `CharacterVfxSpecials`, `CharacterVfxHits`, `LightEffects`, `BaseCameras`, `CAM_PlayableActorCamera`, `ViewportManager` and `ViewportManagerLayout`; headers and sources) went from 6,549 to 7,619 lines (seven agents; the register gained 378 `added:` rows and 10 `removed:` rows: file-local constants merged or renamed, two private members of the camera renamed, `lagFollowsPad_` and `wayBackBlend_`). By what the worklist asks for:

- **Locals, parameters and constants are words**; the weather's modifier classes, sub-FX keys, list ids and sound globals, the character effects' bone hashes, material channels, regions and layer parameters, the cameras' modes, requests, query masks and sound items, the views manager's kinds, screens, display modes and bits, and the reload's weapon types, ammunition items, blocking flags and arms actions are named constants (addresses kept in the comments). The names that are ours are `[I]` and in docs/deviations.md T358 (4.4b's list).
- **One function was cut**: `CAM_PlayableActorCamera::customPick` (135 lines: `pickAction`, `releaseCasts`; the rays per action stay in it because they call `mulRows`, `projectOnLine` and `closestOnSegment` in a flagged unit). The arithmetic float mnemonic counts of the old function and the steps together are equal (`fadd` 35, `fsub` 5, `fmul` 44, `fdiv` 5, `fsqrt` 5, `fcsel` 4, no fused instruction); the inlined `pickAction` compares once more (`fcmp` 11 to 12), and the local `Cast` became a namespace-scope type, so the `std::vector<Cast>` length-error helper is the one function that is "only before" and "only after" under another mangled name. `viewAfter` (146 lines after one statement per line) stays whole: a cut of its start and cast made `mulRows`, `closestOnSegment` and `objectPoint` vanish, a cut of only the cast changed `fadd`, `fsub`, `fmul` and `fcmp` counts. No other function is over 120 lines.
- **Shapes that stay on purpose, with a comment**: the nested ternaries of `WeatherManager::onLensUpdate`, `WeaponEntityReload`'s `specialReloadPlay` and `ViewportManager::screensCameras`; `std::clamp(x, 0.0f, kMaximumValue)` is written `f32(kMaximumValue)` (the constant's address taken by the reference parameter changed the code); `CharacterVfxHits::cut` keeps its matrix loop written out (calling the shared helper changed registers).
- **`CharacterVfxSpecials` has its decay part last**: the decay's file-level `contract(off)` holds to the end of the file (removing it changes `decayAlign`), so the part sits after the others and the pragma reaches nothing else (equal to the old files).
- **Header edits** are comments, constants and private renames only; the hub headers `CharacterVFX.h`, `WeatherManager.h`, `SFXManager.h`, `BaseCameras.h` and `ViewportManager.h` compile the same in every includer that was checked.

Checks: every function of the 11 sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 36, 42, 26, 74, 53, 25, 19, 50, 27, 9 and 58 functions equal) except `customPick`; the other objects with another function multiset (`ZombieSpecials`, `BunnyActor`, `BunnyPuppetSpecials`: the users of `CharacterVFX.h`) compile to the same assembly. Text regress (`reload`, `weather`, `sfx`, `gore`, `camera`, `viewport`, `light`, `blink`, `vfx`, `burn`, `decay`, `jammer`, `scream`, `dismember`, `blood`, `cut`, `shotgun`, `hunter`, `drc`, `view`, `split`, `fade`, `stuck`, `helmet`, `spit`, `rain`, `fog`, `wind`, `lightning`, `zombie_`, `player_`, `weapon`, `melee`): identical.

#### 4.4, the full regress at the end of the two batches

The full text set (648 cases, `ZD_BIN=engine/build-w4e tools/regress.sh --texts -j 2`, isolated save and config folders) on the tree of the rewrite commit `93cb73e7` (the commits after it change docs only): all identical (`door_async_load` included); the full render set (256 cases): all pass, 23 with a few differing pixels below the threshold of 300 (the same known ones as after 4.3: `inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `minimap_pip_arrow` 260, `scanner_mask` 220, `safehouse_navmesh` 227; the others 1 to 131 pixels: `bunker_doctor_streamed` 131, `ravens_arms_cloud_miss_mask` 96, `nursery_water` 34, `rnm_leaves` 32, `cinematic_blink_open` 28...); `cleanup_output_contract.py check --logs out/regress/new --against out/regress/base` over the full log set: 309 regexes matched, 0 drifted, 0 new static anchors; `check_doc_paths.py` 11 (none new); format, the 42 tool tests, `debug_switches.py check`. Totals of the two batches: 4.4a 44 files (6,012 lines) to 18 (5,894) and 23 files rewritten (7,035 to 7,957); 4.4b 40 files (5,427) to 14 (5,287) and 18 files rewritten (6,549 to 7,619); `Rabbids/Weapons`, `Effects` and `Camera` went from 99 files to 47 (the worklist's 45 and the two flag splits, `WeaponPuppetCartridges` and `ViewportManagerLayout`).

#### 4.5a, the merge commit: `MiniMapElements`, `MountedWeapon`, `GPE_Raven`, `Sondra` (+ `SondraAim`), `Door`, `DoorStates`, `Paffable`, `Traps`

36 files of `Rabbids/Gameplay/` (headers and sources; 4,879 lines; `AI_Mover`, `C4_Wall`, `Destructible` and `DoorBlocker` only keep their names) became 12 (4,769 lines; the lines that went are repeated includes and one identical `kNoFlags`: a `removed:` row in `docs/names.csv`). What the merge showed:

- **`Sondra` is two files, not one.** `sondra_aim` was built with `-ffp-contract=off`, `sondra` was not (the merge tool did not report it, and it dropped `sondra_aim` from CMake's flag list: the compile database is the judge). Merged unflagged, `aimPoseUpdate`, `chainSolve`, `matrixSlerp`, `quatFromMatrix` and `AimCurve::follow` fused (`fmadd` for `fmul` + `fadd`); merged flagged, `laserUpdate`, `afterAnim`, `faceStrafe`, `vecSlerp`, `idle` and `move` lost theirs. So `Sondra` (the core, renamed by case) and `SondraAim` (flagged) are each equal to their old file.
- **Case-only targets** `Door`, `GPE_Raven` and `Sondra`: merged under a temporary name (`DoorMerged`, ...), then `cleanup_move.py --move --via-temp`; the own-header include is the first line again and the "Folded together" lists name the old files.
- **Mixed-flag groups that compile equal merged**: `Door` (the script methods of `door_methods` are unflagged; the compile database has the merged file flagged: 314 functions equal, the 14 that differ have the unit's own callees inlined or the vtable addressed directly, no float mnemonic differs) and `DoorStates` (the locks part; `closedUpdate` has a callee inlined, two `fneg` from it).
- **Header order**: `Traps.h` puts `AI_Trap` before its subclass `AI_MineTrap` (the build said `expected class name`).
- **Clashes**: the three minimap classes each had `callbackApplyOn`, `callbackApplyOff`, `methodApplyOn`, `methodApplyOff` and `g_methods` in an anonymous namespace; they are `areaText...`, `danger...` and `sonarMdl...` now (13 `removed:` and 12 `added:` rows); the second `kNoFlags` of `DoorStates.cpp` is dropped (the address `0x1003A180` of its comment is in `comment-preservation-allow.txt`).

Gates: full build in `engine/build-w4f`: 0 errors, no new warning (the two of `Door` and `DoorStates` are the old ones); `cleanup_fingerprint.py compare --by-function --scope Rabbids/Gameplay` against the snapshot before the merge: callee-order artefacts and the renamed helpers, judged with `cleanup_asm_compare.py --merged-from` on the ten merged sources (every function equal except the vtable-addressing and inlined-callee ones listed above, none with a float mnemonic changed) and the five objects outside the scope with another multiset (`BunnyActor`, `Library`, `PlayerManagerMiniMap`, `minimap_doors`, `app_mounted_weapon_hud`: equal); comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 24,551 names, 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; text regress (`door`, `mine`, `minimap`, `mounted`, `ravens`, `sondra`, `paf`, `jammer`, `sonar`, `safehouse`): identical.

#### 4.5a, the readability rewrite (one commit)

The 18 files of 4.5a (`MiniMapElements`, `MountedWeapon`, `AI_Mover`, `GPE_Raven`, `Sondra`, `SondraAim`, `Door`, `DoorStates`, `Paffable` and `Traps`; headers and sources) went from 6,013 to 7,114 lines (five agents; the register gained 275 `added:` rows and 3 `removed:` rows: file-local constants, the six steps of `Door::init`, `execActivateTrap` for the old `activate`, `asDoor` for `door`, `squaredDistance` for `distance2`). By what the worklist asks for:

- **Locals, parameters and constants are words**; the doors' types, locks, modifier classes, sound items, filters and flag masks, the mine's states and events (public constants of `AI_Trap`), the zone and jammer's entity types and masks, the mounted gun's modifier classes, bones and query mask, Sondra's and the raven's actions, items and materials, and the minimap's viewports and icon states are named constants (addresses kept in the comments). `SondraAim`'s bone table keeps its 13 hashes with a row comment naming the role of each by use. The names that are ours are `[I]` and in docs/deviations.md T358 (4.5a's list).
- **One function was cut**: `Door::init` (171 lines) into six steps (`interactionValuesForce`, `savedStateRestore`, `barricadeRuleApply`, `gatesFind`, `navigationLinkPlace`, `machineStart`), called in the original's order; the compiler does not inline them, so they are the six functions "only after" of the asm compare. The arithmetic float mnemonics of the old `init` and the steps together are equal (`fadd` 5, `fmul` 3, `fcmp` 1, nothing fused: the unit is flagged); `fcsel` goes from 1 to 3, all in `machineStart` (the direction select over constants). `SondraAim::aimPoseUpdate` (115 lines) stays whole.
- **Shapes that stay on purpose, with a comment**: the nested ternary of `Door`'s direction select (the if chain compiled to a branch and a compare), `AI_Mover::prepareRotation`'s (the if-chain helper changed `prepare`), `GPE_Raven::paf`'s impact-key ternaries (a helper changed the fingerprint); the constructor's `int` counter over `m_SpecialDoor1..10` (a `size_t` changed the `std::to_string` overload).
- **`DoorStates` and `Paffable` keep their file-level `#pragma clang fp contract(off)`** where they were (the shake's and the paf zone's parts), `Paffable`'s last in the file.
- **Header edits** are comments, constants, private step declarations (`Door.h`) and parameter names only; the includers of `Door.h`, `Traps.h`, `MiniMapElements.h`, `Paffable.h`, `Sondra.h`, `GPE_Raven.h` and `MountedWeapon.h` compile to the same assembly (`Library.cpp`, `MiniMapPlaces.cpp`, `DoorBlocker.cpp`: equal). `docs/gpe/mover.md` names the mover's new path.

Checks: every function of the ten sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 72, 88, 41, 47, 10, 43, 327, 37, 70 and 135 functions equal) except `Door::init` (cut) and the two renamed file-local functions of `Traps`; comment preservation `--docs` (six allowances for addresses that are one named constant now); names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; `debug_switches.py check`. Text regress (`door`, `mine`, `minimap`, `mounted`, `sondra`, `paf`, `jammer`, `sonar`, `safehouse`, `raven`, `zombie_door`, `player_door`): identical.

#### 4.5b, the merge commit: `SafeHouseStations`, `InteractiveObjects` (+ `InteractiveObjectsManager`), `LootSpawners`, `AI_InteractiveObjectCallback`, `ScannerPickableKinds`, `ScannerPickable`, `Crossable_Gen`, `MovementAreas`

37 files of `Rabbids/Gameplay/Interactive`, `Loot`, `Scanner` and `Traversal` (headers and sources; 4,880 lines; `InteractiveCallback`, `InteractiveTemplate`, `PickableObject`, `ItemsDropManager` and `RessourcesManager` only keep their names) became 15 (4,793 lines; the lines that went are repeated includes and one identical `kChest`: a `removed:` row in `docs/names.csv`). What the merge showed:

- **`InteractiveObjects` is two source files.** `interactive_objects_manager` was built with `-ffp-contract=off`, `interactive_objects` was not; merged (flagged, as the merge tool says), `InteractiveObjects::reset`, `direction` and `directionUpdate` lost fused instructions (`rotateCW` is a header inline function: a pragma cannot restore it). `InteractiveObjects.cpp` (the panel and the object) and `InteractiveObjectsManager.cpp` (flagged) are each equal to their old file; the header holds both classes (merged without trouble).
- **Mixed-flag groups that compile equal merged**: `LootSpawners` (the hub's `hubInstance`: four lines of vtable addressing) and `Crossable_Gen` (the methods part; `changeLinkType` has a callee inlined). The merge tool called `MovementAreas` mixed: the compile database has all four files flagged. `SafeHouseStations`, `ScannerPickable`, `ScannerPickableKinds` and `AI_InteractiveObjectCallback` are unflagged.
- **`AI_InteractiveObjectCallback` differs in outlined functions only**: 20 functions differ (`_OUTLINED_FUNCTION_0..4`, the cold paths of `loot_trace`, `closeByApp` with a callee inlined), none with a float mnemonic. `loot_trace` (the loot diagnostic: `on`, `tick`, `line`) is the last part with its own namespace, and its declarations the last part of the header.
- **Case-only targets** `ScannerPickable` and `Crossable_Gen`: merged under a temporary name and renamed with `cleanup_move.py --move --via-temp`; the own-header include is the first line again and the "Folded together" lists name the old files.
- The second `kChest` of the callback file is dropped.

Gates: full build in `engine/build-w4f`: 0 errors; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Gameplay` against the snapshot before the merge: callee-order artefacts, judged with `cleanup_asm_compare.py --merged-from` on the nine sources (every function equal except the inlined-callee, outlined and vtable-addressing ones listed above, none with a float mnemonic changed) and the 21 objects outside the scope with another multiset (the users of `InteractiveObjects.h`, `ScannerPickable.h`, `AI_InteractiveObjectCallback.h` and `LootSpawners.h`: the DRC manager, the inventory screens, the scan screens, the save manager, `Library`, the player and zombie behaviours, the camera: equal); comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 24,838 names, 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; text regress (`loot`, `scanner`, `ladder`, `crouch`, `slide`, `cctv`, `workbench`, `bed_`, `inventory_`, `church`, `obstacle`, `scr_resources`, `zombie_items`, `hanged`, `drop`): identical.

#### 4.5b, the readability rewrite (one commit)

The 27 files of 4.5b (`InteractiveCallback`, `InteractiveTemplate`, `SafeHouseStations`, `InteractiveObjects` with `InteractiveObjectsManager`, `LootSpawners`, `AI_InteractiveObjectCallback`, `PickableObject`, `ItemsDropManager`, `RessourcesManager`, `ScannerPickable`, `ScannerPickableKinds`, `Crossable_Gen` and `MovementAreas`; headers and sources) went from 7,918 to 9,226 lines (seven agents; the register gained 390 `added:` rows and 8 `removed:` rows: file-local constants, the private steps of `InteractiveObjectsManager` and `ItemsDropManager`, the enumerators of `ScannerPickable::Type`, two renamed private members `markerWithoutGrow_` and `revealWithoutBlink_`, `secondaryDisplayed_`). By what the worklist asks for:

- **Locals, parameters and constants are words**; the callback's loot types, generic actions and sound items, the objects' modes and connectors, the scanner's item table (the item ids and the pickup types it maps to), loot types, lock types and door-marker offsets, the resources manager's log kinds, the traversal areas' types, cones and offsets, and the safe house stations' actions and texts are named constants (addresses kept in the comments). The scanner's pickup types and the door and container types are `ScannerPickable::Type` enumerators. The names that are ours are `[I]` and in docs/deviations.md T358 (4.5b's list).
- **Two functions were cut**: `InteractiveObjectsManager::managerUpdate` (203 lines: `playersCollect`, `bestCandidate` and six file-local steps) and `ItemsDropManager::deal` (150 lines: `itemCountDraw`, `categoriesDraw`, `dropsDraw`, `dropsToSpecial`, `dropsToRandom`). Both are flagged units. The arithmetic float mnemonic counts of the old function and its steps together are equal (`managerUpdate`: `fmul` 21, `fadd` 11, `fcmp` 8, `fdiv` 4, `fsqrt` 2, nothing fused; `fmov` 9 to 12; `deal`: `fmul` 3, `fadd` 11, `fsub` 2, `fcvtzs` 2, `fcsel` 1), except one more `fcmp` in `deal` (the `0.0f < sum` test is a branch and a returned `bool` in `categoriesDraw`; docs/gameplay/loot.md 6.1 says so) and `deal` allocates its counts vector before the sum test now. `ScannerPickableKinds::itemType` (133 lines) is cut at the table's own seam into `lowItemType` and `highItemType`, which the compiler inlines (nothing CHANGED).
- **Shapes that stay on purpose, with a comment**: the nested ternaries of `AI_InteractiveObjectCallback::partSet` (the if chain changed code generation across the unit) and `InteractiveCallback::actionOf` (`primaryAction` and `secondaryAction` compiled differently), the width checks of `SlideArea::canInteract` and `ObstacleLow::canInteract` (a named local made both CHANGED).
- **`ScannerPickable` keeps its `#pragma clang fp contract(off)`** inside `ScannerPickable::point` and `Crossable_Gen` its two, where they were.
- **Header edits** are comments, constants, private step declarations (`InteractiveObjects.h`, `ItemsDropManager.h`, `Scanner` enumerators) and parameter names; the includers (`Library.cpp`, `AIManager.cpp`, `MiniMapIcons.cpp`, `sound_voices_check.cpp`, `PlayerPosture.cpp`, `Door.cpp`...) compile to the same assembly. `docs/gameplay/loot.md` 6.1 names the `deal` steps.

Checks: every function of the 14 sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 135, 66, 35, 23, 56, 77, 38, 79, 62, 108, 35, 39, 53 and 121 functions equal) except `managerUpdate` and `deal` (cut) and their renamed `std::vector` helpers; comment preservation `--docs` (six allowances for addresses that are one named constant now); names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; `debug_switches.py check`. A doc note: `docs/gameplay/scanner.md` 2 says 0x22 to 0x28 are ammunition and 0x29 to 0x2F weapons, the item table maps the handgun to 0x22 (the scanner file's comment says `[I]`; to settle in the doc). Text regress (`loot`, `scanner`, `ladder`, `crouch`, `slide`, `cctv`, `workbench`, `bed_`, `inventory_`, `church`, `obstacle`, `scr_resources`, `zombie_items`, `hanged`, `drop`, `door`, `pickable`, `text_`): identical.

#### 4.5, the full regress at the end of the two batches

The full text set (648 cases, `ZD_BIN=engine/build-w4f tools/regress.sh --texts -j 2`, isolated save and config folders) on the tree of the rewrite commit `41dc5c3f` (the commits after it change docs only): all identical (`door_async_load` included); the full render set (256 cases): all pass, 26 with a few differing pixels below the threshold of 300: the known ones of 4.3 and 4.4 (`inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `minimap_pip_arrow` 260, `scanner_mask` 220, `safehouse_navmesh` 227, `bunker_doctor_streamed` 131, `ravens_arms_cloud_miss_mask` 96, `nursery_water` 34, `rnm_leaves` 32, `cinematic_blink_open` 28) and, with 1 to 40 pixels, `water_visual_crypt_90`, `sondra_swamp_after`, `gs_park*`, `flow_arrival_supermarket`, `safehouse_generator_off`, `zombie_explosive_corpse`; **`zombie_stuck_reach` (269) and `zombie_hair_band` (137) were not in the lists of 4.3 and 4.4**: a control build of the tree before 4.5 (`46c3a709`, built apart from the worktree) gives the same 269, 137, 11, 18 and 40 pixels for them and for `flow_arrival_supermarket`, `sondra_swamp_after` and `water_visual_crypt_90`, so they are the baselines' age, not 4.5 (the `gs_park*` pair varies from run to run in both builds). `cleanup_output_contract.py check --logs out/regress/new --against out/regress/base` over the full log set: 309 regexes matched, 0 drifted; `check_doc_paths.py` 11 (none new); format, the 42 tool tests, `debug_switches.py check`. Totals of the two batches: 4.5a 36 files (4,879 lines) to 12 (4,769) and 18 files rewritten (6,013 to 7,114); 4.5b 37 files (4,880) to 15 (4,793) and 27 files rewritten (7,918 to 9,226); `Rabbids/Gameplay` went from 97 files to 51 (the worklist's 49 and the two flag splits, `SondraAim` and `InteractiveObjectsManager`).

#### 4.6a, the merge commit: `Trigger`, `TriggerExec`, `TriggerExecDisplay`, `TriggerExecPlayer`, `TriggerExecObjects`

20 files of `Rabbids/Triggers` (headers and sources; 2,177 lines) became 6 (2,167 lines; `ActivatorEvent`, `Sequencer_LD` and the `TriggerExec.h` header only keep their names). What the merge showed:

- **`Trigger` is a case-only target** (`trigger.h` / `trigger.cpp`): merged under a temporary name (`TriggerMerged`, the map's rows edited) and renamed with `cleanup_move.py --move ... --via-temp`; the own-header include is the first line again. Its header is the hub of 67 files (every includer's include of one of its two old headers now names `Trigger.h`): one full rebuild.
- **Nothing in the group is flagged**: no `-ffp-contract=off` file and no pragma in the 20 sources (the compile database says so), so the merge is equal by assembly: every function of the five targets is equal to the old files', except `methodParams` (its callee `ai::Trigger::from` is inlined now that both are in one unit) and one switch-table label of `gaoControlFlagSet`; the 35 objects outside the scope with another multiset by the fingerprint (the users of `Trigger.h`: the Gameplay, Flow, UserInterface and Bunnies files) have 0 differing lines each.
- **The merge tool's placeholder**: for a part that is not in `namespace Rabbids` (`ai`, `sharedLib`) the tool writes an empty `namespace Rabbids {}  // namespace Rabbids` before it; those 22 lines are removed (they made the name census read the `ai` functions as `Rabbids` ones). The census still reads the 11 free functions of the old methods source as methods of `ai` once `namespace ai` comes first in `Trigger.cpp`: 11 `removed:` and 11 `added:` rows in `docs/names.csv`.
- **Line citations** that the tool mapped before the placeholders went (eight, in `docs/open-traces/` and `docs/sound_audit/`) are corrected by the text of the line.

Gates: build in `engine/build-w4g`: 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Triggers`: callee-order artefacts only, judged by `cleanup_asm_compare.py --merged-from`; comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh`; `debug_switches.py check`; the 42 tool tests; text regress (`event_execs`, `script_methods`, `inventory_script`, `score_awards`, `sequencer`, `rebirth`, `horde_trigger`, `missions`, `mission_`, `scanner_script`, `dialogs_`, `minimap_lists`, `cctv`, `sound_kit_triggers`, `sound_object_events`, `sound_zone_activator`, `zombie_items`, `door_`): identical.

#### 4.6a, the readability rewrite (one commit)

The nine files of 4.6a (`Trigger` with its header, `TriggerExec` (and its header, not edited), `TriggerExecDisplay`, `TriggerExecObjects`, `TriggerExecPlayer`, `ActivatorEvent` and `Sequencer_LD` with their headers) went from 3,069 to 3,497 lines (three agents; the register gained 84 `added:` rows and one `removed:`). By what the worklist asks for:

- **Locals, parameters and constants are words.** A `MethodParams` parameter is `params` (or `methodArguments`), never `methodParams`: that is the name of the function every exec calls on it. The SCR stock's offsets are named by field (`kStockPlayerId`, `kStockShakeDuration`, `kFadeStockColor`...), `kScrStockSize` (0x8C) and `kScrStockClass` (0xA423B612) name the stock, `kAiModifierClass` (0x45), `kTxtModifierClass`, `kZoneModifier` and `kEveModifierClass` the `OBJ_MDFGet` classes, the UTF-8 to UTF-16 conversion of `Exec_DisplayText` has its lead-byte and surrogate constants, and `ActivatorEvent`'s machine has named states. The names that are ours are `[I]` and in docs/deviations.md T358 (4.6a's list).
- **One real find**: `ActivatorEvent` named the stop fade's member `m_Start_Fade` (the constructor reads `m_Stop_Fade` into it): it is `stopFade_` now (private, used only in the file; the register has a `removed:` row for the old spelling).
- **Nothing was cut**: no function of the group is over 120 lines.
- **Header edits** are comments and parameter names (`Trigger.h`, `ActivatorEvent.h`, `Sequencer_LD.h`) and one private constant (`kEventCancel`); the 67 includers of `Trigger.h` compile to the same assembly.

Checks: every function of the seven sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 36, 31, 10, 24, 26, 148 and 41 functions equal, none differing); `cleanup_fingerprint.py compare --by-function --scope Rabbids/Triggers` against the snapshot of the merge commit: IDENTICAL, and no object outside the scope has another multiset; comment preservation `--docs`: nothing lost (no allowance needed); names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; `debug_switches.py check`. Text regress (the same 18 subsets as the merge's): identical.

#### 4.6b, the merge commit: `TriggerTest`, `TriggerTestObjects`, `TriggerTestGamePad`, `AIManager`, `GameManager`, `GameMaterialManagers`

26 files of `Rabbids/Triggers` and `Rabbids/Managers` (headers and sources; 2,536 lines; `TriggerTest.h` and `GameManager.h` only keep their names) became 8 (2,491 lines). What the merge showed:

- **One mixed-flag group, equal merged**: `gmat_manager` was built with `-ffp-contract=off`, `material_association_manager` was not; `GameMaterialManagers.cpp` takes the flag and every function is equal to its old file's (the association manager has no float operation). The compile database has the other seven targets unflagged. No case-only target this time.
- **`AIManager` differs only by inlining**: `AchievementManager::instance`, its constructor and destructors, and `AIManager::init` / `update` (which call the achievements' `init` and `update`) have the callee `AIManager::instance()` or the achievements' methods inlined now that both are in one unit; no function is lost (`___clang_call_terminate` of the old file is the cold path of the inlined destructor) and the unit has no flagged part. `GameManager::worldInit` has a callee inlined; the other 66 functions are equal.
- **The placeholders**: the 14 empty `namespace Rabbids {}` lines of the `TriggerTest*` targets (parts in `sharedLib`) are removed as in 4.6a; the line citations the tool mapped before that (in `docs/open-traces/`, `docs/sound_audit/`, `docs/after-finishing/untraced-audit.md`) are corrected by the text of the line. `AIManager` and `GameMaterialManagers` have a header of two classes each (`AIManager` + `AchievementManager`, `GMatManager` + `MaterialAssociationManager`).

Gates: build in `engine/build-w4g`: 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function`: callee-order and inlining artefacts, judged by `cleanup_asm_compare.py --merged-from` on the six sources and the 19 objects outside the scope with another multiset (the users of `AIManager.h`, `GameManager.h` and `GameMaterialManagers.h`): 0 differing lines each; comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh`; `debug_switches.py check`; text regress (script, inventory, mission, event, scanner, shortcut, prohibited zone, footstep, penetration, material, weapon, door, minimap, dialog, sound kit, horde, spawner, sequencer, score, rebirth, cctv, zombie items, achievement, drop, loot, sewer subsets): identical.

#### 4.6b, the readability rewrite (one commit)

The 11 files of 4.6b (`TriggerTest` with its header, `TriggerTestObjects`, `TriggerTestGamePad`, `AIManager`, `GameManager`, `GameMaterialManagers`; headers and sources) went from 2,851 to 3,335 lines (three agents; the register gained 101 `added:` rows and 3 `removed:` rows: the SCR stock's offsets by test, the modifier classes, the player slot count, the zone and puppet template keys of `Test_PivotInBV`, the achievements' award indexes, kill counts and backpack items, the game manager's quest-item, marker and weapon-level constants, the game-material count; three renamed file-local helpers of `TriggerTestObjects`: `aiAt`, `classOf` and `sameClass` became `aiModelAt`, `modelClassName` and `hasClassName`). By what the worklist asks for:

- **Locals, parameters and constants are words** (as 4.6a); the names that are ours are `[I]` and in docs/deviations.md T358 (4.6b's list).
- **Shapes that stay on purpose**: in `missionObjectiveIsActive` the two stock words stay inside the call (named locals made it CHANGED); the nested ternary of `blueLightMsgLDIsAnalyzed` became an if chain and compiles equal.
- **`GameMaterialManagers.cpp` keeps `-ffp-contract=off`** and its expressions untouched: names and layout only.
- **Nothing was cut**: no function of the group is over 120 lines.
- **Header edits** are comments, constants and parameter names (`AIManager.h`, `GameManager.h`, `GameMaterialManagers.h`: `dir` is `direction` in `groundRay` and `materialRay`; `TriggerTest.h`: alignment); the hubs' includers (47 and 97 files) compile to the same assembly.

Checks: every function of the six sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 31, 38, 15, 35, 67 and 36 functions equal, none differing); `cleanup_fingerprint.py compare --by-function` for both scopes against the snapshot of the merge commit: IDENTICAL, and no object outside the scopes has another multiset; comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; `debug_switches.py check`.

#### 4.6, the full regress at the end of the two batches

The full text set (648 cases, `ZD_BIN=engine/build-w4g tools/regress.sh --texts -j 2`, isolated save and config folders) on the tree of the rewrite commit `1a1b01ce` (the commits after it change docs only): all identical (`door_async_load` included); the full render set (256 cases): all pass, 221 with no pixel above the tolerance and 35 with a few differing pixels below the threshold of 300, the same ones and the same counts as the 4.5 run (`inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `zombie_stuck_reach` 269, `minimap_pip_arrow` 260, `safehouse_navmesh` 227, `scanner_mask` 220, `zombie_hair_band` 137, `bunker_doctor_streamed` 131, `ravens_arms_cloud_miss_mask` 96, `water_visual_crypt_90` 40, `nursery_water` 34, `rnm_leaves` 32, `cinematic_blink_open` 28 and the smaller ones): the baselines' age, not 4.6. `cleanup_output_contract.py check --logs out/regress/new --against out/regress/base` over the full log set: 309 regexes matched, 0 drifted; `check_doc_paths.py` 11 (none new); format, the 42 tool tests, `debug_switches.py check`. Totals of the two batches: 4.6a 20 files (2,177 lines) to 6 (2,167) and 9 files rewritten (3,069 to 3,497); 4.6b 26 files (2,536) to 8 (2,491) and 11 files rewritten (2,851 to 3,335); `Rabbids/Triggers` went from 37 files to 15 and `Rabbids/Managers` from 16 to 6. The two rewrite commits are in `.git-blame-ignore-revs`.

#### 4.7a, the merge commit: `Universe`, `Cheats`, `LevelManager`, `GameFlow`, `GameFlowSession`, `GameFlowDeath`

34 files of `Rabbids/Flow` and `Rabbids/Flow/GameFlow` (headers and sources; 3,424 lines) became 12 (3,300 lines): `Universe`, `Cheats` and `LevelManager` as header and source, the three `GameFlow` sources; `GameFlow.h` and the `MapOverwriter` pair only keep their names (the other 28 of the 31 merged files went into the 9 targets, three of which were already one of their parts). What the merge showed:

- **No file of the batch is built with `-ffp-contract=off`** (the compile database says so for all 28 sources of `Rabbids/Flow`; the list of `engine/CMakeLists.txt` that mentions them is the gamecode's source list, not the flag list), so no group is mixed and no pragma is needed. No case-only target in this batch (`Mission` is one of 4.7b).
- **Equal by assembly except for inlining**: `cleanup_asm_compare.py --merged-from` over the six sources: every function equal (63, 8, 52, 551 and 29 and 45 functions) except 11: eight lambdas and four members of `GameFlow` (`levelChange`, `loadingCineEnter`, `loadingCineUpdate`, `update`, the state machine's `std::function` wrappers) and `GameFlow::creditsUpdate`, `saveAndGoToMainMenu` and `CheckPoint::update` have a callee of the same unit inlined now; the only float mnemonic among the differing lines is one `fcmp` of an inlined test.
- **The merge tool wrote no placeholders and no clash**; the "Folded together" lists name the old files again (restored by hand from the tool's output).

Gates: build in `engine/build-w4h` (the first one was the full 1,199-object build): 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Flow/` (14 objects and 974 functions before and after: the multiset of function hashes differs only by the callee-order artefacts, judged above); comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); format, `debug_switches.py check`.

#### 4.7a, the readability rewrite (one commit)

The 12 files of 4.7a (`Universe`, `Cheats`, `LevelManager`, `MapOverwriter` as header and source, `GameFlow.h`, `GameFlow`, `GameFlowSession`, `GameFlowDeath`) went from 3,300 to 3,780 lines (three agents; the register gained 163 `added:` rows and one `removed:` row (`kEvents` of the level manager, now `kModifierEve`)). By what the worklist asks for:

- **The game flow's events, flags and rules have names**: `GameFlow::Event` (a new enumeration in `GameFlow.h`, 23 numbers named by the transition each starts: `kEventBootDone`, `kEventOutgameLoaded`, `kEventLevelChange` ... `kEventOverlayClose`), the flags of the flow (`kFlagLifeEnd`, `kFlagLogosHold`, `kFlagDeathScreenSet`, `kFlagDeathRecapShown`), the rebirth rules (`kRuleRebirth` to `kRuleDefaultProfile`, `kRuleDefault`, and the four authored rule numbers' bit sets), the pad masks, the keyboard slots, the FIRe player masks, the load modes and the death screen's text ranks. The session and the level manager use the header's names; the meaning of the names that are ours is `[I]` and in docs/deviations.md T358 (4.7a's list).
- **The universe, the cheats and the map overwriter**: the territory of the Japanese version, the minimum dead zone, the weapon XP and DRC upgrade caps of the cheat words, `kFlyHeldAction`, `kDisplayedMappingOff`, `kLifePoolUnchanged`, the HUD flag bits of the overwriter.
- **Nothing was cut.** The one function over 120 lines, the `GameFlow` constructor (195 lines, the state machine's tables), was tried per state group and stays whole: the states register through one local helper that the steps would have to receive, and the lambdas' numbering changed. It has paragraphs by state group and a comment.
- **Shapes that stay on purpose**: the nested ternaries of `GameFlow::deathScreen` (an if chain moved the strings) and of `mainMenuUpdate`, the colour strings of the death screen (a `constexpr` changed the code), and the right-to-left chain assignment of `GameFlow::init` (split in the same store order).

Checks: every function of the seven sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 63, 8, 20, 53, 559, 47 and 29 functions equal, none differing), `cleanup_fingerprint.py compare` over the whole project against the snapshot of the merge commit: IDENTICAL (870 objects, 28,637 functions); comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; `debug_switches.py check`; text regress (flow, credits, ending, death, rebirth, load, score, mission, continue, hud_reset, cheat, save, pause, menu: 129 cases): identical.

#### 4.7b, the merge commit: `LoadingKinds`, `Mission`, `Records`, `RecordsWorld`, `SaveManager`, `SaveManagerOptions`

18 files of `Rabbids/Flow/Loading`, `Rabbids/Flow/Missions` and `Rabbids/Save` (headers and sources) became 8; with the files that only keep their names (`LoadingManager`, `MissionManager`, `RecordsProfile`, `SaveManagerPlayer`, `SaveManagerRecords`, `SaveRecordNodes`, `Records.h`, `Mission.h`) the folders went from 29 files (6,299 lines) to 19 (6,277). What the merge showed:

- **No file of the batch is built with `-ffp-contract=off`** (compile database), so no group is mixed.
- **`Mission` is a case-only target** (the old `mission` source to `Mission.cpp`): merged under a temporary name (`MissionMerged`, the two rows of the map edited), renamed with `cleanup_move.py --move`, the own-header include put back as the first line, the CSV rows back to the final name.
- **Two clashes the tool reported, both resolved by renaming the file-local helpers** (rows in `docs/names.csv`): the two different `field` helpers of the record constructors (one returns a reference and throws, the other returns a pointer or null) are `fieldOrThrow` and `fieldOrNull`; the two method lists `g_methods` of the dynamic and the synchro loading are `dynLoadingMethods` and `synchroLoadingMethods`. The records' parts are in `rabbids_save`, not `Rabbids`: the tool kept them as they were and left empty `namespace Rabbids {}` placeholders, which are removed.
- **Equal by assembly**: `cleanup_asm_compare.py --merged-from` over the six sources: every function equal (69, 21, 16 (one only on each side: the renamed `field`), 14, 185 and 93) except `SaveManager::jobFailure` (a switch label after an inlined callee, no float instruction).

Gates: build in `engine/build-w4h`: 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope Rabbids/Flow/ --scope Rabbids/Save`: callee-order and `std::vector` helper artefacts, judged above; comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected (4 rows: the two renamed helper pairs); `check_doc_paths.py` 11 (none new); format, `debug_switches.py check`; text regress (load, mission, save, continue, ressources, sequencer, door_async: 65 cases): identical.

#### 4.7b, the readability rewrite (one commit)

The 19 files of 4.7b (`LoadingManager`, `LoadingKinds`, `Mission`, `MissionManager`, `Records`, `RecordsWorld`, `RecordsProfile`, `SaveManager`, `SaveManagerOptions`, `SaveManagerPlayer`, `SaveManagerRecords`, `SaveRecordNodes`; headers and sources) went from 6,277 to 7,270 lines (five agents; the register gained 328 `added:` rows and 6 `removed:` rows). By what the worklist asks for:

- **The save records' hex is named (cleanup-plan.md 9, item 12).** `Records.h` holds the reflection type word as parts and as words: `kFieldTypeBool`, `U8`, `I32`, `U32`, `F32`, `Class`, `ObjectKey`, `Vec3`, `String` (bits 0 to 7, as `LyN/Reflection/IdentifiableServices.cpp` reads them), `kFieldKindScalar`, `FixedArray`, `Vector` (bits 10 to 19), `kFieldAttributeSaved` (the attribute mask's bit 21) and the 17 words the rows use (`kFieldBool` = 0x00200400, `kFieldU32Array`, `kFieldClassVector`...), each row keeping its value. The nested class hashes are named after the record class they point at (57 `kClassHash...`; each is `reflx::hashName` of a class the files register, checked by the agent with the hash function of docs/formats/reflection.md), `kClassHashNone` is the empty class column, and the fixed counts (`kScoreSlots`, `kOptionsKeyBindingCount` 165, `kOptionsCommandLineLength` 32, `kUPlaySlotCount`) are `[I]` for their meaning. **The table form was not made and the three registration functions stay whole**: cutting `profileRecordsRegister` (643 lines), `worldRecordsRegister` and `optionsRecordsRegister` into one function per record changed the compiled code (the register functions and the vector and string helpers CHANGED; 1,380 differing lines for the profile), so the code keeps its shape (one block per record, the DLL's address above each) and every row names its values.
- **The save manager's machine and requests**: `SaveManager.h` has the states of the save machine (`kStateRoot` 4 to `kStateReset` 0x11), its events (`kEventActivate` 6 to `kEventJobFailure` 9), the eight request counters (`kRequestReset` to `kRequestVersusRead`), `kOperationStates` as a class constant, `kSlotCount` and `Job::kDelayUpdates`; the files name the option defaults (`kDefaultFov`, `kDefaultResolutionWidth`...), the launch block's signature, the sound outputs and the job ids. `SaveRecordNodes.h` has `save_detail::NodeType`, `NodeFlag`, `ArrayHeader` and `SaveClass` (the registered class names used three or more times).
- **`SaveManager::treeUpdate` (253 lines) and `treeRead` (257) stay whole.** An agent cut them into per-part steps with shared templates for the near-identical loops; the assembly compare listed both as differing and twelve new functions, and in the save code the cut was refused: the functions are the original shape again, with paragraphs and step comments (the `kGameManualListNames` and `kNotebookListNames` tables are function-local `static constexpr`: at namespace scope the fingerprint listed both functions as CHANGED). The original's latent dangling reference (`Node& player` into `profile_.children`) is kept as it is, and noted in the file.
- **Loading, missions**: the load modes, log codes, generic actions of the manhole shortcut, the banner kinds and phases, the letters' mission and items (`kLettersMission` 18, `kLetterItemType` 0x218, `kLetterCount` 7), the achievements' indexes and the sound items have names; `kMacroMapSectorNone` (20) is in `Mission.h`. `LoadingManager::loaderStatus` replaces a local `status`.
- **Shapes that stay on purpose** (each with a comment): the `m_NoEllipseCine ? 6 : 5` argument of `SynchroLoading::load`, the ternary of `MissionManager::displayUpdate` and the chained assignments of the mission manager's `stateReset`, `validate` and `reset` (a named local or an if chain changed the code).

Checks: every function of the 12 sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 69, 22, 21, 73, 17, 14, 13, 186, 93, 71, 68 and 38 functions equal, none differing), `cleanup_fingerprint.py compare` over the whole project against the snapshot of the merge commit: IDENTICAL (863 objects, 28,602 functions); comment preservation `--docs`: nothing lost (the type words and class hashes that became constants are in `comment-preservation-allow.txt`); names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; `debug_switches.py check`; text regress (save, load, mission, continue, ressources, sequencer, door_async, flow, dialogs, credits, ending, death, rebirth, survival, hud_reset: see the 4.7 totals).

#### 4.7c, the merge commit: `DeveloperMenus`, `MainMenu`, `MenuControls`

15 files of `Rabbids/UserInterface/Menus` (headers and sources) became 5; with `MainMenu.h`, `MainMenuOptions` and `MainMenuSlots`, which only keep their names, the folder went from 18 files (4,567 lines) to 8 (4,498). What the merge showed:

- **No file of the batch is built with `-ffp-contract=off`** (the compile database), so no group is mixed, and no target is case-only.
- **The tool's clash report was one identical block**: the developer, cheat and debug menus each had `kWhite`, `kSelected`, and the cheat and debug menus had `modes()` and `onOff()`. They are one copy each now at the top of `DeveloperMenus.cpp` (6 `removed:` rows); the colour constants' two extra comment hits are in `comment-preservation-allow.txt`.
- **Equal by assembly except for inlining**: `cleanup_asm_compare.py --merged-from` over the three sources: every function equal (31 of `MenuControls`) except 9 of `DeveloperMenus` (`close`, the two `update` and `draw` of the cheat and debug menus, the pause menu's: the menus' own `DebugText::print` and list callees are inlined now; the float mnemonics of the differing lines are `fmov` of the same constants into other registers) and 3 of `MainMenu` (`mapLauncherUpdate`, `profileWaitUpdate`, the constructor: an inlined callee). `__GLOBAL__sub_I_debug_text` is `__GLOBAL__sub_I_DeveloperMenus`.

Gates: build in `engine/build-w4h`: 0 errors, no new warning; names `validate` 0 errors, census check 0 absent, 0 unexpected; comment preservation `--docs`: nothing lost; `check_doc_paths.py` 11 (none new); format, `debug_switches.py check`; text regress (menu, pause, cheat, debug, main, options, keys, mouse: 51 cases): identical.

#### 4.7c, the readability rewrite (one commit)

The 8 files of `Rabbids/UserInterface/Menus` (`DeveloperMenus`, `MainMenu` with its header, `MainMenuOptions`, `MainMenuSlots`, `MenuControls`; headers and sources) went from 4,498 to 5,571 lines (four agents; the register gained 560 `added:` rows and 10 `removed:` rows). By what the worklist asks for:

- **Every item, page, event and button of the menus has a name.** `MainMenu.h` has `PageEvent` (the machine's 21 events: `kEventForward` 6, `kEventBack` 7, `kEventOptions` 0xA ... `kEventBackToStartScreen` 0x1E), `OverlayState`, `Cue` (the sound cues), the HUD players and `kTransitionTime`; `MenuControls.h` has `MenuInputDevice`, the footer buttons' styles and ranks; `DeveloperMenus.cpp` has an item enumeration per page (`PauseItem`, `OptionsItem`, `CheatItem` ... `AiDirectorItem`), the layout floats, the pad masks and the difficulty levels; `MainMenuOptions.cpp` has a row enumeration per options page (`OptionsRow`, `ControllerRow`, `KeyboardMouseRow`, `DisplayRow`, `SoundRow`, `LanguageRow`, `RewardRow`), the text ranks of every label and description, the option defaults, ranges and steps and the action ids the remap table uses; `MainMenuSlots.cpp` has the slot modes and the 20 text ranks of the save screen; `MenuControls.cpp` has the virtual keys, pad masks, the click zones and the popup box. The meanings the traces do not give are `[I]` (docs/deviations.md T358).
- **Cuts**: `MainMenu::displayUpdate` (145 lines) lost its adjustment `switch` to the file-local `displayAdjust`: the compiler inlines it, nothing appears, and the assembly differs in six register names only. The other functions over 100 lines (`MainMenu::MainMenu`, `topUpdate`, `pauseUpdate`, `DebugMenu::pick`, `MainMenu::slotsUpdate`) stay whole: they are the DLL's state table and one switch each, and `slotsUpdate`'s steps need private members of the header.
- **Shapes that stay on purpose** (each with a comment): the colour and style strings (`"0xffffff"`, `"4"`, `"5"`: a named `constexpr` string changed the code, as in 4.7a), the nested ternaries of `DebugMenu::draw`'s title (an if chain changed ten functions; the Ai Director page prints "DIFFICULTY" in the original too), of `slotsShow`'s caption and of the click zone in `rows`, the local tables named `kRows` and `rows` (the compiler's symbol for a local table carries the function's name), the `i32` of `kListFirstRowString` and the right-to-left chain of `MainMenu`'s selections.
- **Duplicate names between the files of the folder**: `MainMenu.h`'s class constants (`kCueMove`, `kHudMenuPlayer`, `kTextYes`...) have the same values as the file-local ones the other agents made before the header was final (`kSlotsCueMove`, `kPlayerMenu`, `kTextOptionOn`...); both are kept, because the class names win inside `MainMenu` members and an unused file-local constant is a new warning.

Checks: every function of the five sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 45, 115, 57 (and `displayUpdate` with six register-name lines), 18 and 31 equal), `cleanup_fingerprint.py compare` over the whole project against the snapshot of the merge commit: only `displayUpdate`; comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; `debug_switches.py check`.

#### 4.7d, the merge commit: `Hud`, `HudElement`, `HudDrc`, `HudLogs`, `FireManager`, `DialogManager`

31 files of `Rabbids/UserInterface/Hud` and the dialogue files (headers and sources) became 10; with `HudBagItem` and `TutorialManager`, which only keep their names, `Hud/` and the dialogue manager went from 37 files (3,948 lines) to 16 (3,827). What the merge showed:

- **No file of the batch is built with `-ffp-contract=off`** (the compile database), so no group is mixed.
- **`Hud` is a case-only target** (the old `hud` source to `Hud.cpp`): merged under a temporary name (`HudMerged`, the four rows of the map edited), renamed with `cleanup_move.py --move` (the comments of `Hud.h`, two docs and the file comment named the temporary name and were corrected by hand).
- **Three clashes the tool reported**: the `event` helper of the HUD's first and reset parts is identical and kept once; the two `number` are different (`std::to_string` in the first part, `formatW(8, 7, "%d", ...)` in the reset and recap parts), so the wide one is `numberWide`; the two `g_methods` of `Dialog` and `DialogManager` are `dialogMethods` and `dialogManagerMethods`.
- **Equal by assembly except for inlining**: `cleanup_asm_compare.py --merged-from` over the six sources: every function equal (24, 56, 45, 36, 28) except four of `DialogManager.cpp` (`dialogPlay`, `DialogManager::update`, `Dialog::play` and `Dialog::update`: callees of the same unit are inlined now; the float instructions of the differing lines are four `fcmp`, three `fcsel` and two `fsub` that only appear on the new side, as the inlined body's).

Gates: build in `engine/build-w4h` (the hubs `Hud.h`, `HudElement.h` and `DialogManager.h`: 150 objects rebuilt): 0 errors, no new warning; names `validate` 0 errors, census check 0 absent, 0 unexpected (3 rows: the dropped `event`, the renamed `number`/`numberWide`); comment preservation `--docs`: nothing lost; `check_doc_paths.py` 11 (none new); format, `debug_switches.py check`; text regress (hud, dialog, subtitle, loot, fire, scanner, minimap, recap, tutorial, crosshair, cctv, gamertag: 107 cases): identical.

#### 4.7d, the readability rewrite (one commit)

The 16 files of 4.7d (`Hud`, `HudElement`, `HudDrc`, `HudLogs`, `FireManager`, `HudBagItem`, `TutorialManager`, `DialogManager`; headers and sources) went from 3,827 to 4,355 lines (three agents; the register gained 233 `added:` rows and 5 `removed:` rows). By what the worklist asks for:

- **The HUD's element ids and FIRe players have names.** `Hud.h` has the six element indexes it lacked (`kLootLogContainer`, `kInfoLogContainer`, `kGamerTagMessage`, `kXpBar`, `kLevelNumber`, `kSpeedUpIcon`), `kCrosshairCount`, `kElementCount`, `kFirePlayerTv` and the rebirth message's states; `Hud.cpp` the FIRe players (`kFirePlayerAsymmetricHud` 0, `kFirePlayerDrcApplication` 1, `kFirePlayerCommander` 2, `kFirePlayerOnlineDrc` 5), the game-flow bits it takes as clear, the cross HUD's slot icons, the pad types and the group of every pad table (`kXboxLeftBumper`..., the Wii U paddle's, the GamePad's and the Wii mote's by analogy: `[I]`) with the icons `Hud::icon` returns; `HudDrc.h` the 19 places of `elements_` (`kSonarWave` to `kOrdering`); `HudElement.h` the flag bits (`kFlagVisible` 1 to `kFlagAlphaToSend` 0x80) and the crosshair's; `HudBagItem` the colour modes and the parts' flag bits; `HudLogs.cpp` the log sizes, the UTF-8 test and the video event; `DialogManager.cpp` the radio's states and items, the flow log's codes, the SCR and EVE stock offsets and the held missions; `TutorialManager.cpp` the tutorial templates.
- **Nothing was cut** (no function over 120 lines but `HudBagItem::iconRank`, 167 lines, a table-shaped switch with no seam: header row and names for the range test).
- **Shapes that stay on purpose** (each with a comment): the colour strings of `HudBagItem` and the event arguments (`"#99FF00"`, `"1"`: a named `constexpr` string changes the code), `i32(kHitScreenFrame)` in a `make_unique` (the constant passed by reference changed the instantiation), the nested ternary of the mounted gun's colour, the `formatW(kNumberSize, kNumberChars, ...)` calls instead of `numberWide(...)` (the helper added labels in the callers), the local `kElements` table's name, `(flags() & ~kFlagFramePlays) | (c ? kFlagFramePlays : 0u) | kFlagFrameToSend` with its parentheses (the unparenthesised form was CHANGED) and `HudElement::update`'s inline compare.

Checks: every function of the eight sources has the same instructions as before (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 67, 56, 24, 36, 45, 28, 27 and 28 equal, none differing), `cleanup_fingerprint.py compare` over the whole project against the snapshot of the merge commit: IDENTICAL (841 objects, 28,536 functions); comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 11 (none new); `tools/format.sh --check`; `debug_switches.py check`.

#### 4.7, the full regress at the end of the four batches

The full text set (648 cases, `ZD_BIN=engine/build-w4h tools/regress.sh --texts -j 2`, isolated save and config folders) on the tree of the rewrite commit `b154534c` (the commits after it are a comment of `MenuControls.cpp` and docs): all identical (`door_async_load` included) except one: `player_ui_census` printed 379 `dps_` names instead of 378, because the rewrite's comment in `MenuControls.cpp` quoted `"dps_mainmenu_item"` and `tools/check_player_ui.py` counts the quoted literals of the sources; the comment no longer quotes it (commit `4ffa1b91`, a comment-only change: the project's fingerprint is IDENTICAL again) and the case is identical on its own. The full render set (256 cases): all pass, with no pixel above the tolerance in most and a few differing pixels below the threshold of 300 in 33, the same ones as the 4.6 run (`inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `zombie_stuck_reach` 269, `minimap_pip_arrow` 260, `safehouse_navmesh` 227, `scanner_mask` 220, `zombie_hair_band` 137, `bunker_doctor_streamed` 131, `ravens_arms_cloud_miss_mask` 96, `water_visual_crypt_90` 40, `nursery_water` 34, `rnm_leaves` 32, `cinematic_blink_open` 28 and the smaller ones): the baselines' age, not 4.7. `cleanup_output_contract.py check --logs out/regress/new --against out/regress/base` over the full log set: 309 regexes matched, 0 drifted, 0 new static anchors; `check_doc_paths.py` 11 (none new); format, the 42 tool tests, `debug_switches.py check`.

Totals of the four batches (counted over the folders' headers and sources): 4.7a 34 files (3,424 lines) to 12 (3,300) and 12 files rewritten (3,300 to 3,780); 4.7b 29 files (6,299) to 19 (6,277) and 19 files rewritten (6,277 to 7,270); 4.7c 18 files (4,567) to 8 (4,498) and 8 files rewritten (4,498 to 5,571); 4.7d 37 files (3,948) to 16 (3,827) and 16 files rewritten (3,827 to 4,355). The register gained 163 + 328 + 560 + 233 `added:` rows and the `removed:` rows named above; the four rewrite commits are in `.git-blame-ignore-revs`.

#### 4.8a, the merge commit: the GamePad apps (`DrcSmallApps`, `APPMashing`, `APPQuestItems`, `APPDigicode`, `AppDoorPicking`, `DRCApplication`, `APPGameManual`, `MissionRecap`, `APPNotebook`, `APPAim`, `AppAimScan`, `AppAimScanner`, `AppAimScannerHud`, `AppInventory`, `AppInventoryItems`)

51 sources of `Rabbids/UserInterface/GamePad` (and its `AppAim/` and `AppInventory/`; headers and sources) became 17 files plus the headers that only keep their names. What the merge showed:

- **No file of the batch is built with `-ffp-contract=off`** (the compile database), but five old files carry a file-level `#pragma clang fp contract(off)` (`app_aim_scan`, `app_aim_scan_target`, `app_aim_scanner`, `app_aim_view`, `app_inventory_add`); the pragma stays with its part and the assembly compare, which compiles every old file with its own text, finds no float instruction that differs (0 float mnemonics among the differing lines of any function), so no group is split.
- **The tool's clash report was identical blocks**: `kPlayer` (`DrcSmallApps`, `APPGameManual`, `MissionRecap`, `APPNotebook`: the same player number in every part) and `ranges` (`AppDoorPicking`) are kept once (7 `removed:` rows of the register).
- **Equal by assembly except for inlining**: `cleanup_asm_compare.py --merged-from` over the 15 sources: every function equal (59, 18, 26, 53, 25, 42, 64, 45, 35, 50 ...) except `APPAim::scanUpdate` (a callee of the same unit is inlined now), seven of `AppInventory` (`load`, `slotPut` and five script natives: the vtable and the globals are addressed through the page instead of the GOT), two of `AppDoorPicking`, `APPGameManual::update` and two of `APPNotebook` (inlined callees); none has a differing float instruction. The 19 objects outside the merged files whose function multiset changed (callers of a merged function: `Library`, `GameManager`, `PlayableActorInventory`, `HudDrc`, ...) have 0 differing assembly lines.
- **Case-only targets**: none in this batch (`MiniMap` is one of 4.8b).

Gates: build in `engine/build-w4i`: 0 errors, no new warning; names `validate` 0 errors, census check 0 absent, 0 unexpected; comment preservation `--docs`: nothing lost; `check_doc_paths.py` 13 misses not in the baseline, the same 13 as at the parent commit (docs of the plan); format; `debug_switches.py check`.

#### 4.8a, the readability rewrite (one commit)

The 28 files of 4.8a (the 16 sources and their headers: `APPAim`, `AppAimScan`, `AppAimScanner`, `AppAimScannerHud`, `DrcSmallApps`, `AppInventory`, `AppInventoryItems`, `APPMashing`, `APPQuestItems`, `APPDigicode`, `AppDoorPicking`, `DRCApplication`, `APPGameManual`, `MissionRecap`, `APPNotebook`, `APP_CCTV`) went from 11,037 to 13,217 lines (seven agents; the register gained 861 `added:` rows and 11 `removed:` rows). By what the worklist asks for:

- **Every code, id and layout number of the apps has a name.** `DRCApplication.h` holds what every app shares (`kScreenDone`, `kScreenReady`, `kScreenOpening`, `kScreenShown`, `kScreenClosing`: the bits of `flags_`; `kStatusOff` to `kStatusOpening`: the values of `m_status`; `kKeyGuideSlots`, `kKeyGuideActionClose`, `kKeyGuideActionCarouselC` / `V`), and the apps use them (`APPDigicode`, `AppDoorPicking`, `APPMashing`, `APP_CCTV`); `APPAim.h` the sight's modes (`kModeSniper`, `kModeBinocular`, `kModeScanner`); `APPNotebook.h`, `APPGameManual.h`, `APPQuestItems.h` and `MissionRecap.h` the touch zone `kNoZone`. In the sources: the item types of the inventory and the quest items (`kItemHandgun` ... `kItemLetterOfDee`, `kWeaponType...`, `kAmmunition...`, `kDocument1F9` ... `kDocument217`), the scanner's target icons and text ranks (`kTargetIcon...`, `kText...`), the tag frames and HUD progress values of the scan, the menu actions (`kMenuActionCancel` 0x119, `kKeyEscape`), the touch flags, the sound items, the FIRe players, the formatW buffer sizes, the screen layout (`kScreenOffsetX`, `kScreenWidth`...), the scroll and zone geometry of the notebook, the recap and the quest items, and `AppInventoryItems`' `HotkeyWord`. The DLL's own value tables (the key guide's glyph switch, the label ranks, `countOf`'s case list, the scanner's item-icon table) keep their numbers with a header row and per-row comments. The snake_case leftovers are gone: the `g_methods` tables are `inventoryMethods`, `notebookMethods`, `gameManualMethods`, `cctvMethods`; `ranges` is `kPinRanges`; `kTexts`, `kTitles`, `kNames`, `menuText7` and `fixed2` are named for what they hold. The meanings the traces do not give are `[I]` (docs/deviations.md T358).
- **Cuts**: none. `APPAim::scanUpdate` (about 340 lines), `APPAim::targetTest`, `APPAim::display`, `APPNotebook::update` (310 lines), `APP_CCTV::screenRefresh` and the rest stay whole: every cut that was tried (candidate gathering and tail of `scanUpdate`, the notebook's nine steps, two cuts of `screenRefresh`) changed a compare instruction, the order of a call or the instantiation of a `std::vector` helper, and was reverted with a comment where the whole function is kept (the notebook's cut also needed `always_inline` and still turned a `ccmp` into a `cbz`).
- **Shapes that stay on purpose** (each with a comment): `i32(kPlayer)` / `i32(kGamePadHudPlayer)` in the `make_unique<HudElement>` calls (a `u32` constant passed by reference changed the instantiation), `APPQuestItems::remove`'s own switch over the document types and `AppInventory`'s `countOf` switch (a helper or a shared test changed the code), the `state` ternary of the scan's tag (an if chain changed it), the `kItems` table inside `APPMashing::update`, `i64(0xFFFFFFFFu)` sound flags.

Checks: every function of the 16 sources has the same instructions as in the merge commit (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 59, 10, 18, 26, 53, 78, 25, 42, 64, 45, 43, 35, 64, 50, 68 and 62 functions equal, none differing), `cleanup_fingerprint.py compare --by-function` over `Rabbids/UserInterface/` against the snapshot of the merge commit: IDENTICAL (68 objects, 1,812 functions); comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 13, the same as the parent; `tools/format.sh --check`; `debug_switches.py check`.

#### 4.8b, the merge commit: `AppInventoryDrag`, `AppInventoryKeys`, `AppInventoryScreen`, `DRCManager`, `DrcManagerApps`, `APPMacroMap`, `AppMacroMapScreen`, `MiniMap`, `MiniMapPlaces`, `MiniMapIcons`, `AppMountedWeapon`, `AppMountedWeaponFire`, `APPWorkbench`

45 sources of `Rabbids/UserInterface/GamePad` (its `AppInventory/`, `DrcManager/`, `MacroMap/`, `MiniMap/`, `MountedWeapon/` and `Workbench/`) became 13 files plus the headers and `DrcManagerCarousel`, `AppWorkbenchPerks` and `AppMacroMapTables.h`, which only keep their names. What the merge showed:

- **The hub header was not merged**: `DRCManager.h` (105 includers) only moves; its three sources merged into `DRCManager.cpp` and the four small apps' sources into `DrcManagerApps.cpp`, so no include of any file changed (0 files rewritten by the tool) and the batch built once. No file of the batch is built with `-ffp-contract=off`, and none holds a `#pragma clang fp contract`.
- **`MiniMap` is a case-only target** (the old `minimap` source to `MiniMap.cpp`): merged under a temporary name (`MiniMapMerged`, the three rows of the map edited), renamed with `cleanup_move.py --move`, the comments naming the temporary name corrected by hand.
- **The tool's clash report was identical blocks**: `isWeapon` (`AppInventoryDrag`), `resolve` (`MiniMapIcons`) and `kPlayer` (`APPWorkbench`) are kept once. One clash the tool did not report: the door and exit part of `MiniMapPlaces` has its own `signedAngle` (0x10300540, a different expression shape from the one in `Rabbids/Math/Matrix.h`, which another part includes): it is `signedAngleOfSight` now (a `removed:` and an `added:` row).
- **Equal by assembly except for inlining**: `cleanup_asm_compare.py --merged-from` over the 13 sources: every function equal except 7 script natives and `stateRestore` of `APPMacroMap` (the vtable and globals addressed through the page), `APPMacroMap::input` and `APPWorkbench::update` (one line), `MiniMap::cameraUpdate`, `floorsUpdate`, `exitsUpdate` and `markersUpdate`, `AppMountedWeapon::shownPhase` and `firingUpdate`, `DRCManager::closeButtonInput` and two natives (a callee of the same unit is inlined now, or the same instructions are scheduled differently). In `cameraUpdate` the inlined callee brings its own `fmadd`/`fsub`; the counts of `fmul` and `fadd` do not change (nothing got fused that was not), and in `exitsUpdate` every float mnemonic count is the same on both sides. The 4 objects outside the merged files whose function multiset changed (`Library`, `SaveManagerPlayer`, `AppInventory`, `AppWorkbenchPerks`) have 0 differing assembly lines.

Gates: build in `engine/build-w4i`: 0 errors, no new warning; names `validate` 0 errors, census check 0 absent, 0 unexpected; comment preservation `--docs`: nothing lost; `check_doc_paths.py` 13 (the same as the parent); format; `debug_switches.py check`; text regress (minimap, macro, mounted, workbench, drc, inventory, safehouse map, player_ui): see the 4.8 totals.

#### 4.8b, the readability rewrite (one commit)

The 21 files of 4.8b (the 15 sources and the headers `DRCManager.h`, `MiniMap.h`, `APPMacroMap.h`, `AppMacroMapTables.h`, `APPWorkbench.h`, `AppMountedWeapon.h`) went from 10,753 to 13,154 lines (eight agents; the register gained 890 `added:` rows and 7 `removed:` rows). By what the worklist asks for:

- **The DRC manager, the maps and the workbench have their numbers named.** `DRCManager.h` (the hub: 105 includers, 643 lines) has the tutorial states (`kTutorialIdle` to `kTutorialDone`, `kTutorialSlots`, `kSonarTutorialSlot`) and the mounted weapon's application type (`kMountedWeaponApplication`), and its outdated comment of the audit (the macro map's travel close, 0x102ACCF0) is fixed; `DRCManager.cpp` the application types (`kHackApplication`, `kMissionRecapApplication` ... `kGameManualApplication`), the FIRe players, the trace shifts and the event masks. `MiniMap.h` has `kFloorIndexNone` and `kFloorSlots`; `MiniMap.cpp` and `MiniMapIcons.cpp` the bits of `state_` (`kStateClose` ... `kStateMinimapCurrent`), the zone and trust rectangles and the sonar's sound items; `MiniMapPlaces.cpp` the door frames, the exits' text and the dangers' map edges. `AppMountedWeapon.h` has the gun's bones (`kCameraBone`, `kRootBone`, `kBarrelBone`, `kMuzzleBone`, `kCartridgeBone`) and `kAmmunitionItemType`; `AppMountedWeaponFire.cpp` the shot's shake, noise and particle numbers. `APPWorkbench.h` has `kCarouselIcons`, `kStripWeapons`, `kButtonCount`, `kZoneNone`; `APPWorkbench.cpp` the kit types, the weapon types of `carouselIndex` as an enumeration (`CarouselRow`) and the strip's frames; `AppWorkbenchPerks.cpp` the perks, states, kit icons and weapon ranks. `AppMacroMapTables.h` keeps every value and gets a header row per table and the level names as comments; `AppMacroMapScreen.cpp` the eight stick directions, the drag and inertia constants and the popup's frames. The inventory's drag, keys and screen files name the notices, the touch flags, the zone fractions and the key guide's slots and actions; `DrcManagerCarousel.cpp` the strip frames, tap edges, slide and fade rates. The snake_case leftovers are gone: `g_methods` is `drcManagerMethods`, `macroMapMethods`, `miniMapMethods`; `make`, `show` and `hexf` of the file-local helpers are `makeOnce`, `setVisible` and `floatFromBits`; `kDefs` is `kDefinitions`. The meanings the traces do not give are `[I]` (docs/deviations.md T358).
- **Cuts**: none (no function of the batch is over 120 lines except `AppInventory::screenUpdate` (about 330), `APPMacroMap::input` (about 270), `MiniMap::sonarUpdate` (about 225), `objectivesUpdate`, `screenKeys`, which need private members of their headers for any step and stay whole with a comment).
- **Shapes that stay on purpose** (each with a comment): the nested ternaries of the objective and arrow icon frames and of the exits' text alignment in `MiniMapIcons.cpp` and `MiniMapPlaces.cpp`, of `lootClose`'s trace text and `buttonReleased`'s zone in `DRCManager.cpp`, of the backpack size frame in `AppInventoryScreen.cpp` and the weapons' count mode (an if chain or a helper changed the code), `i32(kHudPlayer)` in the `make_unique` calls, the popup content element written out in `AppMacroMapScreen.cpp` (the helper moved a load), the `{0.5f, 0.5f, 0.0f}` centre as a literal at each call, the door frame expression `((flags >> 6) & 1) * 2 | 1`.
- **Class constants over file-local ones**: the apps use `DRCApplication.h`'s `kScreen*`, `kStatus*` and `kKeyGuide*` (4.8a) instead of bare bit numbers; the state bits of `MiniMap` are file-local in `MiniMap.cpp` and `MiniMapIcons.cpp` under the same names and values (a header constant of the same name would win inside the class's members, so they can be unified later), and `kNoFloorIndex` of `MiniMapIcons.cpp` equals `MiniMap::kFloorIndexNone`.

Checks: every function of the 15 sources has the same instructions as in the merge commit (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 14, 16, 16, 67, 12, 25, 62, 13, 54, 16, 29, 42, 11, 78 and 17 functions equal, none differing), `cleanup_fingerprint.py compare --by-function` over `Rabbids/UserInterface/` against the snapshot of the merge commit: IDENTICAL (44 objects, 1,792 functions); comment preservation `--docs`: nothing lost (two bone hashes that became one constant each are in `comment-preservation-allow.txt`); names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 13, the same as the parent; `tools/format.sh --check`; `debug_switches.py check`.

#### 4.8, totals

`Rabbids/UserInterface/GamePad` went from 96 sources (22,093 lines with their headers) to 50 files (26,376 lines): 4.8a merged 51 sources into 17 targets plus the headers that keep their names, and rewrote 28 files (11,037 to 13,217 lines); 4.8b merged 45 sources into 13 and rewrote 21 files (10,753 to 13,154 lines). The register gained 861 + 890 `added:` rows and 11 + 7 `removed:` rows (and 7 + 5 + 1 for the merges' identical helpers and the one rename). The 4.8 rewrite commits are in `.git-blame-ignore-revs`.

#### 4.8, the full regress at the end of the two batches

The full text set (648 cases, `ZD_BIN=engine/build-w4i tools/regress.sh --texts -j 2`, isolated save and config folders) on the tree of the rewrite commit `806699a8` (4.8b; the commits after it hold only docs and the blame-ignore list): all identical (`door_async_load` and `player_ui_census` included). The full render set (256 cases): all pass, with the same few differing pixels below the threshold of 300 as the 4.7 run (`inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `zombie_stuck_reach` 269, `minimap_pip_arrow` 260, `safehouse_navmesh` 227, `scanner_mask` 220, `zombie_hair_band` 137, `bunker_doctor_streamed` 131, `ravens_arms_cloud_miss_mask` 96 and the smaller ones): the baselines' age, not 4.8. `cleanup_output_contract.py check --logs out/regress/new --against out/regress/base` over the full log set: 309 regexes matched, 0 drifted, 0 new static anchors; `check_doc_paths.py` 13 (the same as the parent); format, the 42 tool tests, `debug_switches.py check`.

### Wave 5 (2026-11-17): the engine's merges: in progress (`LyN/MotionLibrary`: 5.1a to 5.1d, done; `LyN/Motion`, `Physics`, `Dynamics`, `CollisionObject`: 5.2, done; `LyN/K3D`, `Camera`, `RenderParams`, `Particles`: 5.3)

The brief: [merge-worklist.md](merge-worklist.md) section 5.1, a merge commit and a readability-rewrite commit per batch, each with the function-level fingerprint and the regress. Tooling: `tools/cleanup_merge.py` reads any `namespace X {` block now (`LyN::MotionLibrary`), spells includes of `LyN/` modules without the `LyN/` (the include root `src/LyN`) and writes "wave 5" in the file comment and the CSV note.

#### 5.1a, the merge commit: `Body`, `Math`, `RigidBody`, `MotWorld`, `Polytope`, `PolytopeContacts`, `CollideTriangle`, `CollideBox` (`Broadphase` only keeps its name)

47 sources of `LyN/MotionLibrary` (headers and sources; 4,268 lines) became 17 files (4,129 lines; the lines that went are repeated includes and the triangle's two tables that the box and hull routines both had: `kTriangleIndices`, `kTriangleEdges`, kept once: 2 `removed:` rows). What the merge showed:

- **Every file of the module is built with `-ffp-contract=off`** (the compile database; all 29 groups of 5.1 are uniform), so no group is mixed and no split by flag was needed. The merged units therefore have no fused multiply-add on either side of the compare.
- **`Polytope` is two files, not one** (the map had one of 953 lines, over the soft cap of 900): `Polytope` (the polytope types, the SAT queries, the clipping, the box polytope) and `PolytopeContacts` (the contact generation over a SAT result and the segment queries); `polytope_segment` includes `polytope_contacts`, and both use `polygon_clip`, so the clip goes with the types. The CSV rows say so.
- **Case-only targets** (`Body.cpp`/`Body.h`, `Math.h`, `Polytope.cpp`/`Polytope.h`: the old `body`, `math` and `polytope` are the same files to macOS) were merged under a temporary name (`Body`, `Math`, `Polytope`: the map's rows edited) and renamed with `cleanup_move.py --move`; the comments naming the temporary name and the "Folded together" lists (the path rewrite had renamed the old files in them) were restored by hand.
- **The hub `Body.h`** (46 includers) and `Math.h` (the old `math` and `v4`: 27 and 25) were merged first and built alone: 143 objects rebuilt, `Body.cpp` equal by assembly (33 functions). `MotWorld.h` puts `WorldDesc` before `World` (the type before its first user).
- **Equal by assembly** (`cleanup_asm_compare.py --merged-from`, old files at the parent commit): `Body` 33 functions, `Polytope` 8, `PolytopeContacts` 8, `CollideTriangle` 9, `CollideBox` 3, `MotWorld` 45, `Broadphase` 24, all equal; `RigidBody` 39 equal and 3 differ (`applyImpulse`, `updateInertia`, `integrate`): a callee of the old `Rotation` source (`bl` 1 to 0 in the first two) is inlined now that it is in the same unit, and the compiler packs more of the float pairs (`fmul.2s`/`fmul.4s` for scalar `fmul`); no fused instruction on either side, the same operations in the same order, none disappeared. The callers outside the merged files (`collideMeshHull`, `collideMeshCapsule`, `Spherical::setupRows`, `collideCapsuleHull`, `physics_body`) are equal.

Gates: build in `engine/build-w5a`: 0 errors, no new warning; names `validate` 0 errors, census check 0 absent, 0 unexpected (2 `removed:` rows); comment preservation `--docs`: nothing lost; `check_doc_paths.py` 13 (the same as the parent); format; `debug_switches.py check`; the 42 tool tests; text regress: `motion`, `physics`, `ragdoll`, `zone`, `safehouse_collision`, `sas1_collision` identical.

#### 5.1a, the readability rewrite (one commit)

The 17 files of 5.1a (`Body`, `Math`, `RigidBody`, `MotWorld`, `Polytope`, `PolytopeContacts`, `CollideTriangle`, `CollideBox` and `Broadphase`; headers and sources) went from 4,129 to 5,042 lines (five agents; the register gained 97 `added:` rows and 22 `removed:` rows: the renamed file-local helpers and members). By what the worklist asks for:

- **Every number of the code has a name.** `Body.h` has the proxy's `kUnboundedExtent`, `kMovableBit`, `kSleepStateMask`, `kNoIslandSlot` and `Material::kDefaultFriction`; `Body.cpp` the default shape density, entry flags and the identity tolerance; `RigidBody.cpp` the proxy state masks (`kStateHighNibbleMask`, `kStateKeepForAsleep`, `kStateKeepForReadyToSleep`), the sleep states, the angular-speed and determinant tolerances and the huge-inertia scale; `Polytope.h` `kPolytopeNoSeparation` (-FLT_MAX) and the box's point, face and edge counts; `Polytope.cpp` the face bias (`kFaceBiasScale`, `kFaceBiasOffset`), the SAT result types (`kSatFaceOfA` ... `kSatSeparated`) and the clip epsilons; `PolytopeContacts.h` the segment features (`kSegmentFirstEndFeature`, `kSegmentSecondEndFeature`, `kFeatureFaceMask`); the contact files the keys (`kConvexKey`), the feature-id layouts, the edge-parallel and crossing limits and the box's side-plane counts. The layout of the hull-triangle routine's feature ids is `[I]` (docs/deviations.md T358). The enumerations of flag bits in `Body.h` keep their values (the enumerators are the names).
- **Locals and parameters are words** (`record`, `manifold`, `owningWorld`, `frameA`, `lengthSquaredA`...); the exe's Eberly names (`a`, `b`, `e`, `c`, `f`) are mapped in a legend comment; the scalar copies of the hull-triangle routine are `...Scalar` now (`rotateScalar`, `faceContactsScalar`); the one private member renamed is `RigidBody::centerOfMass_` (was `com_`).
- **Cuts**: none. `collideTriangleCapsule` (about 330 lines) and the other long functions of the module stay whole: a cut changes the helpers' inlining for no gain, and the module is built with `-ffp-contract=off`.
- **Shapes that stay on purpose** (each with a comment): the nested ternaries of `CollideBox.cpp` (`incidentQuad`, `boxFaceAlong`, `boxFacePlane`: a helper changed `collideBoxCapsule`), the component ternary of `RigidBody::applyImpulse`, `mass_ = inverseMass_ = 0` of `sumMass`, and the literal `std::bit_cast<f32>(0x3A83126Fu)` in `PolytopeContacts.cpp` (a name, as a constant or as a local, changed the registers of `segmentAxis`, which inlines it). The merge tool's misplaced class comments of `Body.h`, `Polytope.h`, `PolytopeContacts.h`, `CollideTriangle.h` and `RigidBody.cpp` were moved to their classes.

Checks: every function of the nine sources has the same instructions as in the merge commit (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 33, 42, 45, 8, 8, 6, 3 and 24 functions equal, none differing; `CollideTriangle.cpp` lists the three renamed helpers as only before / only after), `cleanup_fingerprint.py compare --by-function --scope MotionLibrary` against the snapshot of the merge commit: IDENTICAL (78 objects, 907 functions), and the whole-build compare: IDENTICAL (783 objects); comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 13 (the same as the parent); `tools/format.sh --check`; `debug_switches.py check`.

#### 5.1b, the merge commit: `CollideConvex`, `CollideMesh`, `CollideSphere`, `Narrowphase`, `Contacts`, `Gjk`

46 sources of `LyN/MotionLibrary/Collision` (headers and sources; 2,902 lines) became 12 files (2,717 lines; the lines that went are repeated includes and the narrowphase's `masks` helper, which the record part and the overlap part both had: kept once, a `removed:` row). What the merge showed:

- **Every file of the group is built with `-ffp-contract=off`** (the compile database); the tool called `gjk_box_segment` unflagged (a wrong report: it is on the CMake list), so no group is mixed.
- **Case-only targets** (`Narrowphase.cpp`/`.h`, `Gjk.cpp`/`.h`: the old `narrowphase` and `gjk` are the same files to macOS) were merged under a temporary name (`NarrowphaseMerged`, `GjkMerged`) and renamed with `cleanup_move.py --move`; the "Folded together" lists (the path rewrite had renamed the old files in them) and the docs that named the temporary name were restored by hand.
- **Parts in different namespaces.** The old `gjk_simplex` source is in `LyN::MotionLibrary::Gjk`, the other three sources of `Gjk.cpp` in `LyN::MotionLibrary`; the tool used the first part's namespace for all of them and the build failed to link (`gjkHullPoint` ended up in `Gjk::`). `Gjk.cpp` closes and opens the namespace between the simplex part and the others; `cleanup_merge.py` now does the same for every part whose namespace differs from the one before it.
- **Types before their users in two headers**: `Contacts.h` puts `ManifoldPoint` and `Manifold` before `ContactRecord` (the old `contact_record` header included `manifold`), `Narrowphase.h` forward-declares `CollisionPair` for `collideShapes`.
- **Equal by assembly** (`cleanup_asm_compare.py --merged-from`, old files at the parent commit): `CollideConvex` 9 functions, `CollideSphere` 4, `Contacts` 16, all equal; `CollideMesh` 6 equal and 4 differ (the mesh routines: the patch filter of the old `mesh_patch_filter` source is inlined now; no float mnemonic changes but `fadd 1>1`), `Narrowphase` 41 equal and 2 differ (`removeBody`, `run`: branches and calls of inlined helpers, no float operation), `Gjk` 12 equal and 2 differ (`Gjk::solve` and the lambda of `solve4`: the same 32 `fadd`, 121 `fmul`, 58 `fsub` and 10 `fdiv`, the divisions packed four wide after the simplex solver and the routines share a unit; no fused instruction either side). The callers outside the merged files (`World`, `contactsCapsule`, `overlapShapes`, `motion_pairs`) are equal.

Gates: build in `engine/build-w5a`: 0 errors, no new warning; names `validate` 0 errors, census check 0 absent, 0 unexpected; comment preservation `--docs`: nothing lost; `check_doc_paths.py` 13 (the same as the parent); format; `debug_switches.py check`; the tool tests; text regress `motion`, `physics`, `ragdoll`, `zone`, `safehouse_collision`, `zombie_contact`, `door_push` identical.

#### 5.1b, the readability rewrite (one commit)

The 12 files of 5.1b (`CollideConvex`, `CollideMesh`, `CollideSphere`, `Narrowphase`, `Contacts`, `Gjk`; headers and sources) went from 2,717 to 3,014 lines (three agents; the register gained 25 `added:` rows and 1 `removed:` row). By what the worklist asks for:

- **Every number of the code has a name.** `Gjk.h` has the box feature's bits and nibble masks (`kBoxFeatureXNegative` ... `kBoxFeatureZMask`); `Gjk.cpp` the solver's small-lane limit; `Narrowphase.cpp` the shape type mask, the heightfield type, the asleep state and the overlap pair's shift; `Contacts.h` the contact key's halves (`Contact::kPatchMask`, `kTriangleShift`) and `Manifold::kMaxPoints`; the collide files the convex key (`kConvexKey`), the feature-id mask, the GJK iteration limits, the patch filter's tolerance and the mesh key's shift. No constant is `[I]`.
- **Locals and parameters are words** (`simplex`, `direction`, `shapePair`, `capsuleA`, `lengthSquaredA`...; the exe's Eberly letters are mapped in a legend comment); the two moved class comments (`GjkResult` to `runGjk`, `FilterMasks` to `collisionFilter`, the manifold's to `Manifold`) are with their code.
- **Cuts**: none. `collideCapsuleCapsule` (about 170 lines), `solve4` (110), `mprOverlap` and `NarrowPhase::collide` (80 each) stay whole with a comment.
- **Shapes that stay on purpose** (each with a comment): FLT_EPSILON in `collideCapsuleHull` as the inline `std::bit_cast<f32>(0x34000000u)` (a named constant changed the branch layout: 70 differing lines), the nested ternaries of `collideSphereBox` (an if chain changed it) and of `Gjk.h`'s `TriangleSide::along` and the box feature flips (they compile the same, so they stay), the four mesh routines' repeated steps (unshared).

Checks: every function of the six sources has the same instructions as in the merge commit (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 9, 10, 4, 43, 16 and 15 functions equal, none differing: the six that differed from the old files by inlining in the merge are the same as in the merge commit), `cleanup_fingerprint.py compare --by-function --scope MotionLibrary` against the snapshot of the merge commit: IDENTICAL (63 objects, 902 functions), and the whole-build compare: IDENTICAL (768 objects); comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 13 (the same as the parent); `tools/format.sh --check`; `debug_switches.py check`.

#### 5.1c, the merge commit: `Overlaps`, `JointSpherical`, `Constraint`, `JointRows`, `Sweeps`, `ContactQueries`, `ContactMeshQueries`

48 sources of `LyN/MotionLibrary` (`Collision/` overlaps, `Joints/`, `Queries/` sweeps and contacts; headers and sources; 3,686 lines) became 14 files (3,506 lines; the lines that went are repeated includes). What the merge showed:

- **Every file of the group is built with `-ffp-contract=off`** (the compile database: 63 files of the module, all flagged) and every part is in `namespace LyN::MotionLibrary` (no nested one), so no group is mixed and no namespace switch was needed. No `CLASH?`: no two parts define the same helper.
- **`Constraint` is a case-only target** (the old `constraint` source and `Constraint`): merged as `ConstraintMerged` and renamed with `cleanup_move.py --apply --move`; the comments and the "Folded together" lists were restored by hand (`restore_names` from the dry run's lines). The other six targets do not collide with a source.
- **Types before their users in three headers**: `Sweeps.h` puts `AdvanceOut` and the conservative advance (the old `conservative_advance`) before `sweepConvex` (the old `sweep_convex`, which names `AdvanceOut`); `Overlaps.h` puts `MeshOverlapFilter` before the two mesh routines that take it; `ContactQueries.h` puts `CastMotion` before `boxAgainstFace`. Whole blocks moved with their comments.
- **Equal by assembly** (`cleanup_asm_compare.py --merged-from`, old files at the parent commit): `JointSpherical` 10 functions, `JointRows` 41 and `ContactMeshQueries` 22, all equal; `Overlaps` 16 equal and 1 differs (`overlapMeshBox`: the stack frame and registers only, no float mnemonic changes, the same calls); `Constraint` 30 equal and 4 differ (the two joints' constructors, the call of the base constructor inlined: `bl` 1 to 0); `Sweeps` 55 equal and 1 differs (`CcdPass::casts`: two calls inlined, `bl` 3 to 1, and their float operations are in it now: `fadd` 33 to 43, `fmul` 52 to 59, `fsub` 0 to 4, `faddp` 5 to 0 (packed into `fadd`); no fused instruction either side, no function disappeared); `ContactQueries` 30 equal and 4 differ (`contactsBox`, `contactsSphere`, `contactsCapsule`, `runContactQuery`: their callees `contactsSphereMesh`, `contactsCapsuleMesh`, `contactsBoxTriangle` of `ContactMeshQueries` and the round contact are in other units no more, so the compiler inlines them: `bl` 16 to 18 / 2 to 1 / 12 to 8, the float operations of the inlined routines appear in the callers; none fused). The callers outside the merged files (`Narrowphase`, `MotWorld`, `Body`, `RigidBody`, `Joint`, `mtn_constraint`, `physics_body`, `physics_shape`, `Queries`, and the sources of 5.1d that include the changed headers) are equal (0 differing lines).

Gates: build in `engine/build-w5b`: 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope MotionLibrary`: LISTED (judged by the assembly compare above); names `validate` 0 errors, census check 0 absent, 0 unexpected; comment preservation `--docs`: nothing lost; `check_doc_paths.py` 13 (the same as the parent); format; `debug_switches.py check`; the 42 tool tests; text regress `motion`, `physics`, `ragdoll`, `zone`, `safehouse_collision`, `sas1_collision`, `zombie_contact`, `door_push` identical.

#### 5.1c, the readability rewrite (one commit)

The 14 files of 5.1c (`Overlaps`, `JointSpherical`, `Constraint`, `JointRows`, `Sweeps`, `ContactQueries`, `ContactMeshQueries`; headers and sources) went from 3,506 to 4,043 lines (four agents; the register gained 38 `added:` rows and 3 `removed:` rows). By what the worklist asks for:

- **Every number of the code has a name.** `Overlaps.cpp` has the shape type mask and the type numbers of the pair dispatch (`kShapeTypeMask`, `kSphereType` ... `kMeshType`), the parallel-segment and rotation epsilons; `JointSpherical.cpp` the near-zero and tiny-swing limits, the quarter turn and the ellipse's Newton step limit; `Constraint.h` the hinge's default limits and motor bound (`HingeDesc::kDefaultLimit`, `kDefaultMaxVelocity`); `JointRows.cpp` the orientation motor's gain and turn; `Sweeps.h` the skin width, the growth limit, the no-hit time, the iteration limits and the whole-shape sub-index (`kSweepSkinWidth`, `kSweepGrowthLimit`, `kSweepNoTime`, `kSweepMaxIterations`, `kGjkMaxIterations`, `kWholeShapeSubIndex`); `Sweeps.cpp` `kNoTriangle` and `kNoHitDistance`; `ContactQueries.h` the most contacts a query returns, the box's edge count and the GJK limit; the other contact files the apart distance, the corner count and the face-search start. The two hinge defaults and the orientation motor's two factors cite the addresses the old comments gave (0xCB3800 and 0xCB3990 are not told apart: the comment keeps both). No constant is `[I]`.
- **Locals and parameters are words** (`record`, `entryA`, `radiusX`, `segmentsDot`, `sideA`...); the exe's Eberly letters of `capsuleCapsule`, `conservativeAdvance` and the ellipse routines are mapped in a legend comment; the two merged comments of `Overlaps.h` that read "Overlaps.h / Overlaps.h" after the merge name the routines now, and each part's leading comment is on its own class or routine (`HingeDesc` and `Hinge`, `AdvanceOut` and `conservativeAdvance`, `sweepConvex`). Renamed private member: `CcdPass::stepTime_` (was `h_`); renamed file-local struct members: `MassFrame::rotation`, `MassFrame::centreOfMass`.
- **Cuts**: none. `capsuleCapsule`, `overlapMeshBox`, `overlapMeshSphere`, `overlapTriangleBox`, `Spherical::clampedTarget`, `Spherical::setupRows`, `Hinge::setupRows`, `addOrientationMotor`, `CcdConstraint::setupRows`, `segmentAgainstFace`, `sweepMesh`, `CcdPass::casts`, `contactsSphere`, `contactsCapsule` and `contactsBox` each mirror one exe routine and stay whole, with a comment that says which and why (the module is built with `-ffp-contract=off`, and a cut changes the inlining of the vector helpers).
- **Shapes that stay on purpose**: `edge0.z * 1.0f - edge0.y * 0.0f` in `overlapTriangleBox` keeps the exe's expression; the bit-cast constants (`kFloatMax`, `kSweepNoTime`) compile the same as named constants here (checked); `ContactQueries.cpp` gained one helper (`halfExtentOf`) for three copies of the half-extent expression, which compiles the same; `flipSign` of `ContactMeshQueries.cpp` is unused and stays (`[[maybe_unused]]`).

Checks: every function of the seven sources has the same instructions as in the merge commit (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 17, 10, 34, 41, 56, 34 and 22 functions equal, none differing, none only on one side), `cleanup_fingerprint.py compare --by-function --scope MotionLibrary` against the snapshot of the merge commit: IDENTICAL (47 objects, 866 functions), and the whole-build compare: IDENTICAL (752 objects); comment preservation `--docs`: nothing lost; names `validate` 0 errors, census check 0 absent, 0 unexpected; `check_doc_paths.py` 13 (the same as the parent); `tools/format.sh --check`; `debug_switches.py check`.

#### 5.1d, the merge commit: `QueryRecord`, `WorldQuery`, `Rays`, `ShapeMesh`, `MeshTree`, `Shapes`, `ConvexPolytope`, `Islands`, `Solver`

45 sources of `LyN/MotionLibrary` (`Queries/`, `Shapes/`, `Shapes/Convex/`, `Solver/`; headers and sources; 5,485 lines with the two headers that only keep their name) became 15 files (5,335 lines; the lines that went are repeated includes). What the merge showed:

- **Every file of the group is built with `-ffp-contract=off`** (the compile database); the merge tool called `world_overlaps` unflagged, the database has it flagged, so no group is mixed. Every part is in `namespace LyN::MotionLibrary`. No `CLASH?`.
- **`WorldQuery` is two headers, not one** (a split the map did not have): the old `query_record` header is the leaf that the shapes include (`Shapes.h`), and `query_filter` and `world_query` include the shapes (`ShapeMesh`); merged into one `WorldQuery.h` the shapes and the query header include each other. `QueryRecord.h` (the record, its descriptors, the hits) is the old `query_record` alone, `WorldQuery.h` the old `world_query` and `query_filter`; the CSV rows say so. The first merge attempt put the three into one header and the build stopped at `Shapes.h` (unknown `QueryRecord`); the tree was reset and the group redone with the new rows.
- **`Solver` is a case-only target** (the old `solver` source and `Solver`): merged as `SolverMerged` and renamed with `cleanup_move.py --apply --move`; the comments and the "Folded together" lists were restored by hand. The merged `Solver.cpp` and `Solver.h` are 988 and 263 lines (1,251 together): over the soft cap, allowed by the worklist (one topic: the island solve, the contact setup and the rows).
- **Types before their users in two headers**: `ShapeMesh.h` puts `MeshData` before `ShapeMesh`, `Solver.h` puts the contact setup routines (the old `solver_contacts`) after the state and the rows they take (the old `solver_rows`).
- **Equal by assembly** (`cleanup_asm_compare.py --merged-from`, old files at the parent commit): `WorldQuery` 19 functions, `ConvexPolytope` 30, `ShapeMesh` 28, `MeshTree` 25 and `Shapes` 43, all equal; `Rays` 20 equal and 4 differ (the sphere's and the capsule's `castRay` and `anyRayHit`: the near-hit routine of the old `ray_near` source is inlined now, `bl` 1 to 0, with its float operations; none fused, none disappeared); `Islands` 48 equal and 12 differ (the manager's functions: calls of the island routines inlined or outlined, `bl` counts only, no float operation); `Solver` 85 equal and 1 differs (`solveIsland`: the same 3 `fadd`, 1 `fcmp`, 1 `fdiv`, 6 `fmul`, 4 `fsub`, 48 calls, the order of the calls and the stack frame changed). The callers outside the merged files (23 sources: `Body`, `RigidBody`, the collide files, `Gjk`, `Narrowphase`, `Quickhull`, `Queries`, `ZoneModifier`, `MotionBody`, `Extraction`, `geometry`, `physics_shape`, the physics tools and `DebugCollision`) are equal (0 differing lines).

Gates: build in `engine/build-w5b`: 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope MotionLibrary`: LISTED (judged by the assembly compare above); names `validate` 0 errors, census check 0 absent, 0 unexpected; comment preservation `--docs`: nothing lost; `check_doc_paths.py` 13 (the same as the parent: one doc named the old `ShapeConvex` header, fixed); format; `debug_switches.py check`; text regress `motion`, `physics`, `ragdoll`, `zone`, `safehouse_collision`, `sas1_collision`, `zombie_contact`, `door_push` identical.

#### 5.1d, the readability rewrite (one commit)

The 15 files of 5.1d (`QueryRecord`, `WorldQuery`, `Rays`, `ShapeMesh`, `MeshTree`, `Shapes`, `ConvexPolytope`, `Islands`, `Solver`; headers and sources) went from 5,335 to 6,262 lines (six agents; the register gained 96 `added:` rows and 1 `removed:` row; `Solver` is 1,127 plus 291 lines, over the cap as the worklist allows). By what the worklist asks for:

- **Every number of the code has a name.** `QueryRecord.h` has the query flags (`kQueryFlagExits`, `kQueryFlagAllTriangles`, `kQueryFlagBackFaces`, `kQueryFlagGroupRules`) and `kNoSubIndex`; `Rays.cpp` the slab, capsule and barycentric epsilons and the near-ray factor; `Shapes.h` `Shape::kVolumetricBit`, `Shapes.cpp` the volume and inertia factors (`kTwoPi`, `kFourThirdsPi`, `kOneThird` ...); `ShapeMesh.cpp` the degenerate and coplanar limits and `kNoPatch`; `MeshTree.cpp` the quantisation steps, the node flag bits, the sort and radix constants and the split heuristic's fractions; `ConvexPolytope.cpp` the merge tolerances and angle, the angle key's scale, the CVTTSS2SI range and the mass-property factors (1/6, 1/24, 1/60, 1/120); `Islands.cpp` the island capacities (0xFFFF) and the two sleep states; `Solver.cpp` the friction model mask, the joints' factor, the shape type mask, the key's triangle shift and the three slide and patch limits. No constant is `[I]`.
- **Locals and parameters are words**; the exe's letters are mapped in legend comments (the capsule's routines, the ray slabs, the inertia of the capsule, the solver's row routines); the file-local structs got word fields (`Slabs`, `Clip`, `Triangle`, `MassFrame`, `PairData`, `PairData2`, `AxisTerms`, the mesh builder's `TriBox`/`Box6`/`Child`); `MeshTree`'s builder members are `triangleBoxes_`, `permutation_`, `prefixVolumes_`, `suffixVolumes_`. The only shared change: the two long comments of `QueryRecord.h` sit on `QueryRecord` and `RayDescriptor`, and `0x8FB750` of `Islands.h` moved to `addPair`, the declaration it belongs to.
- **Cuts**: none; one shared helper was introduced (`isSmallSlide`, the patch setup's short-slide test, two copies in `Solver.cpp`; the fingerprint says the same code) and Every row routine of the solver mirrors one exe routine and stays whole. A `MeshTree` `accept` lambda that replaced the repeated test in `sah` changed two functions and was taken out again, with a comment.
- **Shapes that stay on purpose**: the single-level ternaries; `-0.0f` and `+ 0.0f` terms of the solver (the exe's expressions); the sort and the split loops of `MeshTree::Builder`.

Checks: every function of the eight sources has the same instructions as in the merge commit (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 24, 19, 28, 25, 43, 30, 60 and 83 functions equal, none differing; `Solver.cpp` lists three renamed helpers (`common`, `common2`, `normalRow2`'s parameter type) as only before / only after), `cleanup_fingerprint.py compare --by-function --scope MotionLibrary` against the snapshot of the merge commit: IDENTICAL (30 objects, 815 functions), and the whole-build compare: IDENTICAL (735 objects); comment preservation `--docs`: nothing lost; names `validate` 0 errors (26 warnings, as before), census check 0 absent, 0 unexpected; `check_doc_paths.py` 13 (the same as the parent); `tools/format.sh --check`; `debug_switches.py check`.

#### 5.1 (first half), totals

5.1a and 5.1b took 93 sources of `LyN/MotionLibrary` (47 + 46; 7,170 lines) to 29 files (6,846 lines after the merges, 8,056 after the rewrites; `Broadphase` only kept its name): the merges changed no function (the assembly compare says equal except inlined callees: `RigidBody` 3, `CollideMesh` 4, `Narrowphase` 2, `Gjk` 2) and the rewrites changed none (the fingerprint says IDENTICAL for the 783 and 768 objects). The register gained 122 `added:` rows and 23 `removed:` rows with the rewrites, and 3 `removed:` rows with the merges. The four rewrite and merge commits of this half are in `.git-blame-ignore-revs`.

#### 5.1 (second half), totals

5.1c and 5.1d took 93 sources of `LyN/MotionLibrary` (48 + 45; 9,171 lines) to 29 files (8,841 lines after the merges, 10,305 after the rewrites; `Rays.h`, `MeshTree.h` and `Quickhull` only kept their names): the merges changed no function (the assembly compare says equal except inlined callees: `overlapMeshBox`, the two joint constructors, `CcdPass::casts`, four contact-query routines, the rays' sphere and capsule casts, 12 island-manager functions and `solveIsland`; no fused instruction either side, no function disappeared) and the rewrites changed none (the fingerprint says IDENTICAL for the 752 and 735 objects). The register gained 134 `added:` rows and 4 `removed:` rows with the rewrites. The module is merged completely now: 62 files (the worklist counted 59; the splits by sub-theme `PolytopeContacts` (5.1a) and `QueryRecord` (5.1d) are two of the three extra files). The merge map changed once: `WorldQuery` is two headers (`QueryRecord` and `WorldQuery`; 5.1d). The two rewrite commits of this half are in `.git-blame-ignore-revs`.

#### 5.1 (second half), the full regress at the end of the two batches

The full text set (651 checks, `ZD_BIN=engine/build-w5b tools/regress.sh --texts -j 2`, isolated save and config folders) on the tree of the rewrite commit `8dc41da5a` (5.1d; the commits after it hold only docs and the blame-ignore list): `PASS`, all identical (`door_async_load`, `player_ui_census` and the physics, motion, collision and ragdoll cases included). The full render set (256 cases, `--renders -j 2`): all pass, with the same few differing pixels below the threshold of 300 as the first half (`inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `zombie_stuck_reach` 269, `minimap_pip_arrow` 260, `safehouse_navmesh` 227, `scanner_mask` 220, `zombie_hair_band` 137, `bunker_doctor_streamed` 131 and the smaller ones): the baselines' age, not 5.1. `cleanup_output_contract.py check --logs out/regress/new --against out/regress/base` over the full log set: 309 regexes matched, 0 drifted, 0 new static anchors; `check_doc_paths.py` 13 (the same as the parent); format, the 42 tool tests, `debug_switches.py check`.

#### 5.1 (first half), the full regress at the end of the two batches

The full text set (648 cases, `ZD_BIN=engine/build-w5a tools/regress.sh --texts -j 2`, isolated save and config folders) on the tree of the rewrite commit `777dc045c` (5.1b; the commits after it hold only docs and the blame-ignore list): all identical (`door_async_load`, `player_ui_census` and the physics, motion and collision cases included). The full render set (256 cases): all pass, with the same few differing pixels below the threshold of 300 as the 4.8 run (`inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `zombie_stuck_reach` 269, `minimap_pip_arrow` 260, `safehouse_navmesh` 227, `scanner_mask` 220, `zombie_hair_band` 137, `bunker_doctor_streamed` 131, `ravens_arms_cloud_miss_mask` 96 and the smaller ones): the baselines' age, not 5.1. `cleanup_output_contract.py check --logs out/regress/new --against out/regress/base` over the full log set: 309 regexes matched, 0 drifted, 0 new static anchors; `check_doc_paths.py` 13 (the same as the parent); format, the 42 tool tests, `debug_switches.py check`.

#### 5.2a, the merge commit: `PhysicsBody`, `HitSurface`, `ContactReports`, `PhysicsEntity`, `PhysicsWorld`, `PhysicsZones`

34 sources of `LyN/Motion` (headers and sources; 4,105 lines) became 11 files (4,011 lines; the lines that went are repeated includes and the two zone helpers below; `PhysicsZones` has no header). What the merge showed:

- **Flags by the compile database**: `PhysicsBody`, `PhysicsEntity`, `PhysicsWorld` and `PhysicsZones` are all `-ffp-contract=off`, `HitSurface` all unflagged. `ContactReports` is mixed (`contact_report`, `contact_analysis` flagged, `sound_play` not: 23 lines, no float operation): merged flagged, the assembly compare is the judge (all 6 functions equal).
- **Zone helpers**: `zone_door`, `zone_floating` and `zone_repulsive` each had an anonymous-namespace `objectOf` (door and repulsive, identical) and `len2` (floating by value, repulsive by reference: an ambiguous overload once merged), `centre` (two overloads on different types, kept) and `using Gear::Vec3`. One copy of `objectOf` and `len2` (the floating zone's) is kept: 2 `removed:` rows; the asm compare says the repulsive zone's frame changed only by one commuted `fadd` operand order.
- **Headers kept as they were**: six of the old headers have forward declarations of other namespaces between their parts; the tool kept their blocks (empty `namespace LyN::Motion {}` and repeated `class Library;` blocks stay for the rewrite). No cycle: `PhysicsBody.h` includes `ContactReports.h` and `PhysicsEntity.h`, `PhysicsEntity.h` includes `ContactReports.h`, none includes `PhysicsBody.h`.
- **Equal by assembly** (`cleanup_asm_compare.py --merged-from`, old files at the parent commit): `ContactReports` 6 functions, `PhysicsEntity` 67 and `PhysicsWorld` 37 (2 `make_unique` instantiations laid out another way: `bl` 1 to 0, no float operation), all equal; `PhysicsBody` 115 equal and 4 differ (`enableWhenApart`, `ignoreOverlappedBodies`, `BodyBoxQuery::setBox`: the `BodyBoxQuery` constructor and a body accessor of the old `body_box_query` source inlined, `bl` 2 / 3 / 2 fewer, no float operation changes; `hitBody`: the address of a constant by page offset instead of through the GOT); `HitSurface` 75 equal and 7 differ (the three loaders and their cold paths: outlined functions, no float code); `PhysicsZones` 17 equal and 1 differs (`updateRepulsiveZone`: `fadd s4, s4, s6` against `fadd s4, s6, s4`, an exact commutation). No fused instruction on either side, no function disappeared. The callers outside the merged files (15 objects of `Zones`, `Objects`, `Skeleton`, `Sound`, `Physics/Queries` and the physics tools, and the four `MotionSetup` sources) are equal (0 differing lines).

Gates: build in `engine/build-w5c`: 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope LyN/Motion/`: LISTED (judged by the assembly compare above); names `validate` 0 errors, census check 0 absent, 0 unexpected (2 `removed:` rows); comment preservation `--docs`: nothing lost; `check_doc_paths.py` 13 (the same as the parent); format; `debug_switches.py check`; the tool tests; text regress `motion`, `physics`, `ragdoll`, `zone`, `safehouse_collision`, `sas1_collision`, `zombie_contact`, `door_push`, `water_` identical.

#### 5.2a, the readability rewrite (one commit)

The 11 files of 5.2a (`PhysicsBody`, `HitSurface`, `ContactReports`, `PhysicsEntity`, `PhysicsWorld`, `PhysicsZones`; headers and sources) went from 4,001 to 4,450 lines (four agents; the register gained 131 `added:` rows and 1 `removed:` row). By what the worklist asks for:

- **Every number of the code has a name.** `PhysicsBody.h` has the body flag bits (`kFlagEnabled`, `kFlagApplied`, `kFlagContactAnalysis` ... `kFlagDoorZone`, `kFlagsAtCreation`); `PhysicsBody.cpp` the damping's log scale, the density scale, the sleep thresholds and states, the drive's tolerances, the shot impulse's weights, the hinge and move modes and the box query's mask; `PhysicsWorld.h` the step modes (`kStepModeFixedCount` ... `kStepModeCeiling`) and the defaults, `Physics` the worlds' substeps and iterations; `ContactReports.h` the contact-analysis state bits (`kNoContactNew` ... `kImpact`) and defaults, `ContactReports.cpp` the sound slots and parameter; `PhysicsEntity.cpp` the library shape types, the ragdoll groups and the motor gain; `HitSurface.cpp` the shape type, the slot mask, the log codes and the shape flags; `PhysicsZones.cpp` the overlap states, the damping scale, the wave distance, the splash sound clamps and the repulsive zone's limits. Three are `[I]` (docs/deviations.md T358): the box query's two extra groups (`kQueryExtraGroupFirst` 12, `kQueryExtraGroupSecond` 1) and the sound play's `kInstanceOwnerMode` (0xFF).
- **Locals and parameters are words**; the exe's single letters of the zone and shot routines are mapped in legend comments. Renamed members: the drive's `Drive::linearVelocity`, `angularVelocity`, `linearSpeedSquared`, `angularSpeedSquared` (private to the two files). Every merged header has one include block, one block of forward declarations and a real file comment with its `Was:` line (the generated "(no class of its own)" lists are gone).
- **Headers open with the file's own namespace**: the symbol census takes the first `namespace` block of a file as the scope of everything in it, so a header that began with a forward declaration of another namespace (`LyN::MotionLibrary`, `physics`) moved every method into the wrong scope (about 200 phantom `added:`/`removed:` rows). The five headers now start with a `namespace LyN::Motion` block of their own forward declarations, then the foreign ones, then the code block.
- **Cuts**: none. Every long function mirrors one exe routine in a `-ffp-contract=off` file (`updateRepulsiveZone` about 150 lines, `updateFloatingZone` 110, `applyBuoyancy` 100, `PhysicsWorld::step` 90) and stays whole, with a comment that says which.
- **Shapes that stay on purpose**: the nested ternaries of `enabledBox` and `PhysicsShape::type`; `std::bit_cast` constants of `PhysicsBody.cpp` (they compile equal as named constants here, checked); `1.0f * 1.0f`, `damping - 0.0f` and the `3.0f / (2.0f * mass)` formulas of the exe.

Checks: every function of the six sources has the same instructions as in the merge commit (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 119, 67, 39, 18, 6 and 85 functions equal, none differing, none on one side only), `cleanup_fingerprint.py compare --by-function --scope LyN/Motion/` against the snapshot of the merge commit: IDENTICAL (11 objects, 519 functions), and the whole-build compare: IDENTICAL (722 objects); comment preservation `--docs`: nothing lost; names `validate` 0 errors (26 warnings, as before), census check 0 absent, 0 unexpected; `check_doc_paths.py` 13 (the same as the parent); `tools/format.sh --check`; `debug_switches.py check`; the 42 tool tests.

#### 5.2b, the merge commit: `MtnEffector`, `Queries`, `DynamicsModifier`, `CollisionModifier` (`File`, `MotionSetupModifier`, `MotionBody`, `Dyn`, `COB`, `Reaper` only keep their names)

16 sources of `LyN/Motion/MotionSetup`, `Physics`, `Dynamics` and `CollisionObject` (headers and sources; 1,982 lines) became 8 files (1,975 lines; the lines that went are repeated includes). What the merge showed:

- **Flags by the compile database**: `MtnEffector` (both parts) is `-ffp-contract=off`; `Queries` (`Queries` and `CapsuleCast`) and `DynamicsModifier` (`DynamicsModifier` and `DynamicsNatives`) are unflagged; `CollisionModifier` is mixed (`Gmat` flagged, `CollisionModifier` not: `Gmat` has no float operation) and takes the flag. The `#pragma clang fp contract(off)` lines of `Queries.cpp` and the old `DynamicsNatives` source sit inside function bodies, so they do not reach the part merged after them.
- **No clash, no case-only target, no cycle**: the targets `Queries`, `DynamicsModifier` and `CollisionModifier` are the names of their first parts; no part has a helper another part also defines. `Queries.h` and `Queries.cpp` keep an empty `namespace LyN::Physics {}` and a second block between the parts (the tool kept the shape of the old `Queries` source; the rewrite tidies it).
- **Equal by assembly** (`cleanup_asm_compare.py --merged-from`, old files at the parent commit): `MtnEffector` 23 functions, `Queries` 127, `DynamicsModifier` 83 and `CollisionModifier` 52, all equal: no function differs, none is on one side only (the fingerprint's CHANGED list holds the standard-library throw helpers and `MtnConstraint::createJoint`, whose callee hash moved). The callers outside the merged files (`motion_overlap`, `MotionBody`, `MotionSetupModifier`, `File`, `COB`, `Reaper`, `Dyn`, `PhysicsBody`, `PhysicsEntity`, `PhysicsWorld`, `HitSurface`, `PhysicsZones`) are equal (0 differing lines).

Gates: build in `engine/build-w5c`: 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function`: LISTED per scope (judged by the assembly compare above); names `validate` 0 errors, census check 0 absent, 0 unexpected; comment preservation `--docs`: nothing lost; `check_doc_paths.py` 13 (the same as the parent: three docs named the old `CapsuleCast` source, now `Queries.cpp`); format; `debug_switches.py check`; text regress `motion`, `physics`, `ragdoll`, `zone`, `safehouse_collision`, `sas1_collision`, `zombie_contact`, `door_push`, `water_`, `dyn_` identical.

#### 5.2b, the readability rewrite (one commit)

The 20 files of 5.2b (`MtnEffector`, `File`, `MotionSetupModifier`, `MotionBody`, `Queries`, `Dyn`, `DynamicsModifier`, `COB`, `Reaper`, `CollisionModifier`; headers and sources; `File`, `MotionSetupModifier`, `MotionBody`, `Dyn`, `COB` and `Reaper` only keep their names) went from 5,601 to 6,534 lines (five agents; the register gained 174 `added:` rows and 2 `removed:` rows). By what the worklist asks for:

- **Every number of the code has a name.** `MtnEffector.cpp` has the move modes, the evolution types and the hinge's no-limit value; `File.cpp` / `File.h` the supported version and the header sizes; `MotionSetupModifier.cpp` the effector command, the header flags and the row tolerance; `MotionBody.h` / `.cpp` the evolution types, the body flag bits (`kBodyFlagMass` ... `kBodyFlagSkeletonCapsule`), the hull tolerance and the drive's limits; `Queries.cpp` the world count, the any-mask and the gravity; `DynamicsModifier.cpp` the report fields (`kReportFlags` ... `kReportZdm`) and the control bits; `Dyn.cpp` the modifier header's byte counts and the version gates, the pass flags, the octree node kinds and the bitset shift, the sweep's thresholds; `Dyn.h` `Zdm::kFlagDisabled` and friends; `COB.cpp` the version gates, the bounds kinds and the log codes; `Reaper.cpp` the edge epsilons, the step's edge numbers and `kNone`; `CollisionModifier.cpp` the legacy record's skips. Two are `[I]` (docs/deviations.md T358): `kSnapTime` of `Dyn.cpp` and `kObjectControlNotActive` of `CollisionModifier.cpp`.
- **Locals and parameters are words**; the exe's single letters are mapped in legend comments (`Queries.cpp`'s segment routines, the reaper's corner points). Renamed members: `Dyn::Sweep`'s `midpoint`, `displacement`, `direction` and `halfSize` (private to the file); file-local `worldTags` (was `g_worlds`) and `dynOf` (was `of`).
- **Headers**: one include block, one forward-declaration block and a real file comment each; the first `namespace` text of every file is unchanged (the census scopes a file by it). `Queries` lost its empty `namespace LyN::Physics {}` and the second namespace block between its parts; the two anonymous namespaces of `DynamicsModifier.cpp` are one.
- **Cuts**: none. `Dyn::apply` (about 175 lines), `reaperStartOnDynCol` (150), the reaper's `step` (125) and `Dyn::collide` (100) each mirror one exe routine in a `-ffp-contract=off` file and stay whole, with a comment; `Queries.cpp` and `DynamicsModifier.cpp` keep their function-scope `#pragma clang fp contract(off)` lines inside `RayImplementation::set`, `Sweep::set`, `ballisticVelocityGet` and `DYN_ZDMGlobalPosGet`.
- **Shapes that stay on purpose** (each with a comment): the octree child count's nested ternary and a repeated bit expression in `Dyn.cpp`, `Geometry::materialId`'s nested ternary, the `"GML_"` / `"GMS_"` string literals of `parseGameMaterialList` (a named array changed the compare's code), the exe's `(x*0 + y*0) + z*1` expressions; ternaries that compiled the same became if chains (`clamp01`, the hit's object, the sweep radius).

Checks: every function of the ten sources has the same instructions as in the merge commit (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 23, 32, 91, 36, 127, 41, 83, 83, 1 and 52 functions equal, none differing, none on one side only), `cleanup_fingerprint.py compare --by-function` against the snapshot of the merge commit: IDENTICAL for `LyN/Motion/MotionSetup/`, `LyN/Physics/`, `LyN/Dynamics/` and `LyN/CollisionObject/`, and the whole-build compare: IDENTICAL (718 objects); comment preservation `--docs`: nothing lost (the 17 `0xFFFFFFFF` that became named "none" constants are in the allow file); names `validate` 0 errors (26 warnings, as before), census check 0 absent, 0 unexpected; `check_doc_paths.py` 13 (the same as the parent); `tools/format.sh --check`; `debug_switches.py check`.

#### 5.2, totals

5.2a and 5.2b merged 50 of the 62 sources of `LyN/Motion`, `Physics`, `Dynamics` and `CollisionObject` into 10 files (4,105 + 1,982 lines became 4,011 + 1,975 after the merges); the other 12 sources only keep their names. The 31 files of the module went from 9,707 lines to 10,984 after the rewrites. The merges changed no function (the assembly compare says equal except callees inlined in the merged unit: `BodyBoxQuery`'s constructor, three loaders' outlined paths, two `make_unique` instantiations and one commuted `fadd` operand; no fused instruction either side, none disappeared) and the rewrites changed none (the fingerprint says IDENTICAL for the 722 and 718 objects). The register gained 305 `added:` rows and 1 + 2 `removed:` rows with the rewrites and 2 `removed:` rows with the merges. The two rewrite commits of the module are in `.git-blame-ignore-revs`.

#### 5.2, the full regress at the end of the two batches

The full text set (651 checks, `ZD_BIN=engine/build-w5c tools/regress.sh --texts -j 2`, isolated save and config folders) on the tree of the rewrite commit `f04df1b00` (5.2b; the commits after it hold only docs and the blame-ignore list): `PASS`, all identical (`door_async_load`, `player_ui_census` and the physics, motion, ragdoll, dynamics, zone, water and collision cases included). The full render set (256 cases, `--renders -j 2`): all pass, with the same few differing pixels below the threshold of 300 as the 5.1 run (`inventory_pickup_gone` 286, `ravens_flat_outer_wall` 270, `zombie_stuck_reach` 269, `minimap_pip_arrow` 260, `safehouse_navmesh` 227, `scanner_mask` 220, `zombie_hair_band` 137, `bunker_doctor_streamed` 131, `ravens_arms_cloud_miss_mask` 96 and the smaller ones): the baselines' age, not 5.2. `cleanup_output_contract.py check --logs out/regress/new --against out/regress/base` over the full log set: 309 regexes matched, 0 drifted, 0 new static anchors; `check_doc_paths.py` 13 (the same as the parent); format, the 42 tool tests, `debug_switches.py check`.

#### 5.3a, the merge commit: `Scene`, `EffectModifier`, `LensFlare`, `Textures`, `WorldVisuals` (`Lights` and `LightModifier` only renamed; `Curve`, `Material`, `ObjectVolume`, `RenderParamsManager` only keep their names)

24 sources of `LyN/K3D` (headers and sources; 2,185 lines) became 9 files (2,132 lines; the lines that went are repeated includes). What the merge showed:

- **Flags by the compile database**: every file of the batch is built without `-ffp-contract=off` (merged or not), so no group is mixed.
- **One include cycle, so one group is not merged**: `Lights` + `LightModifier`. The modifier's header includes `Scene.h` and `Objects/modifier.h` (which includes `ObjectVolume.h`, then `Visibility.h`, then the occluder headers), and `occluder_file.h` includes the light header; with the two merged, `Lights.h` would include itself through `Scene.h` and `modifier.h`. An include graph over the contracted headers (all 1,000 headers of `engine/src`, the batch's groups as nodes; a script of the scratch folder) found this as the only cycle of the whole module's 5.3 groups (a, b and c): with the two kept apart, no strongly connected component is left. The CSV rows of `light` and `light_modifier` are `move` rows now (`Lights`, `LightModifier`). The merged `Lights` of the worklist (869 lines) is two files of 475 and 394.
- **A case-only target**: `LensFlare` against the old `lensflare` source; merged as `LensFlareMerged` and renamed with `cleanup_move.py --move --via-temp` (the "Folded together" lists and the file comment named the temporary name: restored by hand).
- **`Scene.h`** put `AssetCache` after its first user (`Assets`): the block moved to the top of the namespace. No other header needed an order fix; `Textures.h` is the old texture types, the lightmap list, the projector and its manager (the last two include `Visibility.h`, which `Scene.h` includes already).
- **Equal by assembly** (`cleanup_asm_compare.py --merged-from`, old files at the parent commit): `EffectModifier` 92 functions, `LensFlare` 55, `WorldVisuals` 38, `Lights` 25, `LightModifier` 79, all equal; `Textures` 39 equal and 4 differ: `parseLightmapList`'s cold path (the throw outlined in the merged unit) and `TextureProjectorManager::create`, `update` and `place`, where a callee of the old `texture_projector` source is inlined now that it is in the same unit (`bl` removed, its float operations inlined: the same operations in the same order, `fmul`/`fadd` unfused on both sides, the pairs packed as `fmul.2s`). No fused instruction on either side, no function disappeared. The callers outside the merged files (`Scene.cpp`, `LyN/World/Objects.cpp`, `Forward.mm`, `Renderer.mm`, `texture_projection.mm`, `render_sort_check.cpp`) are equal (0 differing lines).

Gates: build in `engine/build-w5d`: 0 errors, no new warning; `cleanup_fingerprint.py compare --by-function --scope LyN/K3D/`: LISTED (judged by the assembly compare above); names `validate` 0 errors, census check 0 absent, 0 unexpected; comment preservation `--docs`: nothing lost; `check_doc_paths.py` 13 (the same as the parent: one doc named the old `lightmap` source, now `Textures.cpp`); format; `debug_switches.py check`; text and render regress `light`, `flare`, `lens`, `projector`, `lightmap`, `occluder`, `trail` and `rnm` identical (one render, `rnm_leaves`, differs by 32 pixels, max 8, below the threshold: the baseline's age).

#### 5.3a, the readability rewrite (one commit)

The 22 files of 5.3a (`Scene`, `Curve`, `EffectModifier`, `LensFlare`, `Lights`, `LightModifier`, `Textures`, `WorldVisuals`, `Material`, `ObjectVolume`, `RenderParamsManager`; headers and sources; `Curve`, `Material`, `ObjectVolume` and `RenderParamsManager` only keep their names, `Lights` and `LightModifier` are only renamed) went from 6,319 to 7,659 lines (five agents; the register gained 377 `added:` rows and 1 `removed:` row, the `Assets` member `lib_` renamed `library_`). By what the worklist asks for:

- **Every number of the code has a name.** `Scene.h` / `Scene.cpp` have the instance and light-item defaults (`kDefaultZList`, `kAllLightsMask`, `kWhiteInstanceColor`, `kShCoefficientCount` in `Lights.h`), the coded log lines 9001 to 9008, the component roles and the resource header; `Material.cpp` the loaders' version gates, slot counts and skipped blocks (`kBasicRabbidsSlotCount`, `kCrackDirtBlock160Size`, the mask channels and the UV matrix planes), `Material.h` the splash default flags and the default blend states; `Lights.h` / `Lights.cpp` the light types, the 30 version gates of the loader and the sun cascade limit; `LightModifier.cpp` the `MDF_Seti` / `MDF_Setf` / `MDF_Getf` keys (100 to 502); `LensFlare` the viewport, smoothing and blend defaults and the `.lns` version gates; `Textures.cpp` the format block sizes, the `.tex` and `.tdt` skips, the animation gates and the RNM slots; `WorldVisuals.cpp` the render list's key shifts and radix sort constants; `Curve.cpp` the segment types, the flags and the colour blend; `EffectModifier` the trail's header bits, types, defaults and skips; `ObjectVolume.cpp` and `RenderParamsManager` the group, view and fade constants. Eight are `[I]` (docs/deviations.md T358, 5.3a): the trail's defaults and limits, the light header's padding, the `.tex` flag skips, `kListFlagGamecodeParticles`, `kBasicRabbidsLegacyFlag` and `kSmogOldVersionSize`.
- **Locals and parameters are words**; `Textures.cpp`'s matrix helpers and `Curve.cpp`'s easing use full names, `UvMapper`'s matrix locals say which row and column they are, the exe's single letters are mapped in comments. Renamed members: the `Assets` cache's `lib_` is `library_` (private to `Scene.cpp`); `stateChange(flags)` is `stateChange(changes)` in the light and lens flare modifiers. Every merged header has one include block, one block of forward declarations and a real file comment with its `Was:` line; `ObjectVolume.h` and `RenderParamsManager.h` open with a block of their own namespace before the foreign forward declarations.
- **Cuts**: one, `parseLight` of `Lights.cpp` (156 lines, cut into `readVersionAndType`, `readCommonFields`, `readTypeData`, `readSunData` and `readTrailer`). The assembly compare differs in that function only by branch layout (the steps are inlined: `b` 38 against 23, every other mnemonic equal, no float arithmetic, the stream reads in the original order). `buildScene` (629 lines) was cut by its agent and put back whole: the compare listed more than the call shape (`cmp` 91 to 97, `bl` 298 to 297, `blr` 4 to 3, `ldaddal` 4 to 3, 10,160 differing lines); it keeps its phases as `// Phase:` comments and a comment says why. The long loaders of `Material.cpp` and `Textures.cpp` have no function over 120 lines.
- **Shapes that stay on purpose** (each with a comment): the nested ternary of `RenderParamsManager::boxWeight` and of `buildScene`'s `ZD_FIND` log line (an if chain compiled to other instructions), the volatile locals and statement order of `renderListDepth`, the `constexpr const char*` tags of `Textures.cpp` (a `char[]` constant became a named data symbol and changed three parsers), the decimal version gates of `Material.cpp` next to the field they gate, the Hermite coefficients and matrix indices.

Checks: every function of the eleven sources has the same instructions as in the merge commit (`cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`: 305, 12, 92, 55, 24, 79, 43, 38, 46, 14 and 30 functions equal; `Lights.cpp` 24 equal and `parseLight` the cut above; none on one side only), `cleanup_fingerprint.py compare --by-function --scope LyN/K3D/` against the snapshot of the merge commit: only `parseLight` and its callers `readModifierHeader`, `LightModifier::load` and `Assets::light` (callee hashes) and a `std::vector` throw helper, and the callers outside the scope (`Dump.cpp`) equal by assembly; comment preservation `--docs`: nothing lost (the `0x02000000` of the light loader's flag became one named constant: in the allow file); names `validate` 0 errors (26 warnings, as before), census check 0 absent, 0 unexpected; `check_doc_paths.py` 13 (the same as the parent); `tools/format.sh --check`; `debug_switches.py check`; the 42 tool tests.
