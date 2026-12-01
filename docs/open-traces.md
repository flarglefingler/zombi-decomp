# Open traces

Everything the docs and the code comments say is **explicitly not mirrored, not traced, not implemented, not built, not decoded, left open or still to be checked**, collected once, de-duplicated, verified against the code where the sweep could, and sorted into five categories so it can be worked one category at a time. It exists to make the project feel complete: each item can change behaviour however slightly, so none is dropped as "minor" unless it cannot change anything observable (libm last bits, log wording, debug text; those are not listed). Plain `[I]` stand-ins that state no missing piece are not listed either; they live in [deviations.md](deviations.md) (Temporary).

Written 2026-11-11 from a docs-and-code-comments sweep (read and grep only; nothing was built or run). Sources: every non-retired row of [deviations.md](deviations.md) (the permanent table and T1 to T321), [known-bugs.md](known-bugs.md), [roadmap.md](roadmap.md), [player.md](player.md), [levels.md](levels.md), [engine.md](engine.md), `docs/formats/**`, `docs/gameplay/**`, `docs/gpe/**`, and the comments in `engine/src/**` and `tools/**`. The after-finishing docs are excluded. 1,475 raw findings from 11 sweeps merged into 1,093 items (1,029 rows are listed on 2026-11-14, after the done rows were deleted and the new ones added, counted from the rows; 1,049 on 2026-11-16 after the 19 rows of the [untraced-items audit](after-finishing/untraced-audit.md), OT-1223 to OT-1241: 6 A, 12 B, 1 C; 1,050 after OT-1242, wave 3c); where two sweeps disagreed on an item the one with the longer evidence decided, and a "see" in the Needs column cross-references other items that cite the same address.

**How far to trust a row.** The A, B and E calls are readings of the docs checked against the code by grep and `git log -S`, not Ghidra sessions. A row whose verification says "status not verified" or "may be STALE" rests on the doc wording alone and must be re-checked in the code before work starts; some B rows say a census is needed (if it finds a shipped user the row moves to A). An item that turns out already done is a category D finding: delete the row and fix the text.

## 1. Counts

| Category | Meaning | Items | File |
|---|---|---:|---|
| A | traceable and implementable now | 205 | one file per agent group, below |
| B | unreachable with shipped data | 361 | [b.md](open-traces/b.md) |
| C | needs a retail check by the user | 210 | [c.md](open-traces/c.md) |
| D | stale, duplicate or already done | 167 | [d.md](open-traces/d.md) |
| E | blocked on tooling or a permanent platform adaptation | 108 | [e.md](open-traces/e.md) |
| | total | 1051 | |

By module group (the six groups are also the six agents of category A). The A column is counted from the rows on 2026-11-14; B, D and E are the rows of their files by group as of 2026-11-11 (their totals still hold); C is listed by area in section 4, not by group:

| Group | A | B | C | D | E |
|---|---:|---:|---:|---:|---:|
| physics-world | 34 | 78 | - | 3 | 26 |
| rendering | 94 | 64 | - | 15 | 8 |
| sound-misc | 33 | 54 | - | 69 | 41 |
| player-ui | 25 | 54 | - | 21 | 9 |
| enemies-combat | 18 | 50 | - | 20 | 2 |
| flow-gpe | 1 | 60 | - | 39 | 22 |

Category A by size (S about an agent-hour, M a few hours, L a day or more), counted from the rows on 2026-11-14: S 113, M 70, L 23 (S 175, M 98, L 27 on 2026-11-11; the 52 done rows were deleted on 2026-11-14, [marker-sweep.md](marker-sweep.md) 5.1).

IDs are `OT-0001` and up, numbered by category, group and source, and are stable: when an item closes, delete its row and leave the number unused (do not renumber).

**Row counts on 2026-11-30** (counted from the files, closed rows included; the table above is the 2026-11-14 count): A 273 (physics-world 24, rendering 95, sound-misc 47, player-ui 23, enemies-combat 18, flow-gpe 66), B 361, C 210, D 167, E 110, 1,121 in all. The A files keep the rows the rounds since 2026-11-14 closed, each with its leading **Closed** / **Done** / **Partly** and the date and commit; the current view of what is still open is the status of each M-item in [after-finishing/marker-sweep.md](after-finishing/marker-sweep.md) section 3.

