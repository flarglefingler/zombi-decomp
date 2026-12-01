# The docs

The docs are the specification: what the original does (with the address in the exe or the DLL, or the data file, that shows it), how our code mirrors it, and where it differs. This page is the index of all of them; start with the first block.

## Where do I start

Read these in order (the repository's [CLAUDE.md](../CLAUDE.md) and [README.md](../README.md) point here too):

1. [fidelity.md](fidelity.md): what "faithful" means (match the original, bugs included; no guessing, no improving).
2. [conventions.md](conventions.md): how the code is organised, named and checked.
3. [architecture.md](architecture.md): where things live (LyN's modules and the game's classes to folders, how a frame flows) and [glossary.md](glossary.md): the words.
4. [engine.md](engine.md): build, run options, layout, tools, the renderer and shaders. [debug_switches.md](debug_switches.md) lists every `ZD_*` variable (generated).
5. [roadmap.md](roadmap.md): the plan, the working rules for parallel agents and who owns which task.

## The ledgers (what differs, what is open)

| Doc | What it holds |
|---|---|
| [deviations.md](deviations.md) | Every difference from the original: the permanent table, and the Temporary rows (`T`) for stand-ins still to be replaced |
| [known-bugs.md](known-bugs.md) | The original's bugs that we reproduce |
| [open-traces.md](open-traces.md) | Every "not mirrored / not traced" statement, sorted in five categories; the rows are in [open-traces/](open-traces/a-rendering.md) |
| [after-finishing/marker-sweep.md](after-finishing/marker-sweep.md) | The current list of what is left that a player could see or hear, with each item's status (the older [marker-sweep.md](marker-sweep.md) is superseded) |
| [retail-checklist.md](retail-checklist.md) | What only the retail PC game can settle, in the order of the game |
| [names.csv](names.csv) | The names register: every name that is ours, with its source and reason |

## Specifications

| Area | Docs |
|---|---|
| The player | [player.md](player.md) (the camera, movement, the arms, the controller, the pad), [levels.md](levels.md) (which world group to load) |
| File formats and engine modules | [formats/world.md](formats/world.md) (start here), [visual.md](formats/visual.md), [material.md](formats/material.md), [lighting.md](formats/lighting.md), [postprocess.md](formats/postprocess.md), [render_order.md](formats/render_order.md), [shader-audit.md](formats/shader-audit.md), [gpu_sprite.md](formats/gpu_sprite.md), [vfx.md](formats/vfx.md), [animation.md](formats/animation.md), [physics.md](formats/physics.md), [motion.md](formats/motion.md), [motion_library.md](formats/motion_library.md), [sweep_and_prune.md](formats/sweep_and_prune.md), [nav.md](formats/nav.md), [sound.md](formats/sound.md), [fire.md](formats/fire.md), [video.md](formats/video.md), [reflection.md](formats/reflection.md), [engine_options.md](formats/engine_options.md), [census.md](formats/census.md) (what the shipped data uses) |
| Game flow | [gameplay/flow.md](gameplay/flow.md) is the index: [campaign](gameplay/flow/campaign.md), [scripts](gameplay/flow/scripts.md), [streaming](gameplay/flow/streaming.md), [saves](gameplay/flow/saves.md), [death](gameplay/flow/death.md), [front end](gameplay/flow/front_end.md), [dialogues](gameplay/flow/dialogues.md), [tutorials](gameplay/flow/tutorials.md), [macro map](gameplay/flow/macro_map.md), [plan](gameplay/flow/plan.md) |
| Enemies and combat | [zombies.md](gameplay/zombies.md), [zombie_types.md](gameplay/zombie_types.md), [zombie_actor_fields.md](gameplay/zombie_actor_fields.md), [firearms.md](gameplay/firearms.md), [melee.md](gameplay/melee.md), [throwables.md](gameplay/throwables.md), [gore.md](gameplay/gore.md) |
| Items, the GamePad and the Safe House | [inventory.md](gameplay/inventory.md), [loot.md](gameplay/loot.md), [scanner.md](gameplay/scanner.md), [minimap.md](gameplay/minimap.md), [notebook.md](gameplay/notebook.md), [game_manual.md](gameplay/game_manual.md), [mission_recap.md](gameplay/mission_recap.md), [character_id.md](gameplay/character_id.md), [quest_items.md](gameplay/quest_items.md), [weapon_level.md](gameplay/weapon_level.md), [score.md](gameplay/score.md), [pad_upgrades.md](gameplay/pad_upgrades.md), [workbench.md](gameplay/workbench.md) |
| The world | [weather.md](gameplay/weather.md), [water.md](gameplay/water.md), [ambient_animals.md](gameplay/ambient_animals.md); doors, movers and shelves: [gpe/doors.md](gpe/doors.md), [gpe/mover.md](gpe/mover.md), [gpe/commodes.md](gpe/commodes.md) |
| Sound audit | [sound_audit.md](sound_audit.md) and its parts: [census](sound_audit/census.md), [the exe's map](sound_audit/exe-map.md), [the DLL's map](sound_audit/dll-map.md), [gaps](sound_audit/gaps.md), [retail checks](sound_audit/retail-checks.md) |

## Developer tools and the original's developer features

[debug_features.md](debug_features.md) (the retail game's own developer menus and flags, `ZD_DEBUG`), [demo_debug.md](demo_debug.md) and [wiiu_debug.md](wiiu_debug.md) (what the Wii U demo and build say about them), [wiiu_map.md](wiiu_map.md) (the Wii U build against the PC build), [recon.md](recon.md) (the first survey of the PC release), [performance_report.md](performance_report.md) and [performance_profiles.md](performance_profiles.md) (the measurements; the work is held back, [after-finishing/performance.md](after-finishing/performance.md)).

## After the faithful game

[after-finishing/README.md](after-finishing/README.md) is the index of the plans and records made around the faithful-game milestone: the facelift ([cleanup-plan.md](after-finishing/cleanup-plan.md), [target-structure.md](after-finishing/target-structure.md), [facelift-tools.md](after-finishing/facelift-tools.md)), wave 8 ([wave8-logging-parity.md](after-finishing/wave8-logging-parity.md)), the shader rewrite ([shader-rewrite.md](after-finishing/shader-rewrite.md)), the render thread ([render-thread.md](after-finishing/render-thread.md)), the data optimiser, the enhancements, co-op and the modding suite, and the docs cleanup ([docs-cleanup.md](after-finishing/docs-cleanup.md)).

## Keeping the docs true

- Docs are updated in the same commit as the code they describe ([conventions.md](conventions.md)).
- `python3 tools/check_doc_paths.py --baseline docs/after-finishing/doc-paths-baseline.txt` finds a dead link or a path that no longer exists; the baseline may only shrink.
- `python3 tools/doc_audit.py` counts the docs' sizes, the phrases that go stale with a status, the open roadmap rows and the docs no index links ([after-finishing/docs-cleanup.md](after-finishing/docs-cleanup.md)).
- A doc whose status text is a plan, a date or a count says so with its date; where a later round changed it, the newest status line is the last one of the item.
