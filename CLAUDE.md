# ZOMBI decompilation / native reimplementation

A faithful native reimplementation (macOS, Windows, Linux) of the PC release of ZOMBI (Ubisoft, LyN engine). The engine is reimplemented from `ZOMBI.exe`; the gamecode (`Rabbids.win32.f.dll`, `rabbids::` classes) is recovered functionally and kept behind the same engine/gamecode boundary the original has.

## Read first

- [docs/fidelity.md](docs/fidelity.md): what "faithful" means (match the original, bugs included; no guessing, no improving).
- [docs/conventions.md](docs/conventions.md): how the code is organised and how work is checked. **Follow it.**
- [docs/architecture.md](docs/architecture.md): where things live (LyN's modules and the game's classes to folders, how a frame flows); [docs/glossary.md](docs/glossary.md): the words (LyN, Gear, Abi, FIRe, SLib, `[I]`...).
- [docs/engine.md](docs/engine.md): build, run, layout, tools, debug variables.
- [docs/roadmap.md](docs/roadmap.md): how to work on it and what is still open.
- The spec for what you're working on: `docs/formats/*.md`, [docs/player.md](docs/player.md), [docs/levels.md](docs/levels.md).

## Rules (summary of the two docs above)

- **Fidelity first.** Trace behaviour from the exe, the DLL or the data, and cite the address at the code that mirrors it. Anything inferred is marked `[I]` and logged in `docs/deviations.md` (Temporary). Original bugs go in `docs/known-bugs.md` and are reproduced; deliberate differences go in `docs/deviations.md`.
- **Structure follows the game.**
  - One concept per file, and no hub classes.
  - Modules mirror LyN's (`CollisionObject`, `Dynamics`, `Motion`, `Sound`, `K3D`, …) and the game's own classes and types. Nothing invented that the game doesn't have.
  - `engine/src` is `LyN/` (the exe's LyN engine: one PascalCase folder per LyN module; `Motion` is LyN's `MOTION_*` layer, `MotionLibrary` the exe's own physics library), `Rabbids/` (the DLL's gamecode in 18 families, flat namespace `Rabbids`; `Rabbids/Bunnies` are the enemies, and the `Zombie*` names stay), `Abi/` (the boundary), `Host/` (platform, Metal renderer, our tools; each OS in its own folder, `Host/Platform/MacOS`) and `Gear/` (LyN's base library, both sides); class and family folders inside modules. Every module and family has a `README.md` (original, namespace, a `Holds:` list that matches the files: update it with the files); namespaces mirror the folders (`LyN::World`, `Gear`, `Host::Tools`; the exe's own spellings stay in `Abi`). The map is [docs/architecture.md](docs/architecture.md).
  - Small public headers; internals stay private.
- **Engine / gamecode boundary.** Gamecode (`rabbids::`) reaches the engine only through the AI function table (`data/abi_map.csv`, the game's names and signatures) and the engine's C++ interfaces, as `Rabbids.win32.f.dll` does. It builds as its own library; don't add new direct dependencies from gamecode onto engine internals.
- **Check before merging.** `tools/regress.sh` compares renders and headless checks against baselines. Identical-by-design changes must come out identical; `tools/cleanup_fingerprint.py` (the name-masked object-code fingerprint) proves a rename, move or rewrite changed no code. A docs change runs `tools/check_doc_paths.py --baseline docs/after-finishing/doc-paths-baseline.txt` (no new miss); a rename changes `docs/names.csv`, and `python3 tools/cleanup_names.py validate` must pass.
- **Format what you change.** `tools/format.sh` (clang-format with the repository's `.clang-format`; `--check` lists what isn't); `tools/regress.sh` checks the changed files. Details: [docs/conventions.md](docs/conventions.md) section 7.
- **Names** (normative, [docs/conventions.md](docs/conventions.md) section 4): PascalCase types, camelCase functions and methods, `kName` constants, PascalCase `enum class` values, `m_Name` for a member that mirrors a reflected game field (the game's exact spelling), `name_` for recovered state, descriptive words instead of abbreviations (the gamecode reads reflected fields with `tuning.readFloat/readInt/readUint/readBool/readVec3/readKey`); frozen: `ZD_*` variables, regress case names, CMake targets and tool names (`zd_dump`...), the printed lines the check scripts read; the game's own names (registered classes such as `AI_Spawner_Template`, the AI table's natives, reflected fields) keep their exact spelling. A name that is ours has a row in `docs/names.csv` with its source and reason.
- **Docs are the spec.** Update them in the same commit.

## Hard rules

- No game files in the repo (`references/`, `out/`, `engine/build/` are git-ignored).
- No leaked Ubisoft source. The Just Dance 4 ELF (`references/JD4/`) is for names and structure only, never byte layouts. Where a name comes from (the DLL, the exe, the AI table, the data, JD4, the PS4 or Wii U builds, or us) is recorded in `docs/names.csv` (the `source` column) and in the header comment of the class; there is no prefix that marks it (the old `zd_` prefix is gone).
- Don't redistribute game audio. Write renders and WAVs outside the repo (`out/` or a scratch folder).
- No personal information in files, commit messages or file names: no real names, e-mail addresses, home-folder paths (`/Users/<name>`), device names or signing identities. Write build logs outside the repo.
- Claude-authored commit messages end with `Co-Authored-By: <the Claude model that wrote them> <noreply@anthropic.com>` (for example `Claude Sonnet 5.5`; use the attribution line the session gives, never a model that did not write the commit); other agents use their own attribution (AGENTS.md).

## Build and data

```
cmake -S engine -B engine/build -G Ninja && ninja -C engine/build
```

- Game data: `references/app_339230/depot_339231/Data`, the default for the tools and viewer; pass `--data` elsewhere (worktrees have no `references/`).
- Ghidra with GhidraMCP, when running, serves `ZOMBI.exe` at `http://127.0.0.1:8089`, and the gamecode DLL with `&program=Rabbids.win32.f.dll` on a request (e.g. `/decompile_function?address=0x100E0D60&program=Rabbids.win32.f.dll`). Read it only; names are applied through `tools/ghidra/`.
