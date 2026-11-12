# Open traces

Everything the docs and the code comments say is **explicitly not mirrored, not traced, not implemented, not built, not decoded, left open or still to be checked**, collected once, de-duplicated, verified against the code where the sweep could, and sorted into five categories so it can be worked one category at a time. It exists to make the project feel complete: each item can change behaviour however slightly, so none is dropped as "minor" unless it cannot change anything observable (libm last bits, log wording, debug text; those are not listed). Plain `[I]` stand-ins that state no missing piece are not listed either; they live in [deviations.md](deviations.md) (Temporary).

Written 2026-11-11 from a docs-and-code-comments sweep (read and grep only; nothing was built or run). Sources: every non-retired row of [deviations.md](deviations.md) (the permanent table and T1 to T321), [known-bugs.md](known-bugs.md), [roadmap.md](roadmap.md), [player.md](player.md), [levels.md](levels.md), [engine.md](engine.md), `docs/formats/**`, `docs/gameplay/**`, `docs/gpe/**`, and the comments in `engine/src/**` and `tools/**`. The after-finishing docs are excluded. 1,475 raw findings from 11 sweeps merged into 1194 items; where two sweeps disagreed on an item the one with the longer evidence decided, and a "see" in the Needs column cross-references other items that cite the same address.

**How far to trust a row.** The A, B and E calls are readings of the docs checked against the code by grep and `git log -S`, not Ghidra sessions. A row whose verification says "status not verified" or "may be STALE" rests on the doc wording alone and must be re-checked in the code before work starts; some B rows say a census is needed (if it finds a shipped user the row moves to A). An item that turns out already done is a category D finding: delete the row and fix the text.

## 1. Counts

| Category | Meaning | Items | File |
|---|---|---:|---|
| A | traceable and implementable now | 300 | one file per agent group, below |
| B | unreachable with shipped data | 345 | [b.md](open-traces/b.md) |
| C | needs a retail check by the user | 197 | [c.md](open-traces/c.md) |
| D | stale, duplicate or already done | 166 | [d.md](open-traces/d.md) |
| E | blocked on tooling or a permanent platform adaptation | 108 | [e.md](open-traces/e.md) |
| | total | 1116 | |

By module group (the six groups are also the six agents of category A):

| Group | A | B | C | D | E |
|---|---:|---:|---:|---:|---:|
| physics-world | 53 | 77 | 16 | 3 | 26 |
| rendering | 93 | 63 | 35 | 15 | 8 |
| sound-misc | 41 | 49 | 35 | 69 | 41 |
| player-ui | 89 | 51 | 32 | 21 | 8 |
| enemies-combat | 18 | 46 | 29 | 19 | 2 |
| flow-gpe | 6 | 59 | 50 | 39 | 23 |

Category A by size (S about an agent-hour, M a few hours, L a day or more): S 196, M 99, L 27 (Round 4 of the flow-gpe group closed 27 of its 33: 18 S, 9 M).

IDs are `OT-0001` and up, numbered by category, group and source, and are stable: when an item closes, delete its row and leave the number unused (do not renumber).

## 2. Category A: traceable and implementable now

**How to work it.** Every A item is a piece of the original that the shipped data reaches (or a transcription that a golden or emulator check can prove), so each is worked as in [roadmap.md](roadmap.md) How to work: trace the exe or DLL function, transcribe it, cite the address at the code, retire or shrink the T-row, and run `tools/regress.sh` sized to the change. Where the sweep marked an item "status not verified", first re-read the code: if it is already done, that is a D finding.

**Verification, by kind of item** (the Verification column names which applies):

- *Golden against the exe*: transcribed maths and orderings (MOTION trees, the candidate order, render ties, the occluder planes) get a script in `tools/` that feeds the same inputs and compares with values captured from the exe (the pattern of `tools/motion_ccd_golden.py`); a visible effect also gets a render case.
- *Census*: an item whose reach is a count over the data (a flag, a class, a track family) first gets the census in `data_census`; zero users means it moves to B, recorded in [census](formats/census.md).
- *Headless fixture*: gameplay pieces get a fixture that drives the DLL path (the `--call`, `--seq-done`, `--object-matrix` tools) and a `--texts` run; the real-game side goes to category C.
- *Regression sizing*: gameplay and gamecode, `--texts`; renderer, `--renders`; the physics core, animation, the archive reader and anything both sides use, the full suite (the deletion queue `0x6014C0`, the MOTION trees and the first-load reinit order are full-suite rounds).

**Proposed split: six agents, one per group, so branches touch different modules.** Each owns its group file, the T-rows named in it, and only edits shared files (deviations.md, roadmap.md) in rows it owns, merging main often. Work order inside a group: S items first, M, then L; start the L items with a design note in the spec.

