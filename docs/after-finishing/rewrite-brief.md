# The readability rewrite of merged gamecode files (wave 4): the brief the 4.1a/4.1b agents worked from

You rewrite a few files of the gamecode so that anybody can read them ("chef's kiss"): descriptive names, one statement
per line, blank lines between steps, no crammed code, no hex soup. **Behaviour must stay exactly the same**: after your
edit the compiled code of each file is compared function by function with the code before (names masked), so only edits
that compile to the same instructions are legal (see "What you may change"). Your files are listed in the assignment; do not touch any other file (other agents edit theirs at the same time), and
do not use git (the lead commits).

## Read first (skim, 15 minutes at most)
- `CLAUDE.md`, `docs/conventions.md` (sections 1, 4, 7), `docs/fidelity.md` (the first screen).
- `docs/after-finishing/merge-worklist.md`, the section "What the readability rewrite covers".
- Your files' own comments: they carry the evidence (0x... addresses, `[V]` / `[I]`, `T###`, `OT-####`, `docs/...`).

## Hard rules
1. **Keep every comment** (address citations `0x...`, `[V]`/`[I]` markers, `T123`, `OT-1234`, `docs/x.md ...` references,
   `+0xNN` offsets, Ghidra names, "why" sentences). You may move a comment with its code, wrap it, or add comments; you
   may not delete or shorten one, and a comment that holds an address is never reflowed or merged with another. A
   scripted check counts these tokens project-wide before and after.
2. **No behaviour change.** No reordering of statements that have effects or reads of changing state; no new early
   returns; no changed evaluation order of function arguments; no changed types or integer widths; no `const`/`auto`
   tricks that change a conversion; the same conditions in the same order (you may add parentheses, split `a && b` over
   lines, give a condition a named `bool` only when it is evaluated at the same point and has no side effect). Floating
   point is the danger: keep the same expression shape (`a * b + c` stays `a * b + c`; do not factor, reassociate,
   introduce intermediates that change rounding, or turn `x / y` into `x * (1 / y)`). Splitting an expression into named
   `const f32` intermediates is fine when each intermediate is the exact subexpression and is used once, in order.
3. **Do not rename anything another file can see**: classes, methods, public/protected/private members that are used
   in other files, enumerators, free functions with external linkage, registered class names (`kClassName` strings),
   reflected `m_Name` fields. When in doubt, grep (`rg`/`grep -rn NAME engine/src`). You may rename: local variables,
   function parameters (in the declaration and the definition), lambda parameters and captures, file-local helpers
   (anonymous namespace), private members that nothing outside the class uses (spelled `name_`), and add new things.
