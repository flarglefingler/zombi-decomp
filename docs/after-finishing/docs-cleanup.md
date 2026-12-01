# The docs cleanup before the `pc-base` freeze (2026-11-30)

The docs are the specification, so a stale line in them costs the next reader an hour. This pass changes only docs, the docs' checker input and one small tool; no engine code changed. It is the first slice of the docs part of [cleanup.md](cleanup.md) (section 3) and leaves the rest of that part for after the milestone. The numbers come from `tools/doc_audit.py` (new; `--root DIR` reads a copy of the tree, which is how "before" below was counted at commit `aab8f1917`) and `tools/check_doc_paths.py`.

## The audit, before and after

| What | Before | After |
|---|---:|---:|
| Docs (markdown under `docs/`, plus README, AGENTS, CLAUDE) / lines | 120 / 37,663 | 126 / 37,804 |
| Docs over 1,500 lines; over 1,000; over 500 | 1; 7; 26 | 0; 6; 27 |
| The largest doc | `cleanup-plan.md`, 2,259 | `merge-worklist.md`, 1,456 (generated work list); `cleanup-plan.md` is 731 |
| Docs that no index links (README, docs index, architecture, roadmap, `after-finishing/README`) | 40 | 12 (all of them children of a sub-index: the four wave files and the open-traces files) |
| Dead links reported by `check_doc_paths.py` that were not in its baseline | 1 | 0 |
| The checker's baseline of accepted misses | 324 | 324 (no new miss; the entries of the moved wave text were re-keyed to their new files, same tokens) |
| Docs that say the engine has 39 LyN modules (there are 40) | 5 | 2 (the facelift's records, true when written; the tool's count of 4 includes this file's own row) |
| Docs that say wave 8's steps 8b-2, 8c, 8d are not started (all are built) | 2 | 0 |
| Roadmap rows still open (`[ ]`) / done | 30 / 41 | 30 / 41; 12 of the open ones now say *Waiting on retail check* |
| Phrases that go stale with a status: "not started" / "not built" / "planned" / "not yet" / "will be" | 14 / 78 / 12 / 29 / 1 | 17 / 82 / 13 / 30 / 2 (this file quotes the phrases it counts: its own lines are 6, 2, 1, 1 and 1 of these) |
| Dated mentions / of them before 2026-11-20 | 2,139 / 1,637 | 2,195 / 1,657 |

The phrase counts barely move on purpose: nearly every "not built" is a true statement about a code path the exe has and we do not (the open-traces and the Temporary rows), and the dates are the history of the rounds. They are places to look, not findings.

## What was fixed, with the evidence

- **A link to `formats/render_order.md` that did not resolve** (`after-finishing/marker-sweep.md`, M018): the file is `docs/formats/render_order.md`. Fixed; the checker's only new miss.
- **`architecture.md` and the LyN README said 39 modules.** `engine/src/LyN` has 40 folders (`SweepAndPrune`, built 2026-11-30, commits `73294f284` and `932c873dd`): `architecture.md` section 1 and 3 say 40, and `engine/src/LyN/README.md`'s Holds list now names `SweepAndPrune/` (a README, not code; the check that a README's Holds list matches its folder found no other drift).
- **`architecture.md` section 10 said wave 8's steps 8b-2, 8c and 8d were not started.** The roadmap's rows and the wave 8 doc's own status paragraphs say they are done (8a, 8b-1, 8b-2, 8c on 2026-11-23; 8d, the shader manifest, T380, on 2026-11-30); the section now lists what each built. Its Host/Render row also names `ShaderManifest.*` and `DebugCollision.*` (both exist in the folder).
- **`wave8-logging-parity.md`** opened with "nothing here is built" and its step 8d said "waits for the shader port" and "it is not started" under a Status line that says 8d is built; the header now says all four steps are built, and the two lines say so.
- **`glossary.md`**: the facelift ran in waves 0 to 8 (it said 0 to 7), and wave 8 and the shader port are done (it called them plans); new entries for the render thread, the shader manifest and SnP (sweep and prune), the terms that were missing.
- **`engine.md`**: the layout block now names `Gear/Thread`, `Host/DataPack`, and the directory table has rows for `Host/DataPack` and `Host/DebugFeatures`, which had none (both have READMEs).
- **`roadmap.md`, the MOTION package 7 row** said what is left of the package is the broadphase's k-d tree (T52) and the entity ray's flag 2 (OT-0050). Both are built: the k-d tree by M034 (code commit `09fbe8af9`, T52's own text says so) and the entity ray by M005 (commit `42f8d8cc1`, OT-0050's row says "Done 2026-11-24"). The row now says that and keeps what is left (T60's capsule-mesh overlap, which nothing reads, and the pairs' finder). The render thread row lost a sentence that read as if the design were still ahead ("was designed as").
- **The roadmap's open rows that only a retail comparison can close** (twelve: the crossbow attachments, the circus reports, the ambient animals, the circus progression, the remaining campaign, the Nursery and Church, the Tower and Sondra, the live encounter checks, the water surface, the virucide glow, the minimap, the player and HUD comparison) are tagged *Waiting on retail check*; none was deleted. Rows whose open part is code, a parked report or another agent's ownership were left as they were.
- **`after-finishing/marker-sweep.md`**: the item table has a Status column (from each item's last status line: 21 of the 38 items are done, closed or have nothing left that a trace answers, 11 partly, the rest wait on a retail check or have rows open). `docs/marker-sweep.md` (2026-11-13) says it is superseded by it and kept for its tables.
- **`open-traces.md`**: the section 1 counts are the 2026-11-14 ones; the real row counts are added (A 273, B 361, C 210, D 167, E 110), the C count (209 in two places, 210 rows and an area table that sums to 210) is 210, and the rule "closing an item deletes its row" now says what has been done since (the row is marked Closed with the date and commit, and a sweep may delete it).
- **The `after-finishing` index** now lists the docs that were reachable only from other plans (the facelift's working records, this file), and its rows for the render thread (built), wave 8 (built), the data optimiser (the `.bfz` target of section 13 exists, `b826eb13e`) and performance (its own status line lifted the old rule on 2026-11-13) match their docs. `data-optimiser.md`'s status line was missing section 13.
- **`docs/README.md` is new**: the index of every doc, with the "where do I start" order. `README.md` and `architecture.md` link it.
- **Orphans:** no doc is unreachable from the README and the roadmap through links; 40 were linked from no index and 28 now are.
- **Split:** `cleanup-plan.md` (2,259 lines: the plan in sections 0 to 11 and 1,537 lines of wave status in section 12) keeps the plan, and its section 12 is a table pointing at `cleanup-plan/waves-0-3.md`, `wave-4-gamecode.md`, `wave-5-engine.md` and `waves-6-8.md`. The text is moved as it was (relative links get one more `../`). The old path still works for every link (no anchor pointed into section 12; tools and comments that say "section 12" or "wave 4" land on the table), and `docs/names.csv` has no row for any of these paths (`cleanup_names.py validate` is unchanged: 0 errors, 79 warnings as before).

## What was left, and why

- **The Temporary rows of `deviations.md` (235 not retired) against the open-traces rows and the marker sweep.** A spot check of the 44 closed A rows that name a T row found 15 pairs where the T row does not cite the OT number; the two read in full (T190, T320) carry the closing as struck text, so they are consistent. A row-by-row proof is a job of its own: each closure needs the code or the log, and this pass closed nothing without it.
- **Closed rows in `open-traces/*.md`** (48 start with Closed or Done, 5 with Partly or Traced): kept, since the marker sweep cites them by number and they hold the closing evidence.
- **Old status lines inside the marker sweep's items** (for instance M016's "not started", 2026-11-24, above the 2026-11-30 statuses that supersede it): the newest status line is the last one, and the new Status column says so; the older lines are history.
- **`doc-paths-baseline.txt` did not shrink.** Its 324 entries are the original's file names (ACT_node_action.cpp, the shader sources rabbids/basic.fx and the like: right, and not in our tree) and the old paths the facelift's records quote on purpose; none is a live mistake.
- **The splits of `player.md`, `engine.md`, `deviations.md` and `known-bugs.md`** that [cleanup.md](cleanup.md) section 3 wants: not done. None is over 1,500 lines, the code's comments cite their section numbers, and `deviations.md` and `known-bugs.md` are being edited by other work.
- **Roadmap "Current status" (2026-11-07: credits still hang).** Older than the rest and not changed: the repository holds no record of the later full playthrough, so it needs the user's word (see the report).