| Agent | File | Items | Size S/M/L | Modules touched (items) |
|---|---|---:|---|---|
| Agent A1: physics, world, navigation, AI, data | [a-physics-world.md](open-traces/a-physics-world.md) | 53 | 27 / 13 / 13 | `engine/world/wor` 20, `engine/physics/mot` 9, `engine/world/obj` 8, `engine/physics/motion` 6, `engine/physics/dyn` 3, `engine/data/txt` 3 |
| Agent A2: rendering and effects | [a-rendering.md](open-traces/a-rendering.md) | 93 | 43 / 40 / 10 | `host/render/metal` 23, `engine/graphics/k3d` 19, `engine/graphics/vfx` 14, `engine/graphics/render` 8, `gamecode/rabbids/vfx` 5, `engine/graphics/cam` 3 |
| Agent A3: sound, animation, base, host, tools, abi, reflection | [a-sound-misc.md](open-traces/a-sound-misc.md) | 63 | 48 / 13 / 2 | `engine/sound/snd` 30, `engine/animation/act` 11, `engine/animation/eve` 6, `engine/animation/skl` 3, `host/tools` 2, `gamecode/reflx` 2 |
| Agent A4: player, GamePad and UI | [a-player-ui.md](open-traces/a-player-ui.md) | 89 | 58 / 30 / 1 | `gamecode/rabbids/player` 30, `engine/ui/fire` 22, `gamecode/rabbids/drc` 20, `gamecode/rabbids/camera` 2, `gamecode/rabbids/player (player_manager_touch)` 2, `gamecode/rabbids/inventory` 2 |
| Agent A5: enemies and combat | [a-enemies-combat.md](open-traces/a-enemies-combat.md) | 18 | 15 / 3 / 0 | `gamecode/rabbids/bunny` 12, `gamecode/rabbids/weapons` 7, `gamecode/rabbids/behaviours` 6, `gamecode/rabbids/entity` 5, `gamecode/rabbids/puppet` 4, `gamecode/rabbids/projectiles` 1 |
| Agent A6: game flow, world gameplay and scripts | [a-flow-gpe.md](open-traces/a-flow-gpe.md) | 6 | 5 / 0 / 1 | `gamecode/rabbids/gpe` 15, `gamecode/rabbids/managers` 13, `gamecode/rabbids/flow` 13, `gamecode/rabbids/scripts` 6, `gamecode/rabbids/missions` 4, `gamecode/rabbids/gpe (door_blocker)` 2 |

Cross-group dependencies to schedule: the occluder groups and sun-cascade hull planes (A1 builds the volumes in `wor`, A2 draws and culls with them); the MOTION trees (A1 only, a full-suite round, do them alone); render collection order ties (A2 with `sector` arrays from A1: agree the interface first); score awards (A6) and the zombie class by score (A5); the sound RNG (A3, `DAT_00DB9360`) and the particle RNG (A2, `0x4E60A0`) both stand in for the exe's shared random generators and may be one generator: look at both before choosing, and do them in one branch if so.

**The 10 largest A items** (size, then the number of independent sweeps that raised it):