## 2. Category A: traceable and implementable now

**How to work it.** Every A item is a piece of the original that the shipped data reaches (or a transcription that a golden or emulator check can prove), so each is worked as in [roadmap.md](roadmap.md) How to work: trace the exe or DLL function, transcribe it, cite the address at the code, retire or shrink the T-row, and run `tools/regress.sh` sized to the change. Where the sweep marked an item "status not verified", first re-read the code: if it is already done, that is a D finding.

**Verification, by kind of item** (the Verification column names which applies):

- *Golden against the exe*: transcribed maths and orderings (MOTION trees, the candidate order, render ties, the occluder planes) get a script in `tools/` that feeds the same inputs and compares with values captured from the exe (the pattern of `tools/motion_ccd_golden.py`); a visible effect also gets a render case.
- *Census*: an item whose reach is a count over the data (a flag, a class, a track family) first gets the census in `data_census`; zero users means it moves to B, recorded in [census](formats/census.md).
- *Headless fixture*: gameplay pieces get a fixture that drives the DLL path (the `--call`, `--seq-done`, `--object-matrix` tools) and a `--texts` run; the real-game side goes to category C.
- *Regression sizing*: gameplay and gamecode, `--texts`; renderer, `--renders`; the physics core, animation, the archive reader and anything both sides use, the full suite (the deletion queue `0x6014C0`, the MOTION trees and the first-load reinit order are full-suite rounds).

**Proposed split: six agents, one per group, so branches touch different modules** (the item counts and sizes are counted from the rows on 2026-11-14; the "Modules touched" counts are the 2026-11-11 ones). Each owns its group file, the T-rows named in it, and only edits shared files (deviations.md, roadmap.md) in rows it owns, merging main often. Work order inside a group: S items first, M, then L; start the L items with a design note in the spec.

| Agent | File | Items | Size S/M/L | Modules touched (items) |
|---|---|---:|---|---|
| Agent A1: physics, world, navigation, AI, data | [a-physics-world.md](open-traces/a-physics-world.md) | 34 | 13 / 10 / 11 | `LyN/World` 20, `LyN/MotionLibrary` 9, `LyN/Objects` 8, `LyN/Motion` 4, `LyN/Dynamics` 3, `LyN/Texts` 3 |
| Agent A2: rendering and effects | [a-rendering.md](open-traces/a-rendering.md) | 93 | 45 / 39 / 9 | `Host/Render/Metal` 23, `LyN/K3D` 19, `LyN/Particles` 14, `Host/Render` 8, `Rabbids/Effects` 5, `LyN/Camera` 3 |
| Agent A3: sound, animation, base, host, tools, abi, reflection | [a-sound-misc.md](open-traces/a-sound-misc.md) | 33 | 25 / 7 / 1 | `LyN/Sound` 30, `LyN/Actions` 11, `LyN/Events` 6, `LyN/Skeleton` 3, `Host/Tools` 2, `Rabbids/Reflection` 2 |
| Agent A4: player, GamePad and UI | [a-player-ui.md](open-traces/a-player-ui.md) | 25 | 12 / 11 / 2 | `Rabbids/Player` 30, `LyN/FIRe` 22, `Rabbids/UserInterface/GamePad` 20, `Rabbids/Camera` 2, `Rabbids/Player (player_manager_touch)` 2, `Rabbids/Player` 2 |
| Agent A5: enemies and combat | [a-enemies-combat.md](open-traces/a-enemies-combat.md) | 20 | 17 / 3 / 0 | `Rabbids/Bunnies` 12, `Rabbids/Weapons` 7, `Rabbids/Behaviours` 6, `Rabbids/Entity` 5, `Rabbids/Puppet` 4, `Rabbids/Weapons/Projectiles` 1 |
| Agent A6: game flow, world gameplay and scripts | [a-flow-gpe.md](open-traces/a-flow-gpe.md) | 1 | 1 / 0 / 0 | `Rabbids/Gameplay` 15, `Rabbids/Managers` 13, `Rabbids/Flow` 13, `Rabbids/Triggers` 6, `Rabbids/Flow/Missions` 4, `Rabbids/Gameplay (door_blocker)` 2 |

