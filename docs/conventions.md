# Code conventions

How the code is organised and how work gets done, so the project stays readable and doesn't turn into guesswork. [fidelity.md](fidelity.md) covers what the game must look, sound and play like; this covers the code and the process.

## 1. Split by responsibility, along the game's own seams

- **One concept per file.** A file holds one class, one format or one algorithm. When a file starts holding a second, unrelated job, split it. Size isn't the rule, responsibility is: about 800 lines is a prompt to check, not a limit. A single transcribed algorithm (the DYN's apply pass) can stay whole; a class that a dozen systems hang off (the old 5,000-line `renderer.mm`) can't.
- **The structure follows what the game actually has**, not categories we invent. Module folders mirror LyN's modules and prefixes (`big`, `res`, `obj`, `wor`, `k3d`, `snd`, `cob`, `dyn`, `motion`, `zde`, …), and the files inside follow the game's own classes and data types. For example, MOTION's shapes are sphere, box, capsule, triangle mesh and convex hull, so those are the shape files. There's no cylinder file, because ZOMBI has no cylinder shape. Don't create files, folders or abstractions for things the game doesn't have.
- **Folders.** The top of `engine/src` is the original's parts: `lyn/` (`ZOMBI.exe`'s LyN engine), `rabbids/` (`Rabbids.win32.f.dll`, the gamecode), `abi/` (the boundary between them) and `host/` (what stands in for the exe's Windows and Direct3D layer, and our programs and tools: `host/overlay`, the status overlay and its text renderer, is ours alone, kept to its folder so it never gets in the way of the reimplementation, [engine.md](engine.md)), with `gear/` (LyN's base library, Gear) beside `abi/` because both binaries compile it in. Inside `lyn/`, one flat folder per LyN module (`mot`, `cob`, `k3d`, `snd`...), as LyN's own tree is; the grouping of modules into systems (physics, graphics, sound...) is ours and lives in [engine.md](engine.md), Layout. A module isn't split into formats and systems: it holds both its reader and its runtime. Inside a module, the files of one class split over several files go in a folder named after the class (`rabbids/player/playable_actor/`), and a family of the game's classes in a folder named after the family (`rabbids/behaviours/`, `mot/shapes/`, `snd/slib/`); a module of about ten files stays flat, and a folder holds roughly 5 to 30 files. Folder names are lower_snake_case in the game's terms, never a bucket like `misc`, `utils` or `common`. Includes are module-relative (`"mot/body.h"`; [engine.md](engine.md), Layout).
- **No hubs.** A module's private state lives in the module. When one class grows members for several subsystems, move each subsystem's state and code to its own file (the renderer's split into `device.mm`, `lights.mm`, `shadows.mm`… is the model).
- **Small public headers.** Each module exposes a minimal header. Internals stay in private headers (`renderer_impl.h`), and no module includes another module's internals.

## 2. The engine and the gamecode are separate, like the original

- **Two binaries, one boundary.** ZOMBI is `ZOMBI.exe` (the engine) plus `Rabbids.win32.f.dll` (the gamecode, `rabbids::` classes). They talk only through the engine's AI function table (`AIFunctionsMapping.txt`, [../data/abi_map.csv](../data/abi_map.csv): `DYN_SpeedSet`, `SND_Play`, `OBJ_MDFGet`, …) and a few C++ interfaces (`physics::Interface`, `slib::ai`). We keep that shape:
  - the engine builds as its own library and executable and implements the table's functions under their real names and signatures;
  - the gamecode (`engine/src/rabbids`, its own shared library) is loaded by the engine at start-up like the DLL and gets the function table through one entry point;
  - the gamecode includes only the ABI headers (`engine/src/abi`), never engine internals. It reaches the engine only through the table and the interfaces there, as the original does. Something the gamecode needs that the original gets another way (the engine applies an object's reflection data itself, for one) goes in as a `zd_` stand-in on an existing interface, marked [I] and listed in [deviations.md](deviations.md).
- **Gamecode-side systems live with the gamecode.** Reflection (`.reflx` / `.rflxi`, whose name hash is in the DLL) and the `rabbids::` classes belong to the gamecode library.
- **Familiar names.** Table functions keep the game's names (`DYN_SpeedSet`), and gamecode classes keep theirs (`rabbids::HumanPuppetFPS`), so a function in our code maps onto what Ghidra shows. The gamecode is `librabbids.dylib`, which ZOMBI's headless mode and window load at start-up; its includes reach only `src/abi`, `src/gear` and `src/rabbids` (its reflection reader is `src/rabbids/reflx`), and `tools/regress.sh` checks it ([engine.md](engine.md), The gamecode library).

## 3. No silent guesses

- Every behaviour is traced from the exe, the DLL or the data, with the address in a comment at the function that mirrors it (`// 0x1027FB50`).
- When something can't be traced yet and a stand-in is needed, the code says so with `[I]` (inferred) in a comment, and it gets an entry in [deviations.md](deviations.md) (Temporary). The stamina refill bug came from a guess written as fact.
- Research notes mark every claim `[V]` (verified) or `[I]` (inferred). Formats and algorithms go into `docs/` so they outlive a session.

## 4. Names and references

- Module prefixes, class names and field names mirror the original (LyN modules, `rabbids::` classes, reflection field names).
- Names we invent for unnamed functions get the `zd_` prefix. Names taken from the Just Dance 4 ELF are for structure only, never byte layouts.
- **FACELIFT NOTE (2026-11-14):** the user approved dropping the `zd_` prefix and the rest of the facelift's conventions (decisions D1 to D8, [after-finishing/cleanup-plan.md](after-finishing/cleanup-plan.md) sections 4 and 4.8). The rule above still stands until wave 2 removes the prefix; that wave changes this section and CLAUDE.md in the same commit. Provenance then moves to `docs/names.csv` and the class header comments.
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
- **Generated files carry `// clang-format off`** and are left alone; the generator is their formatter (`tools/abi_table.py` writes the marker into `abi/ai_function_table.h`).
- **Tables written as code** (a `{...}` list of rows) are formatted like any other braced list. A table whose layout carries meaning (columns that line up, a matrix by rows) is fenced with `// clang-format off` and `// clang-format on`, with a reason in the comment.
- **A pure formatting commit goes into `.git-blame-ignore-revs`** (`git config blame.ignoreRevsFile .git-blame-ignore-revs`), so `git blame` keeps pointing at the change that wrote the line.
- **Line citations** (a source file's name, a colon and a line number) in docs and comments move with the lines: `tools/cleanup_line_refs.py --apply`, run before committing a commit that adds or rewraps lines, rewrites them through the diff (a bare name that exists in several folders is left alone).
- **Blank lines**: `tools/cleanup_paragraph.py` inserts them by seven switchable rules (see its header; the rules and the numbers are in [after-finishing/cleanup-plan.md](after-finishing/cleanup-plan.md), section 12). `tools/cleanup_density.py` measures the result.