| ID | Size | Missing piece | Group |
|---|---|---|---|
| OT-0056 | L | Broadphase k-d tree (0x8E2610 ctor, split heuristic 0x915E10 not decoded, 0x915BD0/0x911E10/0x916420, segment walk 0x913A60 not transcribed) is not built: engine tests every body vs every proxy; candidate order of queries/CCD/o... | physics-world |
| OT-0049 | L | Lens-flare occluder groups: selection, pruning and planes (0x4A1E60, 0x4A52E0, 0x4A5D60, 0x4A4C80, 0x4A3A40, 0x4A3960, ~1500 decompiled lines) not transcribed; 0xB70D30's occluder test (decoded) not wired; which items a polygon... | physics-world |
| OT-0137 | L | Minimap picture-in-picture plan brightness: retail plan reads ~0.45-0.5 of the engine's (floors (8,30,48) vs (7,62,109), outlines (17,55,58) vs (11,109,121)), cause not found (details in evidence) | rendering |
| OT-0116 | L | Render collection order for ties between different items: the exe's sector item arrays (insertion 0x4A1CC0, re-sorted 0x4A25C0, equal distances in reverse insertion order) are not reproduced; engine collects scene load order, t... | rendering |
| OT-0028 | L | Triangle mesh AABB tree (builder 0x884FB0 top-down split, 0x889880 12-byte quantised nodes, box query 0x886F40) not built: engine tests every kept triangle in index order; mesh pair contact order into the patch sort 0x909270 (u... | physics-world |
| OT-0041 | L | First-load object reinit ordering: the host runs the objects' first updates before its first WOR_Reinit, whereas the exe's reinit (0x632250, 0x6CDCF0) precedes them; the host's first-update/reinit scheduling remains distinct (f... | physics-world |
| OT-0387 | L | C runtime rand() is counted only for the DLL's own calls from seed 1; the exe's calls on the same thread (0x520DF0, 0x521110, 0x76C080, 0x9C2C40 ...) share the CRT state and are not mirrored, so loot shuffles (0x102C2FE0) diverge | flow-gpe |
| OT-0008 | L | The engine's world takes in only level objects whose AI class the gamecode implements plus zone/event/prop objects (selective loading); the 47 inert classes' objects are not in the world; the world doesn't run every object of i... | physics-world |
| OT-0044 | L | Object pass (0x601010): a copy (OBJ_Duplicate's, +0x18 & 0x10000000) that applied at the pass's start still applies once after an earlier rank switches it off; the exe would skip it; the difference comes from our load's timing... | physics-world |
| OT-0134 | L | Effect-runtime limits: kit-template representation, first-step/prewarm timing, particle RNG, PAR registration/setter/getter paths and effect MOTION activation (T42); projector command timing, collection order, coplanar depth ma... | rendering |

## 3. Category B: unreachable with shipped data

B items are exe or DLL paths that no shipped object, script or level takes (the evidence column cites the census counts, usually `0 of N`; see [census](formats/census.md)). **Default policy:** transcribe a B item when it is small, a leaf of the original's code, and a self-check can prove it without data (the check feeds a synthetic input through our function and the same input through the exe's maths, the way `tools/check_*` do); otherwise leave it as a documented stub with the census as the reason. The default is in the Proposal column: 92 `transcribe-and-self-check` (S items whose evidence names a census or self-check), 235 `leave documented`. Transcribing something nothing reaches buys no behaviour, so the first group is optional polish: do it last, per module, by the same six agents or fewer, and expect **no change in any baseline** (a full `tools/regress.sh` identical is the proof).

Proposed split: three agents, (physics-world + sound-misc), (rendering + player-ui), (enemies-combat + flow-gpe), each starting with the rows marked "census needed" (they may move to A), then the transcribe candidates. Each B item that stays a stub gets one line in its spec naming the census, so it is never raised again.

## 4. Category C: retail checks (the user)

197 checks in [c.md](open-traces/c.md), grouped by level or area so one session can run through them (each line has the steps and what to look for):

| Area | Checks |
|---|---:|
| Ending, credits and campaign route | 10 |
| Safe House, shelters and the subway | 44 |
| Front Gates and the Bunker | 29 |
| Brick Lane, the supermarket (M02) and early levels | 23 |
| Circus, Nightmare, Nursery and Church | 12 |
| Palace, Tower, Swamp, Ravens Flat, crypt and lifts | 11 |
| Window, display, menus, options and input | 22 |
| Audio (any level) | 2 |
| Rendering look (any level) | 15 |
| Any level (general) | 29 |

How to use it: play with the checklist open, tick a line when done, and note the result as one of *same as ours* (close the doc text, no code), *differs* (give the observation; it becomes an A item) or *cannot tell*. The areas with the most value for the least time are the ones where several checks share one spot (the Safe House subway, the Front Gates tunnels, the supermarket). Checks marked size S are quick, a few minutes each; M need a prepared save or a short play. Several are live reports that are not reproduced (the hanged-corpse loot stall, John Doe after the M02 round trip, the wet arms below the Front Gates manhole, the Tower helicopter at arrival, the water flicker): run those with `ZD_LOOT_TRACE=1` or the notes in the spec and keep the trace.

## 5. Category D: stale, duplicate or already done

147 findings in [d.md](open-traces/d.md); for each, what closed it and the text to change. **Done in the same commit as this list:** the doc text of every D finding whose closing the code showed (deviations.md rows and sub-items, formats, gameplay, player, engine, roadmap; sub-items keep their numbers as "Retired" so citations in code and docs still resolve). **Not done:** comments in code (11 findings, status "code comment still stale"; a comment-only cleanup for the next agent that touches those files, no code behaviour) and the few rows whose status says why they were kept. The code was not touched in this round.

## 6. Category E: blocked or permanent

107 items in [e.md](open-traces/e.md): 77 read as permanent platform adaptations (macOS/Metal/SDL3 in place of Windows/Direct3D/DirectInput/XAudio2, the host CPU's libm and SSE estimates, the GamePad's second screen, Windows CRT state the DLL initialises from the stack) and 30 blocked on something outside the repo (a retail capture, a Ghidra decompile of code the exe does not contain, an external binary such as the Bink DLL). **How to work it:** one agent checks that every permanent adaptation has its row in [deviations.md](deviations.md) (permanent table) with the evidence and a toggle where behaviour differs, and removes the ones that turn out to be mirrorable (they move to A); the blocked ones wait for the named unblocker: the user runs the capture or Ghidra export and the item moves to A or C.

## 7. Keeping this list true

- Closing an item: delete its row from the file, fix or retire the T-row or doc text it came from in the same commit, and subtract it from the counts above.
- A new "not mirrored / not traced" statement in a doc or code comment gets an `OT-` row at the same time (the next free number); a statement that is not a real missing piece is not written.
- A retail check that finds a difference becomes an A row; one that matches deletes its C row and the doc text that asked for it.
