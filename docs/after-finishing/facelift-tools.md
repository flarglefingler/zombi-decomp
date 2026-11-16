# The facelift's tooling (wave 0)

What [cleanup-plan.md](cleanup-plan.md) section 7 promised, built and tried on one folder (2026-11-14). Every tool is a script under `tools/` that needs only Python 3, Apple's `clangd` and Xcode's `llvm-objdump`; nothing is installed. `python3 tools/test_cleanup_tools.py` tests them on throw-away repositories (36 tests, about 10 s, the clangd one included).

| tool | job | reads | writes |
|---|---|---|---|
| `tools/cleanup_names.py` | the rename map `docs/names.csv`: propose rows by rule, validate, approve, check the census | the census, `data/abi_map.csv`, `tools/regress.sh`, the sources (for `ZD_*` names) | `docs/names.csv` |
| `tools/cleanup_rename.py` | apply the approved symbol rows with clangd's `textDocument/rename` | `docs/names.csv`, the compile database (CMake's compile_commands.json) | the sources, docs, `docs/names.csv` (status) |
| `tools/cleanup_move.py` | `git mv` files and folders and rewrite every reference | `docs/names.csv` or `--move SRC DST` | the sources, CMake, scripts, docs |
| `tools/cleanup_fingerprint.py` | a name-masked fingerprint of the compiled code: `identical` after a pure rename or move | the build's object files | a JSON snapshot |
| `tools/check_doc_paths.py` | dead links, missing paths, mentions of renamed names in the docs | `*.md` | a baseline file |
| `tools/cleanup_output_contract.py` | which printed lines the check scripts depend on; a check that they still exist | `tools/check_*.py`, `engine/src`, regress logs | `output-contract.md` |
| `tools/cleanup_collisions.py` | every translation unit through `clang -fsyntax-only` without an error limit, with the override and recursion warnings: the collisions of a rename found before the full build (wave 2) | the compile database | stdout |
| `tools/cleanup_asm_compare.py` | one translation unit compiled from an older commit and from this tree, assembly compared with the names masked: judges a `DIFFERS` of the fingerprint (wave 2) | `git archive`, the compile database | |
| `tools/cleanup_density.py` | the code's density: blank share, runs of 40+ non-blank lines, lines with two statements, one-line `if`s, lines over 120 (wave 1b's before/after) | `engine/src` | a table |
| `tools/cleanup_paragraph.py` | blank lines by seven switchable, tested rules (`trailing`, `comment`, `decls`, `after-block`, `before-jump`, `members`, `split`); never code tokens, strings, macros, tables or generated files | `engine/src` | the sources (`--apply`) |
| `tools/cleanup_line_refs.py` | rewrites line citations (a source file's name, a colon, a line number) in docs, comments and tools through the diff of a line-moving change | `git diff`, the docs | the docs, the sources' comments |
| `tools/format.sh` | clang-format with the repository's `.clang-format` over the changed files or the whole tree; `--check` for CI and `regress.sh` | the sources | the sources |
| `tools/cleanup_common.py` | what they share (the repo, comment/string masking, the reserved names) | | |
| `tools/test_cleanup_tools.py` | their tests | | |

The earlier prototypes stay as they were: `tools/cleanup_measure.py`, `tools/cleanup_hunt.py`, `tools/cleanup_symbol_census.py` (which gained a `build_rows()` function the map generator calls, scoped enumerators and the recognition of `m_Name` members) and `tools/check_comment_preservation.py`.

## The procedure for one batch of work

This is what wave 1, 2 and 4 run per batch (a folder, a family of names). The dry run on `rabbids/music/` ran exactly this, and its commit message has the numbers.

1. Before: `git status` clean, the build up to date (`ninja -C engine/build -j2`), then the baselines:
   `tools/cleanup_fingerprint.py snapshot before.json`, `tools/check_comment_preservation.py snapshot cp.json --docs`, `tools/cleanup_names.py seed seed_before.csv`; `tools/check_doc_paths.py --baseline docs/after-finishing/doc-paths-baseline.txt` must pass.
2. Propose: `tools/cleanup_names.py propose --path <folder>`; a reviewer reads the rows, fixes `new_name`, `source`, `reason`, and adds the rows the rules cannot (a reflected field that is not `m_...`); `tools/cleanup_names.py validate` is clean; `tools/cleanup_names.py approve --path <folder> --kind ... --reviewed "who, how"`.
3. Symbols: `tools/cleanup_rename.py --dry-run --path <folder>` (edit counts per row and per file, nothing written), then `--apply --docs rewrite --comments rewrite --mark-applied`.
4. Files: `tools/cleanup_move.py --dry-run --path <folder>`, then `--apply --docs rewrite --comments rewrite --mark-applied`. Renames before moves: the symbol rows name the pre-move paths.
5. After: `ninja -C engine/build -j2` (zero new warnings), then
   - `tools/cleanup_fingerprint.py snapshot after.json` and `compare before.json after.json --map docs/names.csv`: `IDENTICAL`;
   - `tools/check_comment_preservation.py compare cp.json --docs`: nothing lost;
   - `tools/cleanup_names.py seed seed_after.csv` and `census-check seed_before.csv seed_after.csv`: the names that changed are exactly the map's;
   - `tools/check_doc_paths.py --baseline ... --map docs/names.csv`: no new miss, and no mention of an old name the rewrite left;
   - `tools/regress.sh --texts -j 2 --only <substring>` and `--renders -j 2 --only <substring>`, one substring per call, identical to the baselines, never `--update`; with `ZD_SAVE_DIR` and `ZD_CONFIG_DIR` set to scratch folders in the same command;
   - `tools/cleanup_output_contract.py check --logs out/regress/new --against out/regress/base`: no drift.
6. Commit: renames and moves in one commit per batch, the commit message saying which rows (by `--path`), the dry-run numbers and the checks; `git diff -M --stat` shows renames plus reference lines only.

## 1. The rename map: `docs/names.csv` and `tools/cleanup_names.py`

The register of every symbol that is renamed, and of the names that are kept on purpose. A row is one symbol; the file is sorted (kind, scope, name) and written by the tool, so a review diff shows only the changed rows. The columns:

| column | meaning |
|---|---|
| `kind` | `namespace`, `type`, `function`, `method` (a member function: its scope is a type), `member`, `constant`, `enumerator`, `macro`, `folder`, `file` |
| `scope` | the C++ scope (`rabbids::MusicPlayer`); for a file or folder its parent folder |
| `old_name`, `new_name` | the name now and after; equal for a row that records "kept: the game's name" |
| `old_file`, `new_file` | the file where the census found the declaration or definition; for `file` and `folder` rows the repo-relative path before and after |
| `original_name` | the game's own name when one is known (the DLL's, the exe's, the AI table's, the reflected field) |
| `source` | where `new_name` comes from: `dll-string`, `exe-string`, `reflx-field`, `abi-map`, `data-name`, `ps4-eboot`, `ps4-prx`, `lyn-jd4`, `lyn-wiiu`, `docs`, `invented` (the two `ps4-` sources are the game's own spelling like the PC ones, for a string only the PS4 build has: [ps4-names.md](ps4-names.md)) |
| `evidence` | free text; `virtual-override` (an override of a base slot), `enum class Name` / `enum Name` (the enumerator rules depend on it), `plain-struct` |
| `reason` | the rule id (D1, D2, D3, D5) or a sentence; `overload-ok` says a reviewer accepted a merge into an existing overload |
| `status` | `proposed` (a rule produced it, nothing is decided), `approved` (a reviewer accepted it: the applier may apply it), `applied` |

Subcommands: `propose --path P [--kind K]` adds rule-based rows for the symbols under P (never overwrites a row that exists, so a reviewer's edits survive); `validate` checks the map and exits 1 on an error; `approve --path P --kind K --reviewed TEXT`; `seed OUT` writes the full census (about 23,600 rows) in the same format, for browsing and for `census-check`; `census-check BEFORE AFTER` compares two seeds with the map; `sort`; `stats`. The seed is not committed (it is regenerated in 3 s); `docs/names.csv` holds only decided rows.

The rules `propose` knows (each cites its decision): `zd_Name` types and functions lose the prefix (D1; functions become camelCase, a leading acronym is lowered whole: `MDFGet` becomes `mdfGet`); a member whose layout comment names a reflected `m_Field` takes that name (D2); `enum class` values lose their `k`, unscoped enumerators gain it (D5); a snake_case file is named after the class it holds when the file name matches a type in the file (a header `human_puppet_fps.h` becomes HumanPuppetFPS.h) and otherwise gets a PascalCase guess marked `[review]` (D3). An override of an ABI slot is proposed with `evidence=virtual-override` and a reason that says to rename the slot and all its overrides together.

What the validator refuses (errors) and flags (warnings):

- bad vocabulary (kind, source, status), a missing `new_name`/`source`/`reason` on an approved row, a duplicate row, an illegal identifier, a C++ keyword;
- the convention of the kind (N1 to N9 of [cleanup-plan.md](cleanup-plan.md) 4.8): PascalCase types, camelCase functions, `m_Name`/`name_`/`name` members, `kName` constants, PascalCase `enum class` values and `kName` unscoped ones, UPPER_SNAKE macros, lowercase namespaces, PascalCase files, lowercase or PascalCase folders; a new name with a `zd_` prefix; the game's own names are accepted exactly as spelled;
- **reserved names**: a row whose `original_name` equals its `old_name` (the game's own spelling: D6) renamed; an AI-table native renamed; a row whose source is game-sided whose `new_name` is not the original; any `ZD_*` environment variable name or regress case name as old or new name;
- collisions: two different old names becoming the same new name in one scope, a new name that already exists in its scope (the census says which names are there; `zd_Update` against `update` is the case: an override or overload merge must say `overload-ok` after review), two paths becoming the same path (compared case-insensitively), a case-only file rename, a destination that exists;
- warnings: an abbreviation of the 4.2 list in a new name, a name of 1 to 3 characters, an enumerator row without its `enum` evidence.

## 2. The rename applier: `tools/cleanup_rename.py`

Applies the `approved` symbol rows (not `file`/`folder`) through clangd, as the compiler sees the symbol: a method with its declaration, definition and every use, an overload alone, and not another class's member of the same spelling (the test and the dry run both exercise that).

How a row is found: every code token with the old spelling in the row's file and its `.h`/`.cpp`/`.mm` twins whose C++ scope (the brace structure plus an `X::` qualifier) equals the row's scope is a candidate position; clangd renames the symbol under it; a position already inside an earlier edit is skipped, so overloads and a declaration/definition pair cost one request each. The files that mention an old name (a whole-word search) are opened in clangd first and the applier waits until each is parsed (a `documentSymbol` request per file): clangd's dynamic index knows a file's references only after the parse, and a rename asked earlier silently misses uses (the first version did, and the check below caught it). No background index of the whole project is built; `--jobs 2` keeps the machine usable.

A batch is one snapshot: all rows' edits are collected against the same file contents, verified (each edited range must hold the old identifier of some row of the batch), merged and written together; `--batch-size N` splits a long list, and a row's scope is mapped through the types already renamed in earlier batches. `--dry-run` prints per row and per file the edit counts and writes nothing. Reports: `edits per file`, and after the edits what clangd cannot see:

- code tokens of the same spelling that clangd did not edit: if the census says the spelling belongs to this symbol alone, it is `MISSED` (exit code 1; the build is the other judge); otherwise they are other symbols of the same spelling and are left alone (the music dry run lists 122 of them, in 44 files);
- comments, string literals (never rewritten: they may be reflected field names or printed lines), docs, scripts, CMake, shaders: counted per file; `--docs rewrite`, `--comments rewrite`, `--tools rewrite` rewrite them, but only a name that is unambiguous (every symbol of that spelling is in the map with one new name) and distinctive (an underscore, or mixed case of six or more letters); `--fallback token` also rewrites left-over code tokens under the same rule;
- virtual overrides: skipped unless `--overrides` (clangd renames the whole hierarchy, which is the ABI wave's job, in one commit on both sides).

Limits: it renames what clangd resolves, so a macro body, a name inside a generated header (`abi/ai_function_table.h` is regenerated by `tools/abi_table.py`: change the generator instead) or a file missing from the compile database (CMake's compile_commands.json) is not reached; `--max-files` stops a name used in too many files for one snapshot. A header that no translation unit includes is opened on its own and clangd guesses its flags. Objective-C++ (`.mm`) goes through the same path; the host wave will show whether it is as good there.

## 3. The file mover: `tools/cleanup_move.py`

`git mv` plus every reference, with a dry run that lists them. A folder row moves every tracked file below it; a file row names the file's final path and wins over a folder row above it. It refuses a destination that exists, two sources for one destination, and a case-only rename. In order:

1. Includes: each `#include "x"` is resolved as the compiler does (the includer's folder, then the include roots: `engine/src`, `engine/src/lyn`, `engine/src/host` and the gamecode's aliases `abi/ gear/ rabbids/` (the layout since wave 1); `--roots-file` replaces the table). When its target or its includer moves, the line is rewritten in the style it had: the same root when that still holds (a root that is a moved folder moves along), else the first root the new path is under, a relative include stays relative.
2. Path mentions in CMake lists, `tools/*.py`, `*.sh` (the regress boundary check), data tables, docs and source comments: a path is found as written in the repository form, without `engine/`, without `engine/src/`, and relative to every include root; whole-path only. Scripts and CMake are always rewritten; docs and comments only with `--docs rewrite` / `--comments rewrite` (they are listed otherwise); `docs/names.csv` and the facelift tools' own files are never touched (their examples name real paths).
3. What it lists for a human: a mention of the parent folder of a moved folder (`engine/src/rabbids/**/*` in `regress.sh`), a folder named as a bare word in a CMake `foreach`, bare file names in docs (`--basenames`, rewritten with `--docs rewrite` when unique and distinctive).

Limits: a path built from pieces in a script, a file name in a string of the program, the `ZD_GAMECODE_INCLUDE` symlink names (derived from the folder names in CMake: wave 1 edits that `foreach` by hand), a file that two roots could both name (the first root wins, as the compiler's search order is not read from CMake).

## 4. The object-code fingerprint: `tools/cleanup_fingerprint.py`

`snapshot OUT` disassembles every object of the build's own targets (the list comes from the compile database, so objects left over from renamed sources do not count; `--deps` adds the third-party ones) with Xcode's `llvm-objdump -d -r`, masks the names and hashes each function. Per function the instruction text is kept with absolute addresses removed; the function's own name becomes `SELF`; a data reference becomes the order of its first appearance (`S1`...); a call becomes the structural hash of the callee's body when the project defines it, else the demangled name with every identifier that is not `std::` masked; compiler-made labels (`ltmp3`, `l_.str.2`) stay. `compare A B [--map docs/names.csv]` pairs objects by source path (moved files through the map), then by content, and says `IDENTICAL` or lists the objects whose function sets differ with the first functions that do. Section sizes (without debug info) are compared too and listed apart: a renamed polymorphic type changes its RTTI name and so a data section's size while the code stays the same.

Verified: two snapshots of one build are identical; the one-symbol rename of the music dry run (apply, rebuild) is `IDENTICAL`; changing one constant (`-1` to `-2`) in the same file makes the two affected objects `DIFFERS` and exits 1; reverting the rename (`git checkout`, rebuild) is `IDENTICAL` to the first snapshot. `host/overlay/build_info.cpp` and `status_overlay.cpp` embed the commit, date and dirty flag and are reported as `ignored (build stamp)`.

Limits (so nobody over-trusts it): it sees the compiled code, not the source, so a change that compiles to the same instructions is `identical` (that is the point of a rename check); a call retargeted to another function with the same body, or a data reference swapped for another of the same shape, is not seen; merged or split translation units and moved functions legitimately differ (`tools/regress.sh` is the check there); both builds must use the same compiler, flags and build type; a string that contains an old name stays in the program (and is reported by the applier). A full snapshot of the 1,092 objects takes 10 s at `-j2`; a compare under 1 s.

**When files moved (wave 1): `snapshot --like BEFORE.json --map MAP`.** A function that several objects define (an inline or template function) takes the hash of the first definition seen, and the objects are processed in sorted key order, which contains the source path: a move that re-sorts the objects changed those hashes and so their callers' (22 objects falsely `DIFFERS`). `--like` processes the objects in the order of the earlier snapshot, through the same move map; then the same build compares `IDENTICAL`. `MAP` is `docs/names.csv` or any CSV with the same columns whose `folder` and `file` rows (`old_file`, `new_file`, status `applied`) say where sources moved.

## 5. The doc checker: `tools/check_doc_paths.py`

Scans every `*.md` of the repository for dead links (`[text](path)`), dead anchors (`file.md#heading`), backticked and code-block paths that name no file (tried relative to the doc, the root, `engine/`, `engine/src/`, the shaders and each include root) and backticked bare file names with a source extension that no tracked file has. With `--map docs/names.csv` it also lists the mentions of an old name of an approved or applied row (identifiers and file names). Paths into game data (`references/`, `out/`, `Data/`), absolute paths and URLs are not checked. `--write-baseline FILE` stores the current misses; `--baseline FILE` reports only new ones and exits 1 on any.

Today's baseline, `docs/after-finishing/doc-paths-baseline.txt`, accepts 119 misses in 102 docs, which are either stale or shorthand (the save manager's source now lives in a `save_manager/` folder the docs do not name; 20 shader paths are the original `.fx` names the docs cite on purpose; the plan's own future paths). The baseline can only shrink: a doc fix that removes a miss should remove its line.

## 6. The output contract: `docs/after-finishing/output-contract.md` and `tools/cleanup_output_contract.py`

Generated (`generate`), committed, and checked (`check`). The extractor reads the check scripts with Python's `ast` (nothing is run): every `re.compile/search/match/findall/finditer/fullmatch/sub/split` whose pattern is a string, every `"text" in out` or `out.startswith("text")` on something named like an output, the regex flags, and the **anchors** of each regex: its literal parts of four or more characters, with digits split out (a digit in a regex is usually a format's output), which are what the app has to print. Today: 186 check scripts read, 105 run the app (name ZOMBI, HEADLESS, subprocess or a dev tool), 98 of those match its output with a regular expression; 627 regexes and 299 literal checks in all. (The plan counted 102 of 226 scripts: it counted every script in `tools/`, this reads the `check_*` ones.) Each script's regress case is read from `tools/regress.sh`.

`check` has two parts. Static: every anchor of the scripts that run the app must occur in a string literal of `engine/src` (adjacent literals joined, simple escapes undone); 348 do not (the script prints them itself, they are built from pieces, or they are Python source text a script matches): they are in `docs/after-finishing/output-contract-baseline.txt` and only a new one is an error. Dynamic: `--logs out/regress/new --against out/regress/base` runs every regex over the `*.log` and `*.txt` of both directories; a regex that matched a baseline log and matches none now is `DRIFT` (exit 1). Run on the dry run's cases: 120 regexes matched the baseline logs, 120 still match. Over the full 1,100-file baseline it is slow (a regex per log; minutes), so run it on the cases a batch ran.

Limit: it knows what the scripts match, not what they compute from: a script that counts lines or reads the n-th column without a regex is not listed. Waves that touch diagnostics (wave 3) re-run `generate` and `check`; a legitimate change of a printed line edits the script in the same commit.

## Wave 0's dry run: `rabbids/music/`

The leaf folder chosen is `engine/src/rabbids/music/`: 4 files and 307 lines (`MusicManager`, `MusicPlayer`), included from 6 files, all in the gamecode, with no other folder's state in it, mentioned in 3 docs, one data table and the CMake list, and with regress cases that exercise it (the `sound_music_*` family, `sound_ravens_music`, the `tower_*` cases that print `--music`). It has exactly the kinds of thing the later waves have: a `zd_` function, members that mirror reflected fields (`m_Test1`, and four that are not `m_...`: `music_ID`, `music_Priority`, `music_Priority_Playing`, `music_Delai`, `AlreadyPlayed`), snake_case files, docs that cite its paths, and three overrides of ABI slots (`zd_Init`, `zd_Reset`, `zd_Update`) that it correctly leaves alone.

Applied (rows in `docs/names.csv`, all `applied`): the one `zd_` function (the music log hook) becomes `musicLog` (D1); fourteen `MusicPlayer` members take their reflected names (D2); the four files become MusicManager and MusicPlayer, header and source (D3). Results are in the commit message of the dry-run commit.

## Recommended refinement of the wave plan

Found while building and running the tools:

1. **Wave 2 (names) is mostly the ABI slots.** Of the 1,097 `zd_` function definitions 742 are overrides of ABI slots (`zd_Init`, `zd_Update`, `zd_PosGet`...); 787 of the 1,334 `zd_` symbol rows have a globally unique spelling, 489 have a bare-name twin. So split wave 2 into 2a: the ABI slots and their overrides in one commit on both sides (clangd renames the hierarchy from the base class; `--overrides` with the abi folder in `--path`; the generator `tools/abi_table.py` changes first), and 2b: everything else, folder by folder, where the unique `zd_` spellings can use `--fallback token` and clangd only for the shared ones. The applier opens every file that mentions a name, so a whole-tree rename of a common spelling is a job of minutes and gigabytes, not seconds: batch by folder (`--path`) and by `--batch-size`.
2. **Do the facelift's file moves per folder, together with that folder's renames.** The mover and the applier compose (symbols first, then paths) and a folder commit is reviewable alone; waves 1 and 4 then share the procedure. Wave 1's top-level moves (`core` to `gear`, `engine` to `lyn`, `rabbids` to `rabbids`) are the one place the mover's root table changes: do them one top folder per commit with `--roots-file`, and fix the CMake `foreach(dir abi core ...)` by hand.
3. **Run the checks after every batch, not once per wave.** The fingerprint compare takes 10 s, the census check 6 s, the doc checker 0.3 s; only regress takes minutes. That costs nothing and turns "something in this wave broke it" into "this folder".
4. **Review the proposals, not the applications.** The validator and the identical-code fingerprint make a wrong application visible, but a wrong *name* is only visible to a reader: put the review into the map (a row has `reason` and `evidence`), and let the user spot-check by `source` (4.8 N11).
5. **Add D2's gap to the plan**: reflected fields that are not `m_...` keep their exact spelling (done in 4.8 N5).
6. **Delay the formatter.** D7 is approved only in principle; the facelift does not need it until its last pass.

## Wave 1 notes: moving whole folders

What the top-level moves taught ([cleanup-plan.md](cleanup-plan.md), section 12):

1. **A folder row whose name is an ordinary word is dangerous.** The mover spells a moved folder as every include root would (`mot` for `physics/mot`, `core` for `core`, `anim` for `anim`) and rewrites the bare spelling wherever it is found as a whole word: a folder row `core` to `gear` found 7,268 mentions (`core::Vec3`, the namespace). For a folder named like a namespace, a word or a module, give one `file` row per file, or move module by module with a wrapper that drops the root-relative spellings whose new path is not under the same root. A root-relative spelling of a flattened module (`mot/body.h` stays `mot/body.h`) needs no rewriting at all.
2. **Roots decide the include style.** The tool rewrites an include in the style it had, through the first root that reaches the target. Put the new roots first in `--roots-file` (`engine/src/lyn` before `engine/src`), or a flattened module comes out as `lyn/mot/body.h`. A root's prefix is never changed (a `core` include keeps the `core` prefix): rename an alias prefix with a plain text pass (wave 1: `core/` to `gear/`, `reflx/reflection.h` to `rabbids/reflx/reflection.h`).
3. **Plan documents are rewritten too.** `--docs rewrite` also edits [cleanup-plan.md](cleanup-plan.md), which describes the layout as it was: read its diff and restore the "A becomes B" sentences (wave 1 did, by hand).
4. **What the mover does not see** and wave 1 edited by hand: the CMake `foreach(dir ...)` that makes the gamecode's include root, the `target_include_directories` lines on a moved root, the boundary regex in `tools/regress.sh`, the include roots in the tools themselves (`cleanup_move.py`, `check_doc_paths.py`), a check script that reads the source tree (`tools/check_player_ui.py`), `tools/abi_table.py`'s `#include "..."` inside a Python string, and a stale `build/gamecode_include/<alias>` symlink (harmless; the build dir is ignored).
5. **`regress.sh --texts --only <no such case>` is the include-boundary check on its own** (it runs the boundary test first, then no case).

## Wave 2 notes: removing `zd_` and the style renames

What the symbol waves taught (details and numbers: [cleanup-plan.md](cleanup-plan.md), section 12):

1. **`cleanup_rename.py --token-only`** renames every code token of an old spelling in every source file without clangd (comments with `--comments rewrite`, docs and tools with `--docs`/`--tools rewrite`, strings never), and applies every approved row of the spelling together, whatever `--path` says. It is exact for a name that means one thing everywhere: a virtual slot `zd_Update` is one spelling in the base class and in every override on both sides of the boundary, which is why wave 2a is one commit. It refuses a spelling whose rows have different new names or whose name is not distinctive (`zd_on`: renamed by hand). It is wrong for anything that needs scope (a member `life_` of one class) and for any new name that meets an existing symbol: that is what the next two points are for. `--keep PREFIX` leaves a docs/tools prefix alone; the facelift tools' own files and `docs/names.csv` are always kept (their examples name real symbols).
2. **A rename can capture a method.** The first 2a attempt renamed `zd_Update` to `update` everywhere, and 17 classes that already had their own non-virtual `update`, `start` or `reset` (the managers') silently became overrides of the slot: the build was clean, the engine would have called them twice. The object fingerprint reported 50 objects. The fix is to rename the existing method first, by scope with clangd (a descriptive name: `managerUpdate`, `callbackUpdate`, `effectStart`), and then the slot. `tools/cleanup_collisions.py` now finds those before a build (`-Wsuggest-override`, `-Winconsistent-missing-override`, `-Woverloaded-virtual`, `-Winfinite-recursion` over all translation units): run it after every token rename.
3. **A type that sits beside an interface of the same new name.** `zd_Ray` becoming `Ray` meets the engine's own nested `Queries::Ray final : zd_Ray`; the same for `Path`, `Result`, `Entity`, `InterfaceRegistry`: the engine's implementation takes `...Implementation` first (rows in `docs/names.csv`). The syntax-only pass lists each of them as `base class has incomplete type`.
4. **The census mislabels `struct X::Y {` as a method** (nine nested types: `ChunkCache::Workers`, `Stream::Impl`...): proposing a camelCase name for them was wrong and was dropped; check a PascalCase `method` row before approving it.
5. **Docs and comments are not rewritten for words.** `--docs rewrite` treats a name of six letters with mixed case as distinctive: an enumerator `Shadows` became `kShadows` inside `include/Shadows.h` in a doc. Use the rewrite for `zd_` spellings and reflected-member names, not for enumerators or short method names.
6. **The fingerprint's `DIFFERS` on a renamed object** can be the structural hash of a callee chain visited in another order: `tools/cleanup_asm_compare.py FILE --base REV` compiles both trees and compares the instructions (it printed only RTTI name strings and the names of local constants for the 5 objects of wave 2).
7. **`cleanup_names.py census-check` limits**: it keys a row by its scope's name at the census, so a row for a member of a class that an earlier batch renamed is `unexpected` by one (the enumerators of `BehaviourLadderGrab::Kind`), a `zd_` data member is invisible to the census before the rename (`effectHooks_`...), and a declaration the formatter rewrapped can count once less (`ladderCurves_`, `methods_`). Each is listed in the wave's status.
8. **Do not run two `ninja` at once** in one build directory: the second recovers a truncated `.ninja_deps` and rebuilds everything, every time, until the log is rewritten by one clean run.