4. **Build checks, not builds.** Never run ninja, cmake or git. After each file edit run
   `python3 tools/cleanup_tucheck.py --syntax --build-dir <your build> <your .cpp files>`
   (the compiler's errors and warnings; no new warning is allowed) and, before you report,
   `python3 tools/cleanup_tucheck.py --build-dir <your build> <your .cpp files>`:
   it compiles your file with the build's flags and compares its object code with the object the build holds, made
   before your edits (the lead builds once before the agents start and does not rebuild while they work). It must say
   `IDENTICAL`, **except** for the functions you cut into steps (listed as CHANGED for the whole function and APPEARED for
   the steps: expected, and only those). Any other CHANGED / DISAPPEARED / APPEARED line is a mistake in your edit
   (a reordered read, a changed conversion, a changed constant, a lost `const`...): find it by bisecting your edit
   (check the file again after each group of changes) and fix it. A header-only edit is checked through the `.cpp` files
   that include it (check the one or two main ones).
5. **Format**: run `tools/format.sh <your files>` at the end (clang-format with the repository's style; 120 columns).
   It keeps one-line `if (x) return;`. Run it before the last tucheck.
6. **Do not create other files or other public headers.** New constants and helper functions go into the file that uses
   them (an anonymous namespace at the top of the `.cpp`, or the class's private part in the header when the header
   needs them).

## What to do in each file
1. **File comment.** The file starts with a generated comment (`X (header): classes. Folded together in wave 4 ...`).
   Replace it with a real one, 4 to 10 lines, plain words first: what the file holds and what each class does in one
   phrase, with its table slot id (the number `id()` returns) where the class has one; a line `Was: behaviour_x.h /
   behaviour_x.cpp, ...` for each source file it was folded from (the generated list has the names); the docs that
   specify it (`docs/player.md, Behaviours`, ...) taken from the comments below. Keep the class comments that follow
   (they carry the addresses); a class comment you may only add to.
2. **Local names are words**: `p` becomes `puppet`, `a` becomes `actor`, `c` the camera, `m` the matrix or the manager
   (what it holds), `e` the entity/entry, `s` the state or the signal, `d` the direction, `n` the count, `tmp` what it
   holds, a decompiler name (`fVar4`, `local_c`, `param_2`) what it holds. Loop indices (`i`, `j`, `k`), vector
   components (`x`, `y`, `z`, `w`), an interpolation factor (`t`), `dt` and `id` may stay. Parameters too (header and
   definition). A name says what the thing is: `jammer`, `lookStart`, `walkInTime`, not `v1`, `tmp2`, `res`.
3. **Every hex literal and every bare count gets a name or a one-line comment.** Action ids, generic-action ids
   (`0x10001E`), signal-list ids (`6005`), menu or button codes, template and bone hashes (`0x9FD413BF`), flag bits,
   channel masks, counts (`0x60` slots): a named `constexpr` (`kName`, PascalCase after the k, in the anonymous
   namespace near the top of the `.cpp`, or a class constant in the header) with a one-line comment saying what it is
   and the address it comes from when the surrounding comments give one (`constexpr i32 kBoohDeathGenericAction =
   0x10001E;  // the jammer's death scream (0x10262980)`). Group related ones (the actions of one behaviour) in one block
   with a short heading comment. Keep the value's hex spelling in the definition. `0`, `1`, `-1`, `2`, `0.5f`, `1.0f`, `0.0f`,
   `1e-07f` guards, bit masks used once with an obvious comment, array indexes of vector components: leave. A table
   keeps its values (they are the DLL's: `[V]`) and gets a header row of names as a comment. If the same literal means
   the same thing in two places of your files, one constant. A literal that you cannot name (the meaning is unknown)
   gets a one-line comment `// [I] unknown: ...` only if the surrounding comments already say it is unknown; otherwise
   describe what the code does with it.
4. **Giant functions** (the lead lists them in your assignment): cut a function of more than ~120 lines at the seams of
   the original (a phase, a switch arm, an early-out) into private member functions or file-local functions with names
   that say the step (`walkInStep`, `placeAtDoor`), called from the original function **in the same order**, passing
   what they need (a struct for many locals is fine); the original keeps the `// 0x...` address comment on its first
   line and each step cites the address range it mirrors when the comments give one. A step that returns early becomes
   `if (step()) return x;` with the same result. No other function is split. State machines get one function per state
   only where you are told to.
5. **One statement per line**, a blank line between the steps of a function, lines of about 120 characters at most (the
   formatter wraps code; you place the breaks that make it readable), `if (a) { b; c; }` on one line is expanded;
   `if (x) return;` and `for (...) single;` forms may stay when short. No nested ternary: an `if`/`else` chain or a small
   local lambda or helper (same evaluation order and side effects). Long boolean conditions: one clause per line.
   `tools/cleanup_paragraph.py` places some blank lines automatically; run it last:
   `python3 tools/cleanup_paragraph.py --apply <your files>` (see its header for the rules; read the result).
6. **Decompiler leftovers** in comments stay (they are evidence). In code, a `// 0x...` comment that sits on the line of
   the code it mirrors stays on that line, or on the line above it.

## What you may change (everything compiles to the same instructions)
Names of locals/parameters/private things, named constants for literals (same value, same type: a `constexpr i32` for an
`int` literal, `constexpr u32` where the literal was used as `u32`, `f32` for float literals with the same `f` suffix; if
a literal was compared with an `i64`, make the constant `i64`), line breaks, blank lines, braces, comments, the order of
*declarations* (not statements with effects), `static`/anonymous-namespace placement of file-local helpers, splitting the
named giant functions.

## New names: tell the lead
At the end, report the new names you added or renamed (constants, helper functions, types), one per line as
`kind | scope | old name or - | new name | meaning`. (The lead registers them: `docs/names.csv` takes an `added:` row per new name, generated from the census; see facelift-tools.md, section 1.) Also report: the files you changed, the
result of `cleanup_tucheck.py` for each file (paste its output), anything you could not name or were unsure about, any
literal you left on purpose and why, and any comment you were unsure whether to keep (you keep it).

## Your assignment
(the lead's message: the files, the giant functions to cut, the pragmas to leave where they are)

## What 4.1a and 4.1b taught (read before you brief the next agents)

- **A hex literal in rewritten code gets a name or is `[I]`.** A table of the DLL's values keeps them, with a header row. If the meaning is not traced, name it by what it does at the use site and say `[I]`; do not leave a bare `0x` in code.
- **Never rename a member that another file uses.** One agent renamed `BehaviourHit::m_UseHeadHealth` (reflected-style spelling, used by the zombies' reaction): the build of another file caught it. `grep -rn NAME engine/src` first.
- **A local helper must not hide an enum or a constant of a shared header** (`kBehaviourReload` in an anonymous namespace became ambiguous when `Behaviour.h` named the slot ids): after a header gains names, build everything.
- **`-ffp-contract=off` and `#pragma clang fp contract(...)`**: leave both where they are, with their code. A rewrite that moves a pragma, or splits an expression into intermediates, can change the rounding. `cleanup_tucheck.py` tells.
- **Nested ternaries**: an `if` chain or a helper sometimes compiles to other instructions (selects against branches). Try; if it differs, keep the ternary and say why in a comment.
- **A step function that the compiler inlines** shows as CHANGED only; one that it does not shows as APPEARED too. Neither is a failure; anything else listed is.
- **`tools/cleanup_paragraph.py --apply FILE` and `tools/format.sh FILE`** last; `format.sh` does not align trailing comments across blank-line groups, so align a constants block by hand once and leave it.
- **Do not cut a function in a unit built with `-ffp-contract=off` when it calls a header inline function** (`mulRows`, `inverseRows`, `matrixSlerp`, `rotationAbout`: `Rabbids/Math/Matrix.h`). The original calls the copy the linker keeps (built fused in another unit); the cut makes the compiler inline the unit's own (unfused) copy, and a few thousandths of a unit of drift reach the regress after some hundred ticks (`BehaviourPairedAction::align` did, and stays whole). `cleanup_tucheck.py` shows it as a function that DISAPPEARED (`mulRows`...): treat a vanished header function as a failure, not as an artefact.
- **The fingerprint's per-function hash and a count of float operations do not show this**; the regress does, and only some cases. The assembly of the cut function and the list of disappeared functions are the check.

## What 4.2a and 4.2b taught (add to the brief of the next agents)

- **A named local that makes the compiler store things in another order is a change.** `InterestManager::select`: naming the cache entry's timer as a `const f32` local moved the zombie pointer's store; the expression went back into the `push_back({...})` call, with a comment. Same for a named distance in `actorsWithin` (other block layout) and an if chain for the easing clamp (it compiled to other instructions): try, check with `cleanup_tucheck.py`, keep the original shape with a comment when it differs.
- **`push_back(kConstant)` takes the constant's address**: a `constexpr` that was a literal changes the instructions (`u32(kLinkTypeLadder10)` keeps the literal's shape).
- **A cut's `cleanup_tucheck.py` list is not the judge; `cleanup_asm_compare.py FILE --base HEAD --merged-from FILE` is.** It says how many functions are equal, which differ and which appear; count the float mnemonics of the differing lines (a ten-line tally of `+f...`/`-f...`). No function may be "only before".
- **The comment check's tokens**: `docs/x.md 7.6` followed by a full stop at the end of a line is another token than followed by a sentence; a hex literal that becomes one constant loses occurrences (list them in `comment-preservation-allow.txt`).
- **Names that two parts of a file define differently** (a `kNeck` of two types) stay distinct; the identical ones keep one copy and the pointer comment keeps the citations.
