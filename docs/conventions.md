# Code conventions

How the code is organised and how work gets done, so the project stays readable and doesn't turn into guesswork. [fidelity.md](fidelity.md) covers what the game must look, sound and play like; this covers the code and the process.

## 1. Split by responsibility, along the game's own seams

- **One concept per file.** A file holds one class, one format or one algorithm. When a file starts holding a second, unrelated job, split it. Size isn't the rule, responsibility is: about 800 lines is a prompt to check, not a limit. A single transcribed algorithm (the DYN's apply pass) can stay whole; a class that a dozen systems hang off (the old 5,000-line `Renderer.mm`) can't.
- **The structure follows what the game actually has**, not categories we invent. Module folders mirror LyN's modules and prefixes (`big`, `res`, `obj`, `wor`, `k3d`, `snd`, `cob`, `dyn`, `motion`, `zde`, …), and the files inside follow the game's own classes and data types. For example, MOTION's shapes are sphere, box, capsule, triangle mesh and convex hull, so those are the shape files. There's no cylinder file, because ZOMBI has no cylinder shape. Don't create files, folders or abstractions for things the game doesn't have.
- **Folders.** The top of `engine/src` is the original's parts: `LyN/` (`ZOMBI.exe`'s LyN engine), `Rabbids/` (`Rabbids.win32.f.dll`, the gamecode), `Abi/` (the boundary between them) and `Host/` (what stands in for the exe's Windows and Direct3D layer, and our programs and tools: `Host/Overlay`, the status overlay and its text renderer, is ours alone, kept to its folder so it never gets in the way of the reimplementation, [engine.md](engine.md)), with `Gear/` (LyN's base library) beside `Abi/` because both binaries compile it in. Inside `LyN/`, one flat PascalCase folder per LyN module (`MotionLibrary`, `CollisionObject`, `K3D`, `Sound`...; each module's README says its LyN tag), as LyN's own tree is flat by module; the grouping of modules into systems (physics, graphics, sound...) is ours and lives in [engine.md](engine.md), Layout. A module isn't split into formats and systems: it holds both its reader and its runtime. Inside a module, the files of one class split over several files go in a folder named after the class (`Rabbids/Player/PlayableActor/`), and a family of the game's classes in a folder named after the family (`Rabbids/Behaviours/`, `MotionLibrary/Shapes/`, `Sound/SLib/`); a module of about ten files stays flat, and a folder holds roughly 5 to 30 files. Folder names are PascalCase words in the game's terms (D3, D9 to D14), never a bucket like `misc`, `utils` or `common`; every module, family and area folder has a `README.md` ([after-finishing/target-structure.md](after-finishing/target-structure.md) 3.3). Includes are module-relative (`"MotionLibrary/body.h"`; [engine.md](engine.md), Layout).
- **No hubs.** A module's private state lives in the module. When one class grows members for several subsystems, move each subsystem's state and code to its own file (the renderer's split into `device.mm`, `Lights.mm`, `shadows.mm`… is the model).
- **Small public headers.** Each module exposes a minimal header. Internals stay in private headers (`renderer_impl.h`), and no module includes another module's internals.

## 2. The engine and the gamecode are separate, like the original

- **Two binaries, one boundary.** ZOMBI is `ZOMBI.exe` (the engine) plus `Rabbids.win32.f.dll` (the gamecode, `rabbids::` classes). They talk only through the engine's AI function table (`AIFunctionsMapping.txt`, [../data/abi_map.csv](../data/abi_map.csv): `DYN_SpeedSet`, `SND_Play`, `OBJ_MDFGet`, …) and a few C++ interfaces (`physics::Interface`, `slib::ai`). We keep that shape:
  - the engine builds as its own library and executable and implements the table's functions under their real names and signatures;
  - the gamecode (`engine/src/Rabbids`, its own shared library) is loaded by the engine at start-up like the DLL and gets the function table through one entry point;
  - the gamecode includes only the ABI headers (`engine/src/Abi`), never engine internals. It reaches the engine only through the table and the interfaces there, as the original does. Something the gamecode needs that the original gets another way (the engine applies an object's reflection data itself, for one) goes in as a stand-in method on an existing interface (its row in `docs/names.csv` says it is ours), marked [I] and listed in [deviations.md](deviations.md).
- **Gamecode-side systems live with the gamecode.** Reflection (`.reflx` / `.rflxi`, whose name hash is in the DLL) and the `rabbids::` classes belong to the gamecode library.
- **Familiar names.** Table functions keep the game's names (`DYN_SpeedSet`), and gamecode classes keep theirs (`rabbids::HumanPuppetFPS`), so a function in our code maps onto what Ghidra shows. The gamecode is `librabbids.dylib`, which ZOMBI's headless mode and window load at start-up; its includes reach only `src/Abi`, `src/Gear` and `src/Rabbids` (its reflection reader is `src/Rabbids/Reflection`), and `tools/regress.sh` checks it ([engine.md](engine.md), The gamecode library).

## 3. No silent guesses

- Every behaviour is traced from the exe, the DLL or the data, with the address in a comment at the function that mirrors it (`// 0x1027FB50`).
- When something can't be traced yet and a stand-in is needed, the code says so with `[I]` (inferred) in a comment, and it gets an entry in [deviations.md](deviations.md) (Temporary). The stamina refill bug came from a guess written as fact.
- Research notes mark every claim `[V]` (verified) or `[I]` (inferred). Formats and algorithms go into `docs/` so they outlive a session.

## 4. Names and references

Where a name comes from, and what it looks like. The decisions D1 to D8 (2026-11-14) and D9 to D17 (2026-11-15) are in [after-finishing/cleanup-plan.md](after-finishing/cleanup-plan.md) (0 and 4.8) and [after-finishing/target-structure.md](after-finishing/target-structure.md) (13); this section is their normative summary. The facelift's waves bring the code to it: waves 2a and 2b (symbols) and 2c and 2d (folders, files and namespaces) are done; merging the small files into family files is waves 4 and 5, so a file that the map merges or splits still has its old snake_case name in its new folder ([after-finishing/cleanup-plan.md](after-finishing/cleanup-plan.md) section 12 says where the tree is).

**Where names come from.** Module prefixes, class names and field names mirror the original (LyN modules, `rabbids::` classes, reflection field names, the AI table's natives). Names for things the original does not name (an unnamed function, a struct without RTTI, a vtable slot) are ours: plain words that say what the thing does. Names taken from the Just Dance 4 ELF (or the PS4 and Wii U builds) are for names and structure only, never byte layouts.

**Provenance, instead of a prefix (D1).** There is no `zd_` prefix on an identifier or a shader entry point (the build targets and tool names `zd_dump`, `zd_sound`... keep it until a separate, later step). What the prefix said ("ours, not the game's") is recorded in two places: the names register `docs/names.csv` (one row per renamed symbol and per name kept on purpose: `source` is `dll-string`, `exe-string`, `reflx-field`, `abi-map`, `data-name`, `lyn-jd4`, `lyn-wiiu`, `ps4-eboot`, `ps4-prx`, `docs` or `invented`, with `original_name`, `evidence` and `reason`; `tools/cleanup_names.py validate` checks it) and the header comment of a class (what game concept it mirrors, its addresses, where it is documented). A new name that is ours gets a row; a name the game has keeps its spelling. Two things keep a `zd_` on purpose: the build targets and tool names (`zd_dump`, `zd_core`...), and the names of the exe's and DLL's own functions in the docs' address tables (`zd_WOR_Load`, `zd_DYN_Apply`): those are the names in the Ghidra database (applied by `tools/ghidra/ZombiApplyNames.java`), which the facelift does not rename, so a doc that cites a Ghidra name spells it as Ghidra has it. **Renamed symbols in the docs**: every doc says the current name of a C++ symbol; the plan documents under `docs/after-finishing/` and the register `docs/names.csv` are the history, and keep the old name where the old name is the fact (`zd_Update` became `update`).

**The conventions (D1 to D8):**

| thing | rule |
|---|---|
| types | PascalCase (`PlayableActor`, `DamageInfo`); a class the DLL registers keeps its exact spelling (D6: `AI_Spawner_Template`, `CAM_BaseCamera`, `Weapon_Entity`; the validator refuses to rename it) |
| functions and methods | camelCase, a verb or a question (`crouchIsAllowed`, `isX`, `hasX`); the AI table's natives keep the table's exact names (`DYN_SpeedSet`); a virtual slot that was `zd_`-marked reads like ordinary C++ (`update`, `init`, `reset`, `posGet`), a slot whose meaning is not known is named by its place (`update1`, `vt84`) |
| data members | `m_Name` for a member that mirrors a reflected game field, in the game's exact spelling (a reflected field that is not written `m_...` keeps that spelling); `name_` for state we recovered; plain `name` in a plain struct (D2) |
| constants, enumerators | constants `kName`; the values of an `enum class` PascalCase (`State::Loading`); the enumerators of an unscoped `enum` `kName` (D5) |
| variables, parameters | camelCase nouns that say what they hold; words, not shortenings (`index`, `count`, `manager`, `deltaTime`); a single letter only for a loop index, a vector component or an interpolation factor |
| macros, globals | macros UPPER_SNAKE (none are added); a global `g_` plus camelCase of what it is |
| files and folders (D3, D4, D9 to D14) | a file is named after the class it holds, PascalCase (the file of `HumanPuppetFPS` is named after it), a family of small classes after the family; the top folders are `Abi/ Gear/ LyN/ Rabbids/ Host/` with one PascalCase folder per LyN module (full words: `World`, `Dynamics`; the module's README says its LyN tag); the gamecode groups into 18 families |
| namespaces (D11) | `LyN::<Module>` for the engine, one flat `Rabbids` for the gamecode, `Gear`, `Host::<Area>`; the exe's own spellings stay in `Abi` (`ai::`, `FIRe::`, `reflx::`, `physics::`...): the engine's half of such a namespace lives in `LyN::<Module>` (`ai::Engine` is `LyN::AiNative::Engine`) and names the Abi's types `::ai::Model`; inside `LyN` the exe's `FIRe` is written `::FIRe::` because `LyN::FIRe` hides it; nested helper namespaces (`save_detail`, `x87`...) and the DLL's registered ones (`sharedLib`, `rabbids_save`) keep their spelling; a registered class name is a string and never changes |
| frozen | the `ZD_*` environment variable names, the launch options, the regress case names, the printed lines the check scripts match (`after-finishing/output-contract.md`), the AI table's names and indices, `data/*.csv`, addresses and `[V]`/`[I]` markers in comments |

**Diagnostics and merges (D15 to D17).** Printed diagnostics go through one logging layer; port-era chatter is removed and coded `[Tag]SEV####` lines are added where the exe has them (a reserved 9xxx range for our own warnings). Names that only the PS4 or Wii U builds have enter the register with `source` `ps4-eboot`, `ps4-prx` or `lyn-wiiu` only where the PC build has nothing (D16). The behaviours' small classes are merged into family files; a class the DLL registers keeps its spelling, and the vtable and slot tables stay at the top of the file (D17).

- No leaked Ubisoft source, and no game files in the repo (see the top of [fidelity.md](fidelity.md)).
- **Write for a reader.** Mirroring a decompiled function means its logic and order, not packing it onto as few lines as possible. So:
  - one statement per line;
  - a blank line between a function's steps;
  - lines of about 120 characters at most;
  - a name or comment for a magic number or a run of unnamed arguments (what `-1, -1, 0` mean).

  The formatting rules below (section 7) are enforced by `tools/format.sh`; the blank lines between a function's steps are yours to place, and `tools/cleanup_paragraph.py` has put the first ones in.

## 5. Check before merging

- `tools/regress.sh` renders the standard views and runs the headless checks (`ZOMBI --headless`, `zd_physics`, `zd_sound`), then compares them with stored baselines: `tools/regress.sh --update` on a known-good build, then `tools/regress.sh` after a change. A change that should be pixel- or number-identical must come out identical. A change that's meant to differ says so in its commit, with the numbers.
- A change to one system also re-checks the systems around it: the player with collision on, rendering with sectors on, and so on. The yaw bug slipped through because turning with collision on wasn't checked.
- The known run-to-run difference (some CrackDirt decals, a few pixels) is tolerated by the script's threshold until it's fixed.

## 6. Docs and commits

- `docs/` is the spec. [engine.md](engine.md) covers the layout, tools and debug variables; `formats/` the file formats and algorithms; [player.md](player.md) the player; [known-bugs.md](known-bugs.md) the original bugs we reproduce; [deviations.md](deviations.md) every intended or temporary difference; `after-finishing/` our plans for after the faithful game is complete (plans, not specs of the original).
- Keep the docs current in the same commit as the code.
- Commit messages say what changed and why, with the verification numbers, and use the author attribution described in [AGENTS.md](../AGENTS.md).

## 7. Formatting

One style for the C++ and Objective-C++ under `engine/src`, written down in the `.clang-format` at the repository root and applied by clang-format (23, `brew install clang-format`). The shaders under `engine/shaders` are not formatted: clang-format does not know Metal.

- **Run it on what you changed**: `tools/format.sh` formats the files that differ from `HEAD`; `tools/format.sh --all` the whole tree; `tools/format.sh FILE...` those files. `tools/format.sh --check` (and `--check --all`) lists what is not formatted and exits 1: `tools/regress.sh` runs the check on the changed files first and stops on a miss.
- **What the style is**: the style the code already had, not a new one. 4 spaces, attached braces, `*` and `&` on the type, `case` labels indented, lines of about 120 columns (a longer line is wrapped, a string literal is never split), the one-line forms the code uses (`if (x) return;`, `for (...) stmt;`, `T f() const { return x_; }`) kept (a `case` label's statements go on their own lines), two spaces before a trailing comment, and a comment left alone: `ReflowComments` is off and a trailing comment is not moved, because a comment holds addresses and `[V]`/`[I]` markers that must stay on one line. `#include` lines are never sorted or regrouped. Up to two blank lines are kept: the writer's paragraphs are the writer's.
- **A trailing comment that would push a line past 120 columns goes on the line above** (`tools/cleanup_paragraph.py --rules trailing`): clang-format would otherwise wrap the code around it.
- **Generated files carry `// clang-format off`** and are left alone; the generator is their formatter (`tools/abi_table.py` writes the marker into `Abi/AiFunctionTable.h`).
- **Tables written as code** (a `{...}` list of rows) are formatted like any other braced list. A table whose layout carries meaning (columns that line up, a matrix by rows) is fenced with `// clang-format off` and `// clang-format on`, with a reason in the comment.
- **A pure formatting commit goes into `.git-blame-ignore-revs`** (`git config blame.ignoreRevsFile .git-blame-ignore-revs`), so `git blame` keeps pointing at the change that wrote the line.
- **Line citations** (a source file's name, a colon and a line number) in docs and comments move with the lines: `tools/cleanup_line_refs.py --apply`, run before committing a commit that adds or rewraps lines, rewrites them through the diff (a bare name that exists in several folders is left alone).
- **Blank lines**: `tools/cleanup_paragraph.py` inserts them by seven switchable rules (see its header; the rules and the numbers are in [after-finishing/cleanup-plan.md](after-finishing/cleanup-plan.md), section 12). `tools/cleanup_density.py` measures the result.

## 8. Diagnostics: what the program prints

One layer, `engine/src/Gear/Logging/`, and three kinds of output, each with its own call:

- **Coded lines** (`Gear::logCoded(tag, severity, code, fmt, ...)`, `Log.h`): `[Tag]SEV####: text` as LyN prints its own complaints ([after-finishing/lyn-log-codes.md](after-finishing/lyn-log-codes.md) holds the format and the register of every line we have). Severities `MSG`, `WAR`, `ERR`, `FAT`; a LyN key in the text is `$k%08X`. A line the original has keeps its tag, code and text exactly and is fired only where our code mirrors the original's condition, with the exe address at the call (never from a text alone). A line of the port's own takes a code in **9000 to 9999** (the original uses none there), so a reader tells the original's lines from ours; each such line is a port logging deviation ([deviations.md](deviations.md), "Coded log lines"). An error or a warning is a coded line; a message that is neither is not.
- **Plain log lines** (`LOG_INFO`, `LOG_WARN`, `LOG_ERROR`): status and the host's own messages, which have no code (the renderer's, the window's, the tools' headers). Never a "this isn't implemented" note: a missing feature is a row of [deviations.md](deviations.md) or [open-traces.md](open-traces.md), not a line the program prints.
- **Traces** (`Gear::trace(Channel, fmt, ...)`, `Trace.h`): the developer text that a `ZD_*_TRACE` (or `ZD_*_LOG`) switch turns on, one channel per switch, to the stream the check scripts read it from. Off unless the switch is set.

**Switches.** Every `ZD_*` environment variable the engine reads is declared once, with its kind and a description, in `Gear/Logging/DebugSwitchTable.cpp` and read with `Gear::switchGet("ZD_NAME")` (which is `getenv`: a call site keeps its own default and parsing). `ZOMBI --list-switches` prints the table, [debug_switches.md](debug_switches.md) is generated from it and `tools/debug_switches.py check` compares it with the sources (the regress runner and every wave run it). A new switch needs a row in the table first. The names are frozen.

**Tool code stays out of production classes.** What only a tool or a test reads (inspection getters, test switches, dumps of a class's state) lives in its own file beside the class (the gamecode's inspectors in `Rabbids/Inspection/`, its test fixtures in `Rabbids/TestSupport/`, a class's dump or listing in a file named after the class with `Inspect`: `LyN/K3D/VisibilityInspect.cpp`, `LyN/Sound/SoundWorldInspect.cpp`; the CPU profile's reports in `Gear/Core/PerfReport.cpp`), never in the class's own file; the tools' output is part of the output contract ([after-finishing/output-contract.md](after-finishing/output-contract.md)).