Cross-group dependencies to schedule: the occluder groups and sun-cascade hull planes (A1 builds the volumes in `wor`, A2 draws and culls with them); the MOTION trees (A1 only, a full-suite round, do them alone); render collection order ties (A2 with `sector` arrays from A1: agree the interface first); score awards (A6) and the zombie class by score (A5); the sound RNG (A3, `DAT_00DB9360`) and the particle RNG (A2, `0x4E60A0`) both stand in for the exe's shared random generators and may be one generator: look at both before choosing, and do them in one branch if so.

**The 10 largest A items** (size, then the number of independent sweeps that raised it):

| ID | Size | Missing piece | Group |
|---|---|---|---|
| OT-0056 | L | Broadphase k-d tree (0x8E2610 ctor, split heuristic 0x915E10 not decoded, 0x915BD0/0x911E10/0x916420, segment walk 0x913A60 not transcribed) is not built: engine tests every body vs every proxy; candidate order of queries/CCD/o... | physics-world |
| OT-0137 | L | Minimap picture-in-picture plan brightness: retail plan reads ~0.45-0.5 of the engine's (floors (8,30,48) vs (7,62,109), outlines (17,55,58) vs (11,109,121)), cause not found (details in evidence) | rendering |
| OT-0116 | L | Render collection order for ties between different items: the exe's sector item arrays (insertion 0x4A1CC0, re-sorted 0x4A25C0, equal distances in reverse insertion order) are built since 2026-11-23 (K3D/SectorItems.h) and the default since 2026-11-24 (M001; render_order.md 7 (1)); ZD_LIST_COLLECTION_ORDER=e brings back the engine's order: scene load order, t... | rendering |
| OT-0028 | L | Triangle mesh AABB tree (builder 0x884FB0 top-down split, 0x889880 12-byte quantised nodes, box query 0x886F40) not built: engine tests every kept triangle in index order; mesh pair contact order into the patch sort 0x909270 (u... | physics-world |
| OT-0041 | L | First-load object reinit ordering: the host runs the objects' first updates before its first WOR_Reinit, whereas the exe's reinit (0x632250, 0x6CDCF0) precedes them; the host's first-update/reinit scheduling remains distinct (f... | physics-world |
| OT-0008 | L | The engine's world takes in only level objects whose AI class the gamecode implements plus zone/event/prop objects (selective loading); the 47 inert classes' objects are not in the world; the world doesn't run every object of i... | physics-world |
| OT-0044 | L | Object pass (0x601010): a copy (OBJ_Duplicate's, +0x18 & 0x10000000) that applied at the pass's start still applies once after an earlier rank switches it off; the exe would skip it; the difference comes from our load's timing... | physics-world |
| OT-0134 | L | Effect-runtime limits: kit-template representation, first-step/prewarm timing, particle RNG, PAR registration/setter/getter paths and effect MOTION activation (T42); projector command timing, collection order, coplanar depth ma... | rendering |

## 3. Category B: unreachable with shipped data

B items are exe or DLL paths that no shipped object, script or level takes (the evidence column cites the census counts, usually `0 of N`; see [census](formats/census.md)). **Default policy:** transcribe a B item when it is small, a leaf of the original's code, and a self-check can prove it without data (the check feeds a synthetic input through our function and the same input through the exe's maths, the way `tools/check_*` do); otherwise leave it as a documented stub with the census as the reason. The default is in the Proposal column: 92 `transcribe-and-self-check` (S items whose evidence names a census or self-check), 235 `leave documented`. Transcribing something nothing reaches buys no behaviour, so the first group is optional polish: do it last, per module, by the same six agents or fewer, and expect **no change in any baseline** (a full `tools/regress.sh` identical is the proof).

Proposed split: three agents, (physics-world + sound-misc), (rendering + player-ui), (enemies-combat + flow-gpe), each starting with the rows marked "census needed" (they may move to A), then the transcribe candidates. Each B item that stays a stub gets one line in its spec naming the census, so it is never raised again.

## 4. Category C: retail checks (the user)

The walk-through, in the order of the game with the steps and what each outcome means, is [retail-checklist.md](retail-checklist.md); c.md is the row list it was built from.

210 checks in [c.md](open-traces/c.md), grouped by level or area so one session can run through them (each line has the steps and what to look for):

| Area | Checks |
|---|---:|
| Ending, credits and campaign route | 12 |
| Safe House, shelters and the subway | 45 |
| Front Gates and the Bunker | 28 |
| Brick Lane, the supermarket (M02) and early levels | 23 |
| Circus, Nightmare, Nursery and Church | 12 |
| Palace, Tower, Swamp, Ravens Flat, crypt and lifts | 11 |
| Window, display, menus, options and input | 22 |
| Audio (any level) | 4 |
| Rendering look (any level) | 16 |
| Any level (general) | 37 |

How to use it: play with the checklist open, tick a line when done, and note the result as one of *same as ours* (close the doc text, no code), *differs* (give the observation; it becomes an A item) or *cannot tell*. The areas with the most value for the least time are the ones where several checks share one spot (the Safe House subway, the Front Gates tunnels, the supermarket). Checks marked size S are quick, a few minutes each; M need a prepared save or a short play. Several are live reports that are not reproduced (the hanged-corpse loot stall, John Doe after the M02 round trip, the wet arms below the Front Gates manhole, the Tower helicopter at arrival, the water flicker): run those with `ZD_LOOT_TRACE=1` or the notes in the spec and keep the trace.

## 5. Category D: stale, duplicate or already done

166 findings in [d.md](open-traces/d.md); for each, what closed it and the text to change. **Done in the same commit as this list:** the doc text of every D finding whose closing the code showed (deviations.md rows and sub-items, formats, gameplay, player, engine, roadmap; sub-items keep their numbers as "Retired" so citations in code and docs still resolve). **Code comments:** 11 findings were "code comment still stale"; all are fixed (7 verified fixed 2026-11-13, OT-1057 and OT-1058 fixed 2026-11-13, OT-0952 and OT-1014 fixed 2026-11-14, [marker-sweep.md](marker-sweep.md) 5.2); each row's status says so. The file stays: 8 rows say why they were kept or not changed (OT-0969, OT-0981 to OT-0984, OT-0986, OT-1009, OT-1018), and 74 rows have not been checked against the code since they were written.

## 6. Category E: blocked or permanent

108 rows in [e.md](open-traces/e.md): 79 read as permanent platform adaptations (macOS/Metal/SDL3 in place of Windows/Direct3D/DirectInput/XAudio2, the host CPU's libm and SSE estimates, the GamePad's second screen, Windows CRT state the DLL initialises from the stack) and 28 blocked on something outside the repo (plus 1 closed row still listed, SA-033) (a retail capture, a Ghidra decompile of code the exe does not contain, an external binary such as the Bink DLL). **How to work it:** one agent checks that every permanent adaptation has its row in [deviations.md](deviations.md) (permanent table) with the evidence and a toggle where behaviour differs, and removes the ones that turn out to be mirrorable (they move to A); the blocked ones wait for the named unblocker: the user runs the capture or Ghidra export and the item moves to A or C.

## 7. Keeping this list true

- Closing an item: fix or retire the T-row or doc text it came from in the same commit and mark the row **Closed** (or **Done**) with the date and the commit or the proof. The original rule was to delete the row; the rounds since 2026-11-14 kept closed A rows because the marker sweep cites them by number and the closing evidence lives in them, so a row is open only when its text has no such mark. A sweep may delete the marked rows and subtract them from the counts above; the numbers are never reused.
- A new "not mirrored / not traced" statement in a doc or code comment gets an `OT-` row at the same time (the next free number); a statement that is not a real missing piece is not written.
- A retail check that finds a difference becomes an A row; one that matches deletes its C row and the doc text that asked for it.
