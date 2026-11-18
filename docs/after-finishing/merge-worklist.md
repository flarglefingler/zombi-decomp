# Merge worklist: waves 4 and 5 (and what wave 6 inherits)

The work list for the merge waves of the facelift. It is generated from [target-structure.csv](target-structure.csv) and the tree as it is after the map review of 2026-11-16 ([target-structure.md](target-structure.md), section 16): per folder, which files become which, in which order, how big they are, and where to cut the work into sittings. Wave 4 is the gamecode (`Rabbids/`, by family), wave 5 the engine (`LyN/`, by module) with `Gear/` and `Abi/`, wave 6 the host (its splits are in the CSV; section 6.0 lists its merges). Re-make the tables with the commands at the end when the CSV changes.

## How a batch goes

0. **Relocations first** (done once, at the start of wave 4, in one commit of renames: 260 files; the 261st row, the old `Tools` of `Library`, had already gone in wave 3b): the files the review moved to another folder or renamed after wave 2c (the managers and `Props` classes to their families, `Sondra`, the one-class folders folded into their parents, the CMake modules). The relocations file is empty and `cleanup_target_map.py verify files` is clean (1,965 files; the CSV has `move` rows for wave 3's new files). Wave 5 has no relocation step of its own.
1. **Merge by the table.** A group is one target file: the headers of its sources go into one header, the sources into one source, in the order of the "sources" column (the CSV's `merge K/N` note says the same). Merge only: no function changes, no reordering of the statements inside a function, every `// 0x...` address and `[V]`/`[I]` mark stays with its code, the vtable and slot tables stay at the top of the file (D17). A class that the DLL registers keeps its spelling; the file's header comment names every class in it.
2. **Check, then rewrite.** Build, `tools/cleanup_fingerprint.py compare` at function level (the multiset of function hashes is the merge's check, [facelift-tools.md](facelift-tools.md)), `tools/regress.sh`. Only then do the readability rewrite of the same files (below), and check again: a merge commit and a rewrite commit per batch, so a difference has one suspect.
3. **Bookkeeping in the same commit as the batch**: the CMake source lists, the includes (module-relative), the README's `Holds:` line, the CSV rows of the batch (a finished `merge-into` row becomes `move` with the target as its path), `tools/format.sh`, `tools/cleanup_line_refs.py --apply` for the line citations, and `docs/` paths (`tools/check_doc_paths.py`).

**Sittings.** An agent session handles about 25 to 60 source files merged plus the rewrite of the resulting files; the tables below are cut at about 50 source files, always between two groups, so a batch never splits a merged file. Where a folder is far above that (4.1: 195 sources, 5.1: 190, 5.4: 147) the batches follow the folders' own seams (a sub-folder or a family of the table). A batch's files are all in one folder or in two neighbouring ones, so the includes it breaks are few.

## Risks

- **Shared hubs** (a header that very many files include, counted by file name, so a name that two headers share counts for both; the batch edits all of them, and a merge into a hub must not change what it declares): the largest are `Library` (379 files, 4.9), `Types` (201 files, 5.8), `Math` (163 files, 5.8), `Log` (157 files, 5.8), `Reflection` (148 files, 5.8), `Reflection` (148 files, 4.9), `DRCManager` (105 files, 4.8), `Handles` (103 files, 5.8). A hub is merged first in its batch and the build run before the rest.
- **Header and source pairs split by name** (a class's `.h` named after the class, its `.cpp` still snake_case, or named for a different topic, as `AnimationTrackList.h` and `AnimationTrackList.cpp`): 71 groups, marked "pair split by name" in the tables. Merge the pair into the target's header and source first; the rest of the group follows.
- **Merged files over 900 lines** (marked "N lines in one file", the largest of the group's files): `Door` (1221, 4.5), `PlayerManagerInput` (1138, 4.3), `BunnyActor` (1084, 4.2), `PlayerTraversal` (1046, 4.1), `AppInventory` (1034, 4.8), `MainMenu` (1025, 4.7), `Solver` (1000, 5.1), `PlayerInteraction` (992, 4.1), `ZombiePathMove` (988, 4.1), `Weapon_Entity` (967, 4.4). All are below the cap of 1,250 (target-structure.md 16.1) and are one topic; if the rewrite takes one past 1,500 it is cut by sub-topic and the CSV gets the parts.
- **Planned splits** (rows with `part K/N`): `World/Objects` (5.6), `SLib/System/SLibSystem` (5.5), `ParticleSystem` (5.3), and the existing `PlayableActor` and `PlayerManager` headers (4.3). Each part's range of lines is in its row. A part is a new file in the CMake list and a new include in every user of the class; the class's header stays one file.
- **Name collisions**: two old headers of `LyN/Objects` (the modifier base class and the prefab group's modifier) were both called `modifier` after wave 2c; they are now inside `ObjectModifier` and `Object`. A merged target that is also the name of a class in another module (`Matrix` in `FIRe` and in `Rabbids/Math`, `Entity` in `Rabbids` and `MotionLibrary`) is fine: the folders and namespaces differ.
- **Registered classes in a merged file** keep their `kClassName` and their registration call; the registration order is the order of the class registrator's table, which the merge does not change because it is a call in `Library.cpp`.
- **`Weapon_Entity/`** keeps the underscore as a folder (a registered class's folder, D6).
- **Case-insensitive file systems**: a merge that reuses a name that differs only in case from another file (`Matrix`/`matrix`) is done as delete-then-add in two commits; `lint` reports a case collision in the map, and the tree has none today.

## What the readability rewrite covers (no behaviour change)

The rewrite is [conventions.md](../conventions.md) section 4 applied to the merged files, one batch after its merge. It is checked by the same fingerprint, so it may rename, split and regroup but not reorder an operation.

- **Local names**: words, not shortenings: `pm` is `playerManager`, `cam` is `camera`, `e` in a range-for is the thing it holds. Single letters stay for loop indices, vector components and interpolation factors. A decompiler name (`fVar4`, `local_c`, `param_2`, `puVar1`) is named for what it holds from the code around it; where it cannot be told, the name says its role (`weightSum`, `inverseLength`) and the comment keeps the address of the original variable.
- **Magic numbers**: every hex literal and every bare count in gamecode gets a name or a one-line comment: action and generic-action ids (`0x10001E`), menu button codes (`0x10B`), template hashes (`0x5800ACBA`), the icon tables, the save records' type words. A table keeps its values and gets a header row of names. The values of the DLL's own tables are `[V]` and stay as they are.
- **Giant functions**: a function over about 120 lines is cut where the original has a seam (a phase, a switch arm, an early-out) into named steps that are called in the same order (not in a unit built with `-ffp-contract=off` when the function calls a header inline function: rewrite-brief.md, the last lessons); a function that mirrors one original routine and has no seam stays whole, with the paragraphs `cleanup_paragraph.py` placed. The state machines (`BunnyControllerStates`, `MainMenuOptions`) get one function per state.
- **Crammed code**: one statement per line, a blank line between steps, lines of about 120 characters, no nested ternaries, no `if (a) { b; c; }` on one line. Comments that hold addresses and `[V]`/`[I]` marks are never reflowed.
- **File and class comment**: each merged file starts with what it holds (the classes, their original names and addresses, the docs) and the order of its parts, so that a reader of one file knows what was folded in.
- **Names not renamed here**: the game's own (registered classes, reflected `m_` fields, natives); a rename of a symbol goes through `docs/names.csv`.

## Names that are still ugly after the merges

A scan of `engine/src` as it is today (about 2,000 files; a line-by-line pattern scan, not a parser, so the counts are for sizing, not for a checklist): the declarations of locals and parameters, the definitions of free functions and the literals in code lines (comments and string literals left out). Nothing was fixed. The rewrite takes them family by family.

| family | names of 1 to 3 letters | unnamed hex literals (gamecode) | other |
|---|---|---|---|
| `Abi` | 9 |  |  |
| `Gear` | 5 |  |  |
| `Host/App` | 30 |  |  |
| `Host/DebugFeatures` | 1 |  |  |
| `Host/Overlay` | 13 |  |  |
| `Host/Platform` | 11 |  |  |
| `Host/Render` | 382 |  |  |
| `Host/Tools` | 480 |  |  |
| `LyN/Actions` | 29 |  |  |
| `LyN/AiNative` | 3 |  |  |
| `LyN/Animation` | 4 |  |  |
| `LyN/BigFile` | 14 |  |  |
| `LyN/Bink` | 2 |  |  |
| `LyN/BootEnvironment` | 2 |  |  |
| `LyN/CRuntime` | 12 |  | 6 snake_case functions |
| `LyN/Camera` | 14 |  |  |
| `LyN/CollisionObject` | 28 |  |  |
| `LyN/Dynamics` | 51 |  |  |
| `LyN/EdgeAnimation` | 27 |  |  |
| `LyN/Events` | 27 |  |  |
| `LyN/FIRe` | 344 |  |  |
| `LyN/Input` | 2 |  |  |
| `LyN/K3D` | 337 |  | 371 decompiler names, 13 snake_case locals |
| `LyN/Math` | 85 |  |  |
| `LyN/Motion` | 103 |  |  |
| `LyN/MotionLibrary` | 919 |  | 1 snake_case locals |
| `LyN/Navigation` | 10 |  |  |
| `LyN/NavigationModifier` | 4 |  |  |
| `LyN/NodeNetwork` | 2 |  |  |
| `LyN/Objects` | 57 |  |  |
| `LyN/Particles` | 89 |  |  |
| `LyN/Physics` | 22 |  |  |
| `LyN/Pilot` | 165 |  |  |
| `LyN/Resource` | 1 |  |  |
| `LyN/Script` | 23 |  |  |
| `LyN/Skeleton` | 14 |  |  |
| `LyN/Sound` | 334 |  |  |
| `LyN/Strings` | 6 |  |  |
| `LyN/Tables` | 28 |  |  |
| `LyN/Texts` | 16 |  |  |
| `LyN/World` | 101 |  |  |
| `LyN/Zones` | 11 |  |  |
| `Rabbids/Audio` | 26 | 16 |  |
| `Rabbids/Behaviours` | 267 | 128 |  |
| `Rabbids/Camera` | 42 | 4 |  |
| `Rabbids/Effects` | 63 | 17 |  |
| `Rabbids/Entity` | 45 | 18 |  |
| `Rabbids/Flow` | 76 | 18 |  |
| `Rabbids/Gameplay` | 219 | 158 |  |
| `Rabbids/Library` | 62 | 3 |  |
| `Rabbids/Managers` | 175 | 58 |  |
| `Rabbids/Math` | 105 |  |  |
| `Rabbids/Player` | 242 | 217 |  |
| `Rabbids/Puppet` | 70 | 27 |  |
| `Rabbids/Reflection` | 10 | 5 |  |
| `Rabbids/Save` | 31 | 289 |  |
| `Rabbids/Triggers` | 104 | 10 |  |
| `Rabbids/UserInterface` | 459 | 485 |  |
| `Rabbids/Weapons` | 161 | 42 |  |
| `Rabbids/Bunnies` | 143 | 333 |  |
| all | 6117 | 1828 | 371 decompiler names, 14 snake_case locals, 6 snake_case functions |

Notes on the counts: *names of 1 to 3 letters* counts declarations of a local, a parameter or a loop variable whose name is one to three letters and not one of the allowed ones (`i j k x y z w t u v n m a b c d f p q r s`, and the plain words `dt id it ok fn ptr end pos rot min max len key idx out src dst tmp ref ctx cmd buf obj mat tex sum rgb dir box row col pad log map set vec ang rad top low mid old fix run now`); *unnamed hex literals* are in the gamecode only, outside `constexpr`, `kName =`, enums and hash lines (the largest groups are the icon tables, the save records' type words, the generic-action ids and the menu button codes); *decompiler names* are `fVarN`, `local_X`, `param_N`, `in_`, `unaff_` (all 371 sites are in `LyN/K3D/Occluder`, the occluder's polygon code, `OccluderNarrow` and the old `occluder` source, now `Occluder`); *snake_case free functions* are the six `libm_sse2_*` of `CRuntime`, which spell the CRT's own exports (`__libm_sse2_powf`): a name the original has, so they stay unless the register says otherwise; the *snake_case locals* are the same decompiler locals and two others. The scan finds no `FUN_`, `DAT_` or `sub_` name.

Five sites per kind:

**names of 1 to 3 letters** (6117); five sites, from the five families with the most:

- `LyN/MotionLibrary/RigidBody.cpp:497` (LyN/MotionLibrary): `const u32 at = body.indexInEntity;`
- `Host/Tools/Dump/GeometryChecks.cpp:899` (Host/Tools): `LyN::Particles::VolumeEmitter e;`
- `Rabbids/UserInterface/GamePad/DRCApplication.cpp:97` (Rabbids/UserInterface): `const PlayerManager* pm = PlayerManager::instance();`
- `Host/Render/Renderer.h:49` (Host/Render): `f32 yaw = 0;`
- `LyN/FIRe/TextLines.cpp:135` (LyN/FIRe): `i64 pen = start;`

**unnamed hex literals (gamecode)** (1828); five sites, from the five families with the most:

- `Rabbids/UserInterface/GamePad/DRCApplication.cpp:263` (Rabbids/UserInterface): `-1,    -1,    0xF0, 0xF1, 0xEB, 0xED,  0xF2,  0xF3,  0xEC,  0x112,`
- `Rabbids/Bunnies/BaseEnemy_Puppet.cpp:126` (Rabbids/Bunnies): `return HitActionMap::get().find(key, &generic) ? generic : 0x80000;`
- `Rabbids/Save/Records/RecordsWorld.cpp:240` (Rabbids/Save): `{"", reflx::hashName(""), 0x00201002, 0x00000000, 32},`
- `Rabbids/Player/PlayerController/PlayerControllerWeapon.cpp:102` (Rabbids/Player): `drcFire = in->menuHeld(0x10B);`
- `Rabbids/Gameplay/Interactive/SafeHouseStations.cpp:63` (Rabbids/Gameplay): `m_UseCCTVCallback.genericActionSet(0x1000011);`

**decompiler names** (371); five sites, from the five families with the most:

- `LyN/K3D/Occluder/OccluderNarrow.cpp:59` (LyN/K3D): `f32 fVar4, fVar8, fVar9, fVar10, fVar11, fVar12, fVar13, fVar14, fVar15, fVar16, fVar17, f`
- `LyN/K3D/Occluder/OccluderNarrow.cpp:60` (LyN/K3D): `f32 local_c = 0, local_38 = 0, local_3c = 0, local_68 = 0, param_2 = 0;`
- `LyN/K3D/Occluder/OccluderNarrow.cpp:61` (LyN/K3D): `f32 local_60[2] = {}, local_58[2] = {}, local_1c[2] = {}, local_2c[2] = {};`
- `LyN/K3D/Occluder/OccluderNarrow.cpp:62` (LyN/K3D): `bool local_40 = false;`
- `LyN/K3D/Occluder/OccluderNarrow.cpp:64` (LyN/K3D): `fVar16 = OR[0];`

**snake_case locals** (14); five sites, from the five families with the most:

- `LyN/K3D/RenderParamsManager.cpp:209` (LyN/K3D): `const f32 before_now = v.now;`
- `LyN/MotionLibrary/Collision/CollideConvex.cpp:383` (LyN/MotionLibrary): `const V4 out_n = -m;`
- `LyN/K3D/Occluder/OccluderNarrow.cpp:60` (LyN/K3D): `f32 local_c = 0, local_38 = 0, local_3c = 0, local_68 = 0, param_2 = 0;`
- `LyN/K3D/Occluder/OccluderNarrow.cpp:62` (LyN/K3D): `bool local_40 = false;`
- `LyN/K3D/Occluder/Occluder.cpp:232` (LyN/K3D): `f32 local_c = fVar9 * fVar11 + fVar10;`

**snake_case free functions** (6); five sites, from the five families with the most:

- `LyN/CRuntime/Msvcr110.cpp:162` (LyN/CRuntime): `f32 libm_sse2_powf(f32 x, f32 y) {`
- `LyN/CRuntime/Msvcr110.cpp:192` (LyN/CRuntime): `f32 libm_sse2_sinf(f32 x) {`
- `LyN/CRuntime/Msvcr110.cpp:211` (LyN/CRuntime): `f32 libm_sse2_cosf(f32 x) {`
- `LyN/CRuntime/Msvcr110.cpp:229` (LyN/CRuntime): `f64 libm_sse2_atan2(f64 y, f64 x) {`
- `LyN/CRuntime/Msvcr110.cpp:262` (LyN/CRuntime): `f32 libm_sse2_asinf(f32 x) {`


## The groups, wave 4: the gamecode (`Rabbids/`)

Each table is one folder (a sub-folder is its own table); a file that is alone in its group and only changes name is not listed. The lines are those of the files today, headers and sources together. Wave 4's first step is the relocations (step 0 above), so the "from" files are in place before their batch.

### 4.1 Behaviours, Entity, Puppet

195 source files become 71 files (6 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **4.1a** (45 sources: `Behaviour`, `ActionBehaviours`, `DeathBehaviours`, `HitBehaviours`, `BehaviourManager`, `PlayerArms`, ...); **4.1b** (51 sources: `PlayerPosture`, `PlayerMovement`, `PlayerPaired`, `PlayerShooting`, `PlayerWeapons`, `PlayerHit`); **4.1c** (50 sources: `ZombieHitReactions`, `ZombiePursuit`, `ZombieActions`, `ZombieGrabs`, `ZombiePathMove`, `ZombieSpecials`, ...); **4.1d** (49 sources: `ActorDamage`, `ActorDetector`, `Entity`, `EntityCommand`, `EntityManager`, `ActionMaps`, ...).

**Status (2026-11-17): 4.1a and 4.1b are done** (merge commit and rewrite commit each; [cleanup-plan.md](cleanup-plan.md) section 12, "Wave 4"): `Behaviour`, `ActionBehaviours`, `DeathBehaviours`, `HitBehaviours`, `PlayerArms`, `PlayerInteraction`, `PlayerTraversal` (4.1a) and `PlayerPosture`, `PlayerMovement`, `PlayerShooting`, `PlayerWeapons`, `PlayerHit` (4.1b) are merged and rewritten. **`PlayerPaired` is two files, not one**: `PlayerPaired` (the paired player) and `PlayerFinishHim` (the finishing blow), because the two are built with different `-ffp-contract=off` handling and the header inline functions inside `BehaviourFinishHim::update` would change in one flagged file (facelift-tools.md, "Wave 4 notes"). For 4.1c and 4.1d: `tools/cleanup_merge.py` merges a group (it reports a mixed-flag group, a clash and a missing source), `BehaviourId` in `Behaviour.h` has an enumerator for every class of the zombies' table (replace the literal in each `id()` and in the tables' `generic<>` / `prepare<>` arguments where the class is known), and [rewrite-brief.md](rewrite-brief.md) is the brief the rewrite agents worked from.

**Status (4.1c merged and rewritten, 2026-11-17)**: the zombies' files are merged and rewritten ([cleanup-plan.md](cleanup-plan.md) section 12, "4.1c"). Three differences from the table: `ZombieGrabs` is two files, `ZombieGrabs` (the grab-bite and the paired bunny: both were on CMake's `-ffp-contract=off` list) and `ZombieEnvironmentGrabs` (the crouch-area and ladder grabs and the finish-him freeze: neither was), because the header's inline functions inside the unflagged half cannot keep their contraction in a flagged unit; `ZombieActions` is off the flag list (it compiles to the same instructions without it); `ZombiePathMove` is the follower and `ZombiePathMoveLinks` its navigation links (988 lines merged, over the soft cap of 900). The rewrite cut `BehaviourHitReaction::enter`, `BehaviourPathMove::command` and `follow`; `BehaviourGrab::update` stays whole (its cut made the compiler inline three functions away); `BehaviourId` has an enumerator for every slot of the zombies' table now.

**Status (4.1d merged and rewritten, 2026-11-17)**: `Entity`, `Puppet` and `Puppet/Outfits` are merged and rewritten (cleanup-plan.md section 12, "4.1d"). Three merges (`Actor`, `Entity.h`, `Shape_Manager`) went through a temporary name because the target differs from a source only by case (facelift-tools.md, "Wave 4 notes", item 10). `Puppet::waterUpdate` and `Puppet::signalsPlay` were not cut (protected members, `Puppet.h` frozen); `HumanPuppet`, `PuppetActions`, `SoftCol` and `Steering` are not in the table and are not rewritten.

Groups (the folder is the target's folder; a file that only moves is not listed):

`Rabbids/Behaviours/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Behaviour` | 362 | `Behaviour` 55; `BehaviourTable` 201; `ZombieBehaviourTable` 106 | pair split by name (`Behaviour.h` / the two tables' sources); hub: header included by 46 files |
| `ActionBehaviours` | 513 | `behaviour_action` 106; `behaviour_paired_action` 407 |  |
| `DeathBehaviours` | 344 | `behaviour_death` 271; `behaviour_decay` 73 |  |
| `HitBehaviours` | 325 | `behaviour_hit` 195; `behaviour_hit_landing` 61; `behaviour_hit_surface` 69 |  |

`Rabbids/Behaviours/Player/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `PlayerArms` | 390 | `behaviour_after_raise` 72; `behaviour_aim` 188; `behaviour_arms` 54; `behaviour_arms_aim` 57; `behaviour_aim_end` 19 |  |
| `PlayerInteraction` | 1204 | `behaviour_backpack` 235; `behaviour_interaction` 569; `behaviour_player_action` 65; `behaviour_scanner` 335 | 992 lines in one file |
| `PlayerTraversal` | 1226 | `behaviour_commode` 383; `behaviour_deep_water` 165; `behaviour_ladder` 424; `behaviour_obstacle` 254 | 1046 lines in one file |
| `PlayerPosture` | 669 | `behaviour_crouch_in` 180; `behaviour_crouched` 113; `behaviour_sleep` 151; `behaviour_slide` 225 |  |
| `PlayerMovement` | 516 | `behaviour_fatal_fall` 54; `behaviour_forced_move` 39; `behaviour_run` 74; `behaviour_stamina_refill` 30; `behaviour_stand_still` 48; `behaviour_uturn` 180; `behaviour_walk` 91 |  |
| `PlayerPaired` | 236 | `behaviour_paired_player` 236 | done: `PlayerFinishHim` (309) is its own file, see the status above |
| `PlayerShooting` | 639 | `behaviour_melee_attack` 101; `behaviour_push` 157; `behaviour_refire` 51; `behaviour_reload` 82; `behaviour_shoot` 199; `behaviour_shoot_release` 49 |  |
| `PlayerWeapons` | 370 | `behaviour_mounted_weapon` 182; `behaviour_weapon_clear` 40; `behaviour_weapon_current` 55; `behaviour_weapon_switch` 93 |  |
| `PlayerHit` | 209 | `behaviour_player_hit` 81; `behaviour_player_hit_explosion` 105; `behaviour_player_hit_third` 23 |  |

`Rabbids/Behaviours/Zombies/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ZombieHitReactions` | 753 | `behaviour_burn` 113; `behaviour_hit_explosion` 55; `behaviour_hit_reaction` 452; `behaviour_hit_reaction_ragdoll` 105; `behaviour_hit_reaction_down` 28 |  |
| `ZombiePursuit` | 636 | `behaviour_chase` 98; `behaviour_move_and_play` 129; `behaviour_prepare_attack` 290; `behaviour_scripted_move` 119 |  |
| `ZombieActions` | 407 | `behaviour_delayed_action` 69; `behaviour_fall` 50; `behaviour_generic_action` 106; `behaviour_play_action` 108; `behaviour_wait_upright` 47; `behaviour_play_generic` 27 | done: off the flag list (4.1c) |
| `ZombieGrabs` | 614 | `behaviour_grab` 473; `behaviour_paired_bunny` 63 | done: the flagged half (merged 4.1c) |
| `ZombieEnvironmentGrabs` | 524 | `behaviour_environment_grab` 439; `behaviour_finish_him_freeze` 78 | done: the unflagged half (merged 4.1c) |
| `ZombiePathMove` | 798 | `behaviour_path_move` 677; `ZombiePathMove` 121 | done: renamed (4.1c) |
| `ZombiePathMoveLinks` | 311 | `behaviour_path_move_links` 311 | done: split off, its class header is `ZombiePathMove.h` (4.1c) |
| `ZombieSpecials` | 862 | `behaviour_punch` 208; `behaviour_scream` 221; `behaviour_spit` 182; `behaviour_teleport` 251 |  |

`Rabbids/Entity/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Actor` | 824 | `actor` 266; `actor_ground_material` 111; `Actor` 447 | done (4.1d): the source's old name differed from the header's only by case, so the merge went through a temporary name; hub: header included by 41 files |
| `ActorDamage` | 530 | `actor_burn` 15; `actor_corpse` 68; `actor_damage` 392; `actor_fall` 55 | done (4.1d) |
| `ActorDetector` | 758 | `actor_detector` 217; `actor_detector_perception` 326; `ActorDetector` 215 | done (4.1d) |
| `Entity` | 605 | `Entity` 338; `entity` 244; `entity_handle` 23 | done (4.1d): the header is `Entity` with the handle first (the entity uses it), the source stays `Entity.cpp` |
| `EntityManager` | 298 | `EntityManager` 298 |  |

`Rabbids/Puppet/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ActionMaps` | 210 | `hit_action_map` 65; `generic_action_map` 145 | done (4.1d) |
| `Puppet` | 1152 | `Puppet` 1152 | hub: header included by 67 files |
| `PuppetEffects` | 357 | `puppet_effects` 151; `puppet_water` 206 | done (4.1d) |
| `PuppetRagdoll` | 382 | `puppet_ragdoll` 198; `puppet_signals` 184 | done (4.1d) |

`Rabbids/Puppet/Outfits/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `CharactersCyclingManager` | 579 | `CharactersCyclingManager` 579 |  |
| `EnumManagers` | 558 | `enum_color_manager` 52; `enum_list_enum_manager` 116; `enum_mta_manager` 86; `enum_object_manager` 161; `enum_skin_set_manager` 71; `enum_textile_set_manager` 72 | done (4.1d) |
| `Shape_Manager` | 1051 | `shape_manager` 542; `shape_manager_channels` 193; `Shape_Manager` 316 | done (4.1d): through a temporary name too |

### 4.2 Zombies

75 source files become 29 files (1 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **4.2a** (41 sources: `BaseEnemy_Puppet`, `ZombieNavigation`, `EnemyManager`, `InterestManager`, `BunnyActor`, `BunnyActorDamage`, ...); **4.2b** (34 sources: `BunnyControllerStates`, `BunnyPuppet`, `BunnyPuppetActions`, `AI_Horde`, `EnemyInWave`, `AI_Spawner_Template`, ...).

**Status (4.2a merged and rewritten, 2026-11-17)**: `BaseEnemy_Puppet`, `ZombieNavigation`, `EnemyManager`, `InterestManager`, `BunnyActor`, `BunnyActorDamage`, `BunnyActorSpecials` and `BunnyActorLoot` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "4.2a"). None of the eight targets differs from a source only by case, so no temporary name was needed (the ones of 4.2b that do: `AI_Horde`, `AI_Spawner_Template`, `Section_LD`). `tools/cleanup_merge.py` now handles a part that opens with its comment and then its includes, and writes the own-header include only for a header that exists; the one hand fix was the name clash `kNeck` (`kNeckBone`) and one `#pragma clang fp contract(on)` / `(off)` pair around `BunnyActor::smellSoundUpdate`. The rewrite cut `BunnyActor::hitAction` (three steps and a helper); `tuningTake` stays whole.

**Status (4.2b merged and rewritten, 2026-11-17)**: `BunnyController`, `BunnyPuppet`, `BunnyPuppetActions`, `AI_Horde`, `EnemyInWave`, `AI_Spawner_Template`, `PlayerZombieSpawner` and `Section_LD` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "4.2b"). **`BunnyPuppet` is two files**: `BunnyPuppet` and `BunnyPuppetSpecials` (the super zombie's map, the effect signals, the stuck, jammer and helmet parts), because the effect signals inline a `Rabbids/Math` header function that only an unflagged unit keeps fused. `AI_Horde` (header and source), `AI_Spawner_Template` and `Section_LD` went through a temporary name (case-only targets). The rewrite cut `BunnyController::engageDecide` (three helpers); `BunnyControllerStates` is 1,392 lines after it (a later cut by sub-topic is possible).

Groups (the folder is the target's folder; a file that only moves is not listed):

`Rabbids/Bunnies/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `BaseEnemy_Puppet` | 584 | `base_enemy_puppet` 200; `base_enemy_puppet_look_at` 193; `BaseEnemy_Puppet` 191 | pair split by name (the header and the old snake_case source); done (4.2a); hub: header included by 44 files |
| `ZombieNavigation` | 323 | `compass_rose` 109; `obstacle_avoidance` 214 | done (4.2a) |
| `EnemyManager` | 732 | `enemy_manager` 456; `enemy_manager_methods` 85; `EnemyManager` 191 | pair split by name (the header and the old snake_case source); done (4.2a) |
| `InterestManager` | 568 | `interest_manager` 487; `interest_point` 81 | done (4.2a) |

`Rabbids/Bunnies/BunnyActor/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `BunnyActor` | 1902 | `bunny_actor` 814; `bunny_actor_burn` 35; `bunny_actor_decay` 42; `bunny_actor_difficulty` 43; `bunny_actor_push` 67; `bunny_actor_sound` 50; `bunny_actor_stuck` 33; `BunnyActor` 818 | pair split by name (the header and the old snake_case source); done (4.2a); hub: header included by 66 files; 1084 lines in one file |
| `BunnyActorDamage` | 691 | `bunny_actor_damage` 264; `bunny_actor_finish_him` 220; `bunny_actor_gamer_tag` 92; `bunny_actor_player_zombie` 115 | done (4.2a) |
| `BunnyActorSpecials` | 599 | `bunny_actor_explosive` 95; `bunny_actor_jammer` 85; `bunny_actor_screamer` 92; `bunny_actor_specials` 262; `bunny_actor_spitter` 65 | done (4.2a) |
| `BunnyActorLoot` | 321 | `bunny_actor_links` 103; `bunny_actor_loot` 84; `bunny_actor_virucide` 134 | done (4.2a) |

`Rabbids/Bunnies/BunnyController/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `BunnyController` | 841 | `bunny_controller` 251; `bunny_controller_finish_him` 30; `bunny_controller_scream` 66; `bunny_controller_spit` 83; `bunny_controller_stuck` 112; `bunny_controller_teleport` 92; `BunnyController` 207 | pair split by name (the header and the old snake_case source); done (4.2b) |

`Rabbids/Bunnies/BunnyPuppet/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `BunnyPuppet` | 862 | `bunny_puppet` 321; `bunny_puppet_effects` 55; `bunny_puppet_helmet` 101; `bunny_puppet_jammer` 47; `bunny_puppet_stuck` 45; `bunny_puppet_super` 40; `BunnyPuppet` 253 | pair split by name (the header and the old snake_case source); done (4.2b): two files, `BunnyPuppet` and `BunnyPuppetSpecials` (the satellites, unflagged) |
| `BunnyPuppetActions` | 501 | `bunny_puppet_anti_penetration` 204; `bunny_puppet_generic_actions` 297 | done (4.2b) |

`Rabbids/Bunnies/Horde/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `AI_Horde` | 640 | `ai_horde` 176; `ai_horde_methods` 152; `wave` 135; `ai_director` 177 | done (4.2b) (through a temporary name) |
| `EnemyInWave` | 606 | `enemy_in_wave` 208; `enemy_in_wave_filter` 120; `enemy_in_wave_spawn` 149; `EnemyInWave` 129 | pair split by name (the header and the old snake_case source); done (4.2b) |

`Rabbids/Bunnies/Spawning/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `AI_Spawner_Template` | 876 | `ai_spawner_template` 244; `ai_spawner_template_methods` 307; `ZombiTunning` 171; `AI_Spawner_Template` 154 | pair split by name (the header and the old snake_case source); done (4.2b) (through a temporary name) |
| `PlayerZombieSpawner` | 262 | `PlayerZombieSpawner` 220; `prohibited_player_zombie` 42 | done (4.2b) |
| `Section_LD` | 387 | `section_ld` 131; `section_ld_methods` 36; `section_ld_path` 108; `Section_LD` 112 | pair split by name (the header and the old snake_case source); done (4.2b) (through a temporary name) |

### 4.3 Player

59 source files become 33 files (8 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **4.3a** (33 sources: `GPE_TorchLight`, `Inventory`, `PadRumble`, `HumanPuppetFPS`, `HumanPuppetFPSArms`, `HumanPuppetFPSMotion`, ...); **4.3b** (26 sources: `PlayableActorWeapons`, `PlayableActorSenses`, `PlayableActorFlashLight`, `PlayableActorHud`, `PlayableActorInventory`, `PlayableActorPuppets`, ...).

**Status (4.3b merged and rewritten, 2026-11-17)**: `PlayableActorWeapons`, `PlayableActorSenses`, `PlayableActorFlashLight`, `PlayableActorHud`, `PlayableActorInventory`, `PlayableActorPuppets`, `PlayerManager` (+ `PlayerManagerState.h`), `PlayerManagerLists`, `PlayerManagerInput` and `PlayerManagerMiniMap` are merged and rewritten ([cleanup-plan.md](cleanup-plan.md) section 12, "4.3b"); `PlayableActor::moveInput` and `flashLightUpdate` stay whole (the flagged units refuse a cut), `PlayerManagerInput` is 1,476 lines.

**Status (4.3a merged and rewritten, 2026-11-17)**: `Inventory`, `PadRumble`, `GPE_TorchLight`, `HumanPuppetFPS`, `HumanPuppetFPSArms`, `HumanPuppetFPSMotion`, `HumanPuppetThird`, `PlayableActor` and `PlayableActorHealth` are merged and rewritten ([cleanup-plan.md](cleanup-plan.md) section 12, "4.3a"); the old `playable_actor` header is `PlayableActor.h` and its records are `PlayableActorState.h`. **`human_puppet_fps_hand_ik` is in `HumanPuppetFPS`, not `HumanPuppetFPSArms`** (the arms are built with `-ffp-contract=off`, the hand IK inlines header functions that must stay fused).

Groups (the folder is the target's folder; a file that only moves is not listed):

`Rabbids/Player/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `GPE_TorchLight` | 157 | `torch_light` 157 | done (4.3a) |
| `Inventory` | 618 | `Inventory` 618 |  |

`Rabbids/Player/HumanPuppetFPS/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `HumanPuppetFPS` | 1301 | `human_puppet_fps` 648; `human_puppet_fps_effects` 32; `human_puppet_fps_generic_actions` 56; `human_puppet_fps_lower_body` 51; `human_puppet_fps_hand_ik` 82; `HumanPuppetFPS` 432 | done (4.3a, merge); pair split by name (`HumanPuppetFPS.h` / `HumanPuppetFPS.cpp`); hub: header included by 69 files |
| `HumanPuppetFPSArms` | 166 | `human_puppet_fps_arms` 166 | done (4.3a); `human_puppet_fps_hand_ik` went into `HumanPuppetFPS` (flag) |
| `HumanPuppetFPSMotion` | 784 | `human_puppet_fps_crouch` 207; `human_puppet_fps_footsteps` 259; `human_puppet_fps_idle_variations` 127; `human_puppet_fps_recoil` 191 | done (4.3a) |

`Rabbids/Player/HumanPuppetThird/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `HumanPuppetThird` | 768 | `human_puppet_third` 326; `human_puppet_third_effects` 84; `human_puppet_third_generic_actions` 63; `HumanPuppetThird` 295 | done (4.3a, merge); pair split by name (`HumanPuppetThird.h` / `human_puppet_third`) |

`Rabbids/Player/PlayableActor/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `PlayableActor` | 730 | `playable_actor` 447; `playable_actor_attacked` 107; `playable_actor_behaviours` 34; `playable_actor_breath` 119; `playable_actor_burn` 23 | done (4.3a, merge); the header is `PlayableActor.h` + `PlayableActorState.h` (the three plain records) |
| `PlayableActorHealth` | 790 | `playable_actor_blood` 166; `playable_actor_health` 260; `playable_actor_hit_indicators` 119; `playable_actor_shakes` 59; `playable_actor_spit_screen` 49; `playable_actor_water_screen` 137 | done (4.3a, merge) |
| `PlayableActorWeapons` | 674 | `playable_actor_drop` 145; `playable_actor_weapon` 529 | done (4.3b, merge) |
| `PlayableActorSenses` | 448 | `playable_actor_explore` 298; `playable_actor_interaction` 150 | done (4.3b, merge) |
| `PlayableActorInventory` | 468 | `playable_actor_inventory` 199; `playable_actor_reload` 269 | done (4.3b, merge) |
| `PlayableActorPuppets` | 653 | `playable_actor_landing` 78; `playable_actor_puppets` 298; `playable_actor_reset` 201; `playable_actor_stimuli` 76 | done (4.3b, merge); a mixed `-ffp-contract=off` group that compiles equal |
| `PlayableActorState` | 46 | (the records `MoveTweakData`, `RotationTweakData`, `ControlInput` of the old `playable_actor` header) | done (4.3a): the nested records stay in the class |

`Rabbids/Player/PlayerManager/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `PlayerManager` | 1083 | `player_cameras` 42; `player_drc_level` 24; `player_manager` 1017 | done (4.3b, merge); the header is `PlayerManager.h` + `PlayerManagerState.h` |
| `PlayerManagerLists` | 347 | `player_items_seen` 118; `player_manager_cinematic` 204; `player_manager_item_discovery` 25 | done (4.3b, merge) |
| `PlayerManagerInput` | 1138 | `player_manager_keys` 372; `player_manager_pad` 333; `player_manager_touch` 433 | done (4.3b, merge); 1126 lines in one file |
| `PlayerManagerState` | 192 | (the `action` ids, `Options` and `Player` of the old `player_manager` header) | done (4.3b): the nested records stay in the manager |

### 4.4 Weapons, Effects, Camera

99 source files become 45 files (3 are one-class files that only move or rename).

**Status (4.4a merged and rewritten, 2026-11-17)**: `AimingHelper`, `DamageInfo`, `WeaponUpgrades`, `Weapon_Puppet`, `Effect_Base`, `Effect_Explosion`, `ProjectileKinds`, `WeaponEntityHolder`, `Weapon_Entity_HandToHand` and `WeaponEntityShots` are merged, `Weapon_Entity.cpp` and `Weapon_Entity_Disposable.cpp` renamed ([cleanup-plan.md](cleanup-plan.md) section 12, "4.4a"). **`Weapon_Puppet` is two files**: `Weapon_Puppet` and `WeaponPuppetCartridges` (the shotgun's shells, built with `-ffp-contract=off`; the rest of the puppet is not, and `casingEject` inlines header functions that a pragma cannot restore). `Weapon_Puppet`, `Effect_Base` (both files) and `Effect_Explosion` went through a temporary name (case-only targets); `WeaponUpgrades.h` puts `WeaponPerkForUpdagrade` first. The rewrite cut `Weapon_Entity::crosshairUpdate` (two steps) and `Weapon_Entity_HandToHand::capsuleHits` (four steps) and took `pelletDirection` out of `pressHits`; the other long functions stay whole (cleanup-plan.md section 12, "4.4a, the readability rewrite").

**Status (4.4b merged and rewritten, 2026-11-17)**: `WeaponEntityReload`, `SFXManager`, `CharacterVFX`, `CharacterVfxSpecials`, `CharacterVfxHits`, `LightEffects`, `BaseCameras`, `CAM_PlayableActorCamera` and `ViewportManager` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "4.4b"). **`ViewportManager` is two files**: `ViewportManager` (the core, flagged `-ffp-contract=off`) and `ViewportManagerLayout` (the display modes and the layout, not flagged). `CAM_PlayableActorCamera` went through a temporary name (a case-only target); `CharacterVFX.h` puts the three records before the class; `WeatherManager` only keeps its name. The rewrite cut `CAM_PlayableActorCamera::customPick` (two steps; `viewAfter` stays whole: its cuts made inlined header functions vanish) and moved the decay part of `CharacterVfxSpecials` last (its file-level `contract(off)` holds to the end of the file).

Batches (about 50 sources each, cut between groups): **4.4a** (53 sources: `AimingHelper`, `DamageInfo`, `WeaponUpgrades`, `Weapon_Puppet`, `Effect_Base`, `Effect_Explosion`, ...); **4.4b** (46 sources: `WeaponEntityReload`, `WeatherManager`, `SFXManager`, `CharacterVFX`, `CharacterVfxSpecials`, `CharacterVfxHits`, ...).

Groups (the folder is the target's folder; a file that only moves is not listed):

`Rabbids/Weapons/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `AimingHelper` | 861 | `AimingHelpManager` 125; `aiming_helper` 193; `aiming_helper_sight` 114; `aiming_helper_snap` 198; `aiming_help_manager` 77; `AimingHelper` 127; `obj_owner` 27 | pair split by name (the old `aiming_help_manager` header and `AimingHelpManager` source) |
| `DamageInfo` | 337 | `DamageInfo` 208; `attack_type` 71; `weapon_hits` 58 |  |
| `WeaponUpgrades` | 457 | `weapon_entity_perks` 71; `weapon_perk_for_upgrade` 120; `weapon_stats` 249; `weapon_handling_upgrade` 17 |  |
| `Weapon_Puppet` | 541 | `weapon_puppet` 145; `weapon_puppet_cartridges` 169; `weapon_puppet_idle` 52; `Weapon_Puppet` 175 | pair split by name (`Weapon_Puppet.h` / `Weapon_Puppet.cpp`) |

`Rabbids/Weapons/Projectiles/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Effect_Base` | 534 | `effect_base` 219; `Effect_BulletImpact` 201; `effect_zone` 114 |  |
| `Effect_Explosion` | 908 | `effect_explosion` 640; `effect_explosion_molotov` 119; `Effect_Explosion` 149 | pair split by name (`Effect_Explosion.h` / `Effect_Explosion.cpp`) |
| `ProjectileKinds` | 357 | `projectile_arrow` 113; `projectile_ray` 174; `projectile_throwing` 47; `projectile_bullet` 23 |  |

`Rabbids/Weapons/Weapon_Entity/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Weapon_Entity` | 1625 | `weapon_entity` 967; `Weapon_Entity` 658 | pair split by name (`Weapon_Entity.h` / `Weapon_Entity.cpp`); hub: header included by 47 files; 967 lines in one file |
| `WeaponEntityHolder` | 353 | `weapon_entity_crosshair` 272; `weapon_entity_puppets` 81 |  |
| `Weapon_Entity_Disposable` | 123 | `weapon_entity_disposable` 94; `Weapon_Entity_Disposable` 29 | pair split by name (`Weapon_Entity_Disposable.h` / `Weapon_Entity_Disposable.cpp`) |
| `Weapon_Entity_HandToHand` | 714 | `weapon_entity_hand_to_hand` 218; `weapon_entity_hand_to_hand_sweeps` 364; `Weapon_Entity_HandToHand` 132 | pair split by name (`Weapon_Entity_HandToHand.h` / `Weapon_Entity_HandToHand.cpp`) |
| `WeaponEntityShots` | 358 | `weapon_entity_press_hits` 294; `weapon_entity_trap` 64 |  |
| `WeaponEntityReload` | 519 | `weapon_entity_reload` 373; `weapon_entity_special_reload` 146 |  |

`Rabbids/Effects/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `WeatherManager` | 902 | `WeatherManager` 902 |  |
| `SFXManager` | 581 | `MatAnimGroup` 96; `sfx_manager` 393; `sfx_material_setup` 92 |  |
| `CharacterVFX` | 1009 | `character_vfx` 878; `gore_log` 43; `dismemberment` 31; `fade_params` 25; `hit_entry` 32 |  |
| `CharacterVfxSpecials` | 503 | `character_vfx_burning` 75; `character_vfx_decay` 153; `character_vfx_jammer` 171; `character_vfx_screamer` 39; `character_vfx_specials` 65 |  |
| `CharacterVfxHits` | 418 | `character_vfx_cut` 205; `character_vfx_hits` 213 |  |
| `LightEffects` | 512 | `GFX_LightAnim` 309; `SynchronizedBlink` 203 |  |

`Rabbids/Camera/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `BaseCameras` | 376 | `cam_base_camera` 225; `cam_cinematic_camera` 82; `cam_mode_params` 69 |  |
| `CAM_PlayableActorCamera` | 1145 | `cam_playable_actor_camera` 149; `cam_playable_actor_camera_collision` 161; `cam_playable_actor_camera_custom` 204; `cam_playable_actor_camera_modes` 303; `cam_playable_actor_camera_third` 146; `CAM_PlayableActorCamera` 182 | pair split by name (`CAM_PlayableActorCamera.h` / `CAM_PlayableActorCamera.cpp`); 963 lines in one file |
| `ViewportManager` | 727 | `viewport_manager` 226; `viewport_manager_display` 86; `viewport_manager_layout` 235; `ViewportManager` 180 | pair split by name (`ViewportManager.h` / `ViewportManager.cpp`) |

### 4.5 Gameplay

97 source files become 49 files (5 are one-class files that only move or rename). **Done (4.5a and 4.5b): 97 files became 51**: the two flag splits (`SondraAim`, `InteractiveObjectsManager`) are the two files more.

Batches (about 50 sources each, cut between groups): **4.5a** (48 sources: `MiniMapElements`, `MountedWeapon`, `AI_Mover`, `GPE_Raven`, `Sondra`, `Door`, ...); **4.5b** (49 sources: `SafeHouseStations`, `InteractiveCallback`, `InteractiveObjects`, `InteractiveTemplate`, `LootSpawners`, `AI_InteractiveObjectCallback`, ...).

**Status (4.5a merged and rewritten, 2026-11-17)**: `MiniMapElements`, `MountedWeapon`, `GPE_Raven`, `Sondra` (not merged: see below), `Door`, `DoorStates`, `Paffable` and `Traps` are done ([cleanup-plan.md](cleanup-plan.md) section 12, "4.5a"). **`Sondra` is two files, not one**: `Sondra` and `SondraAim` (the aim, the only half built with `-ffp-contract=off`); merged flagged or unflagged, the other half lost its fused arithmetic (the asm compare lists `fmadd` against `fmul` and `fadd` in `aimPoseUpdate`, `chainSolve`, `vecSlerp` and `laserUpdate`). `Door`, `GPE_Raven` and `Sondra` went through a temporary name (case-only targets). The merge tool's mixed-flag report missed the `Sondra` pair and dropped the flag of `sondra_aim` from CMake: the compile database was read. `Traps.h` puts `AI_Trap` before its subclass `AI_MineTrap`; `MiniMapElements.cpp` renames the three classes' same-named file-local helpers per class. The rewrite cut `Door::init` (six steps); `SondraAim::aimPoseUpdate` stays whole (115 lines), and nothing else is over 120 lines.

**Status (4.5b merged and rewritten, 2026-11-17)**: `SafeHouseStations`, `InteractiveObjects`, `LootSpawners`, `AI_InteractiveObjectCallback`, `ScannerPickableKinds`, `ScannerPickable`, `Crossable_Gen` and `MovementAreas` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "4.5b"); `InteractiveCallback`, `InteractiveTemplate`, `PickableObject`, `ItemsDropManager` and `RessourcesManager` only keep their names. **`InteractiveObjects` has two source files**: `InteractiveObjects` (the panel and the object) and `InteractiveObjectsManager` (the manager; the only half built with `-ffp-contract=off`): merged, `InteractiveObjects::reset`, `direction` and `directionUpdate` lost their fused arithmetic (`rotateCW` is a header inline function, so a pragma cannot restore it); the header holds both classes. The compile database again disagreed with the merge tool's mixed-flag report (it said `MovementAreas` was mixed; all four files were flagged). `ScannerPickable` and `Crossable_Gen` went through a temporary name (case-only targets). `AI_InteractiveObjectCallback.cpp` keeps `loot_trace` (the loot diagnostic) as the last part with its own namespace, in the header too; the second `kChest` is dropped. The rewrite cut `InteractiveObjectsManager::managerUpdate` (eight steps), `ItemsDropManager::deal` (five steps) and `ScannerPickableKinds::itemType` (two halves).

Groups (the folder is the target's folder; a file that only moves is not listed):

`Rabbids/Gameplay/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `MiniMapElements` | 644 | `minimap_area_text` 151; `minimap_danger` 152; `minimap_sector` 46; `nav_geometry_ghost` 83; `sonar_actor` 89; `sonar_actor_mdl` 123 | done (4.5a merged): the three classes' file-local `callbackApplyOn`, `callbackApplyOff`, `methodApplyOn`, `methodApplyOff` and `g_methods` are `areaText...`, `danger...` and `sonarMdl...` |
| `MountedWeapon` | 533 | `mounted_weapon` 211; `mounted_weapon_heat` 154; `mounted_weapon_target` 48; `MountedWeapon` 120 | pair split by name (the header and the old snake_case source); done (4.5a merged) |
| `AI_Mover` | 562 | `AI_Mover` 562 |  |
| `GPE_Raven` | 429 | `gpe_raven` 157; `gpe_raven_damage` 67; `gpe_raven_fall` 110; `gpe_raven_pickup` 43; `GPE_Raven` 52 | pair split by name (the header and the old snake_case source); done (4.5a merged, through a temporary name: the target differs from the old `gpe_raven` source only by case) |
| `Sondra` | 785 | `sondra` 507; `sondra_aim` 167; `Sondra` 111 | pair split by name (the header and the old snake_case source); done (4.5a): **two files, not one**: `Sondra` (the old `sondra`, renamed by case) and `SondraAim` (the old `sondra_aim`), because only the aim half was built with `-ffp-contract=off` and merged in either flag one half loses its fused arithmetic (`aimPoseUpdate`, `chainSolve`, `vecSlerp`, `laserUpdate`) |

`Rabbids/Gameplay/Doors/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Door` | 1619 | `door` 1080; `door_methods` 141; `Door` 398 | pair split by name (the header and the old snake_case source); 1221 lines in one file; done (4.5a merged, through a temporary name: a case-only target; flagged, the script methods compile equal) |
| `DoorStates` | 680 | `door_locks` 96; `door_states` 417; `door_zombies` 167 | done (4.5a merged): mixed flags, the unflagged locks part compiles equal in the flagged file; one `kNoFlags` kept |

`Rabbids/Gameplay/Hazards/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Paffable` | 422 | `ai_paffable` 180; `radar_jammer` 78; `zone_paf` 164 | done (4.5a merged) |
| `Traps` | 461 | `mine_trap` 398; `trap` 63 | done (4.5a merged): the header has `AI_Trap` before `AI_MineTrap` (its base) |

`Rabbids/Gameplay/Interactive/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `SafeHouseStations` | 431 | `cctv_office` 97; `InteractiveBed` 197; `workbench` 137 | done (4.5b merged) |
| `InteractiveObjects` | 777 | `interactive_objects` 303; `interactive_objects_manager` 474 | done (4.5b): **two source files**: `InteractiveObjects` (the panel and the object) and `InteractiveObjectsManager` (the manager, the only half built with `-ffp-contract=off`: merged flagged, `reset` and `direction` lost their fused `rotateCW`); one header holds both classes |

`Rabbids/Gameplay/Loot/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `LootSpawners` | 247 | `hub_cctv` 97; `ressource_spawner` 150 | done (4.5b merged): mixed flags, the unflagged hub part compiles equal in the flagged file |
| `AI_InteractiveObjectCallback` | 1131 | `ai_interactive_object_callback` 644; `ai_interactive_object_callback_parts` 118; `ai_interactive_object_callback_use` 297; `loot_trace` 72 | done (4.5b merged): `loot_trace` keeps its own namespace at the end of the file and the header; one `kChest` kept |
| `PickableObject` | 424 | `PickableObject` 424 |  |
| `ItemsDropManager` | 619 | `ItemsDropManager` 619 |  |
| `RessourcesManager` | 758 | `RessourcesManager` 758 |  |

`Rabbids/Gameplay/Scanner/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ScannerPickableKinds` | 655 | `MiniMap_Objective` 181; `scanner_pickable_result` 165; `scanner_pickable_type` 309 | done (4.5b merged) |
| `ScannerPickable` | 736 | `scanner_pickable` 190; `scanner_pickable_mark` 123; `scanner_pickable_marker` 189; `ScannerPickable` 234 | pair split by name (the header and the old snake_case source); done (4.5b merged, through a temporary name: a case-only target) |

`Rabbids/Gameplay/Traversal/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Crossable_Gen` | 449 | `crossable_gen` 255; `crossable_gen_methods` 69; `Crossable_Gen` 125 | pair split by name (the header and the old snake_case source); done (4.5b merged, through a temporary name: a case-only target; mixed flags, the methods part compiles equal) |
| `MovementAreas` | 824 | `crouch_area` 139; `ladder` 244; `obstacle_low` 214; `slide_area` 227 | done (4.5b merged): all four were flagged |

### 4.6 Triggers, Managers

53 source files become 21 files (2 are one-class files that only move or rename).

**Status (4.6a merged and rewritten, 2026-11-17)**: `Trigger`, `TriggerExec`, `TriggerExecDisplay`, `TriggerExecPlayer` and `TriggerExecObjects` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "4.6a"), and with `ActivatorEvent` and `Sequencer_LD` rewritten; nothing in the group was built with `-ffp-contract=off`, so every merged file is equal to its old files by assembly. `Trigger` went through a temporary name (case-only target); the merge tool's empty `namespace Rabbids {}` placeholders (for parts in `ai` and `sharedLib`) are removed; no function was over 120 lines.

**Status (4.6b merged and rewritten, 2026-11-17)**: `TriggerTest`, `TriggerTestObjects`, `TriggerTestGamePad`, `AIManager`, `GameManager` and `GameMaterialManagers` are merged and rewritten ([cleanup-plan.md](cleanup-plan.md) section 12, "4.6b"); `Rabbids/Triggers` went from 37 files to 15 and `Rabbids/Managers` from 16 to 6 (headers and sources; no flag split). `GameMaterialManagers` is the one mixed-flag group (the game-material manager flagged, the association manager not) and compiles equal merged flagged. `AIManager` differs from its old files only by inlined callees (the achievements' methods and `AIManager::instance`). The 4.6 merges needed no case-only target after `Trigger`.

Batches (about 50 sources each, cut between groups): **4.6a** (25 sources: `ActivatorEvent`, `Trigger`, `Sequencer_LD`, `TriggerExec`, `TriggerExecDisplay`, `TriggerExecPlayer`, ...); **4.6b** (28 sources: `TriggerTest`, `TriggerTestObjects`, `TriggerTestGamePad`, `AIManager`, `GameManager`, `GameMaterialManagers`).

Groups (the folder is the target's folder; a file that only moves is not listed):

`Rabbids/Triggers/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Trigger` | 413 | `methods` 124; `trigger` 289 | hub: header included by 67 files |
| `TriggerExec` | 425 | `trigger_exec` 77; `trigger_exec_inventory` 84; `trigger_exec_missions` 71; `trigger_exec_rebirth` 38; `trigger_exec_score` 33; `TriggerExec` 122 | pair split by name (`TriggerExec.h` / `TriggerExec.cpp`) |
| `TriggerExecDisplay` | 273 | `trigger_exec_dialog` 56; `trigger_exec_display_text` 87; `trigger_exec_minimap` 51; `trigger_exec_scanner` 45; `trigger_exec_shortcuts` 34 |  |
| `TriggerExecPlayer` | 543 | `trigger_exec_events` 228; `trigger_exec_player` 315 |  |
| `TriggerExecObjects` | 645 | `trigger_exec_objects` 284; `trigger_exec_paf` 185; `trigger_exec_physics` 89; `trigger_exec_zombies` 87 |  |
| `TriggerTest` | 445 | `trigger_test` 70; `trigger_test_inventory` 57; `trigger_test_missions` 120; `trigger_test_sound` 30; `trigger_test_spawners` 71; `TriggerTest` 97 | pair split by name (`TriggerTest.h` / `TriggerTest.cpp`) |
| `TriggerTestObjects` | 712 | `trigger_test_actors` 256; `trigger_test_objects` 456 |  |
| `TriggerTestGamePad` | 284 | `trigger_test_dialog` 19; `trigger_test_door_picking` 80; `trigger_test_drc` 69; `trigger_test_scanner` 116 |  |

`Rabbids/Managers/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `AIManager` | 404 | `AchievementManager` 162; `ai_manager` 242 | hub: header included by 47 files |
| `GameManager` | 745 | `game_manager` 102; `game_manager_items` 24; `game_manager_markers` 74; `game_manager_prohibited_zones` 42; `game_manager_scanner` 31; `game_manager_shortcuts` 132; `game_manager_weapons` 77; `GameManager` 263 | pair split by name (`GameManager.h` / `GameManager.cpp`); hub: header included by 97 files |
| `GameMaterialManagers` | 306 | `gmat_manager` 252; `material_association_manager` 54 |  |

### 4.7 Flow, Save, UserInterface (Menus, DialogManager, Hud)

110 source files become 53 files (10 are one-class files that only move or rename).

**Status (4.7a merged and rewritten, 2026-11-17)**: `Universe`, `Cheats`, `LevelManager`, `GameFlow`, `GameFlowSession` and `GameFlowDeath` are merged and, with `MapOverwriter` and `GameFlow.h`, rewritten ([cleanup-plan.md](cleanup-plan.md) section 12, "4.7a"); none of the files is built with `-ffp-contract=off`, so no group is mixed; the merged and the rewritten files are equal to the old ones by assembly and by the fingerprint apart from inlining inside the unit.

**Status (4.7b merged and rewritten, 2026-11-17)**: `LoadingKinds`, `Mission`, `Records`, `RecordsWorld`, `SaveManager` and `SaveManagerOptions` are merged and, with `LoadingManager`, `MissionManager`, `RecordsProfile`, `SaveManagerPlayer`, `SaveManagerRecords` and `SaveRecordNodes`, rewritten (cleanup-plan.md section 12, "4.7b"). The batch is cut differently from the list below: it holds the loading, missions and save groups only (`DeveloperMenus` and `MainMenu` go to 4.7c with the menus, the hud and `DialogManager` to 4.7d). `Mission` is a case-only target (merged under a temporary name); two helper clashes were resolved by renaming (`fieldOrThrow` / `fieldOrNull`, `dynLoadingMethods` / `synchroLoadingMethods`); no file is built with `-ffp-contract=off`. The save records' registration functions stay whole and keep their rows (a per-record cut changed the code); their type words and class hashes have names. `SaveManager::treeUpdate` and `treeRead` stay whole too.

**Status (4.7c merged and rewritten, 2026-11-17)**: `DeveloperMenus`, `MainMenu` and `MenuControls` are merged and, with `MainMenuOptions` and `MainMenuSlots`, rewritten (cleanup-plan.md section 12, "4.7c"); the identical colour constants and the `modes` / `onOff` helpers of the cheat and debug menus are kept once; none of the files is built with `-ffp-contract=off`. `MainMenu::displayUpdate` is the one cut function (the adjustment switch, inlined by the compiler).

**Status (4.7d merged and rewritten, 2026-11-17)**: `Hud`, `HudElement`, `HudDrc`, `HudLogs`, `FireManager` and `DialogManager` are merged and, with `HudBagItem` and `TutorialManager`, rewritten (cleanup-plan.md section 12, "4.7d"); `Hud` is a case-only target (merged under a temporary name); the `event` helper is kept once, the two `number` are `number` and `numberWide`, the two method lists are `dialogMethods` and `dialogManagerMethods`; none of the files is built with `-ffp-contract=off`. **4.7 as a whole** (the worklist's 4.7a to 4.7c, cut into four batches by size: 4.7a Flow top level and GameFlow, 4.7b Loading, Missions and Save, 4.7c Menus, 4.7d Hud and DialogManager): 110 sources became 53 targets plus the files that only keep their names.

Batches (about 50 sources each, cut between groups): **4.7a** (40 sources: `Universe`, `Cheats`, `MapOverwriter`, `LevelManager`, `GameFlow`, `GameFlowSession`, ...); **4.7b** (37 sources: `LoadingManager`, `Mission`, `MissionManager`, `Records`, `RecordsWorld`, `RecordsProfile`, ...); **4.7c** (33 sources: `MenuControls`, `FireManager`, `Hud`, `HudBagItem`, `HudElement`, `HudDrc`, ...).

Groups (the folder is the target's folder; a file that only moves is not listed):

`Rabbids/Flow/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Universe` | 433 | `basic_global` 70; `flow_log` 62; `key_by_mission` 91; `Universe` 182; `macromap_state` 28 | hub: header included by 77 files |
| `Cheats` | 240 | `cheat_gate` 92; `cheat_modes` 148 |  |
| `LevelManager` | 542 | `check_point` 76; `level_manager` 143; `outgame_manager` 163; `score_manager` 160 |  |

`Rabbids/Flow/GameFlow/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `GameFlow` | 882 | `game_flow` 307; `game_flow_level` 190; `game_flow_players` 66; `GameFlow` 319 | pair split by name (`GameFlow.h` / `GameFlow.cpp`); hub: header included by 61 files |
| `GameFlowSession` | 706 | `game_flow_credits` 76; `game_flow_ending` 28; `game_flow_front` 119; `GameFlowSession` 483 |  |
| `GameFlowDeath` | 381 | `game_flow_death` 258; `game_flow_debug_pause` 67; `game_flow_rebirth_rules` 56 |  |

`Rabbids/Flow/Loading/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `LoadingKinds` | 516 | `dyn_loading` 161; `shortcut_loading` 216; `synchro_loading` 139 |  |

`Rabbids/Flow/Missions/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Mission` | 390 | `mission` 44; `mission_display` 285; `Mission` 61 | pair split by name (`Mission.h` / the old `mission` source) |

`Rabbids/Save/Records/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Records` | 165 | `record_constructors` 59; `record_read` 93; `Records` 13 | pair split by name (`Records.h` / `Records.cpp`) |
| `RecordsWorld` | 326 | `records_options` 108; `records_world` 218 |  |

`Rabbids/Save/SaveManager/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `SaveManager` | 1054 | `profile_difficulty` 27; `save_manager` 619; `save_manager_operations` 408 | hub: header included by 64 files |
| `SaveManagerOptions` | 508 | `save_manager_options` 246; `save_manager_world` 262 |  |

`Rabbids/UserInterface/Menus/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `DeveloperMenus` | 1044 | `cheat_menu` 227; `debug_input` 59; `debug_menu` 358; `debug_text` 60; `developer_menus` 340 |  |

`Rabbids/UserInterface/Menus/MainMenu/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `MainMenu` | 1298 | `main_menu` 859; `main_menu_launcher` 117; `main_menu_loading` 49; `MainMenu` 273 | pair split by name (`MainMenu.h` / `MainMenu.cpp`); 1025 lines in one file |
| `MenuControls` | 655 | `menu_input` 328; `menu_list` 327 |  |

`Rabbids/UserInterface/Hud/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `FireManager` | 192 | `fire_localizer` 65; `fire_manager` 127 |  |
| `Hud` | 853 | `hud` 413; `hud_cctv_log` 19; `hud_recap` 56; `hud_reset` 88; `Hud` 277 | pair split by name (`Hud.h` / the old `hud` source); hub: header included by 50 files |
| `HudElement` | 528 | `HudCrosshair` 192; `hud_element` 290; `string_format` 46 | hub: header included by 47 files |
| `HudDrc` | 324 | `hud_drc` 33; `hud_drc_minimap` 96; `hud_drc_scanner` 58; `HudDrc` 137 | pair split by name (`HudDrc.h` / `HudDrc.cpp`) |
| `HudLogs` | 393 | `hud_gamertag` 78; `hud_hit_screen` 72; `hud_loot_log` 159; `hud_subtitle` 84 |  |
| `TutorialManager` | 310 | `TutorialManager` 310 |  |

`Rabbids/UserInterface/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `DialogManager` | 857 | `Dialog` 158; `dialog_manager` 278; `dialog_manager_line` 91; `dialog_manager_subtitles` 85; `StringStruct` 89; `DialogManager` 156 | pair split by name (`DialogManager.h` / `DialogManager.cpp`); hub: header included by 48 files |

### 4.8 UserInterface/GamePad

96 source files become 49 files (7 are one-class files that only move or rename).

**Status (4.8a merged, 2026-11-17)**: the 51 sources of the top level of `GamePad/`, `AppAim/` and `AppInventory/` (up to `AppInventoryItems`) are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "4.8a"); the identical `kPlayer` and `ranges` are kept once; no group is mixed by flag. The 28 files of the batch are rewritten (cleanup-plan.md section 12, "4.8a", 11,037 to 13,217 lines); no function was cut (every cut tried changed a compare or a call order).

**Status (4.8b merged, 2026-11-17)**: the 45 sources of `AppInventory/` (the drag, keys and screen parts), `DrcManager/`, `MacroMap/`, `MiniMap/`, `MountedWeapon/` and `Workbench/` are merged (cleanup-plan.md section 12, "4.8b"); `MiniMap` is a case-only target (merged under a temporary name); `DRCManager.h` only moves, so its 105 includers are unchanged by the merge; the identical `isWeapon`, `resolve` and `kPlayer` are kept once, the door part's `signedAngle` is `signedAngleOfSight`. The 21 files of the batch are rewritten (cleanup-plan.md section 12, "4.8b", 10,753 to 13,154 lines); no function was cut.

Batches (about 50 sources each, cut between groups): **4.8a** (51 sources: `DrcSmallApps`, `APPMashing`, `APPQuestItems`, `APP_CCTV`, `APPDigicode`, `AppDoorPicking`, ...); **4.8b** (45 sources: `AppInventoryDrag`, `AppInventoryKeys`, `AppInventoryScreen`, `DRCManager`, `DrcManagerCarousel`, `DrcManagerApps`, ...).

Groups (the folder is the target's folder; a file that only moves is not listed):

`Rabbids/UserInterface/GamePad/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `DrcSmallApps` | 385 | `APPCharacterID` 158; `APPWeaponLevel` 227 |  |
| `APPMashing` | 424 | `app_mashing` 379; `app_slider` 45 |  |
| `APPQuestItems` | 793 | `app_quest_items` 397; `app_quest_items_screen` 218; `APPQuestItems` 178 | pair split by name (`APPQuestItems.h` / `APPQuestItems.cpp`) |
| `APP_CCTV` | 635 | `APP_CCTV` 635 |  |
| `APPDigicode` | 360 | `app_digicode` 192; `app_digicode_input` 103; `APPDigicode` 65 | pair split by name (`APPDigicode.h` / `APPDigicode.cpp`) |
| `AppDoorPicking` | 368 | `app_door_picking` 167; `app_door_picking_input` 127; `AppDoorPicking` 74 | pair split by name (`AppDoorPicking.h` / `AppDoorPicking.cpp`) |
| `DRCApplication` | 468 | `drc_application` 136; `drc_application_icons` 127; `DRCApplication` 205 | pair split by name (`DRCApplication.h` / `DRCApplication.cpp`) |
| `APPGameManual` | 695 | `app_game_manual` 142; `app_game_manual_screen` 216; `app_game_manual_update` 194; `APPGameManual` 143 | pair split by name (`APPGameManual.h` / `APPGameManual.cpp`) |
| `MissionRecap` | 562 | `mission_recap` 126; `mission_recap_list` 175; `mission_recap_update` 163; `MissionRecap` 98 | pair split by name (`MissionRecap.h` / `MissionRecap.cpp`) |
| `APPNotebook` | 1066 | `app_notebook` 216; `app_notebook_screen` 324; `app_notebook_update` 349; `APPNotebook` 177 | pair split by name (`APPNotebook.h` / `APPNotebook.cpp`) |

`Rabbids/UserInterface/GamePad/AppAim/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `APPAim` | 959 | `app_aim` 424; `app_aim_view` 157; `APPAim` 378 | pair split by name (`APPAim.h` / `APPAim.cpp`) |
| `AppAimScan` | 700 | `app_aim_scan` 417; `app_aim_scan_target` 283 |  |

`Rabbids/UserInterface/GamePad/AppInventory/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `AppInventory` | 1640 | `app_inventory` 661; `app_inventory_load` 120; `app_inventory_methods` 90; `app_inventory_naked` 58; `app_inventory_remove` 62; `app_inventory_throwables` 43; `AppInventory` 606 | pair split by name (`AppInventory.h` / `AppInventory.cpp`); hub: header included by 45 files; 1034 lines in one file |
| `AppInventoryItems` | 920 | `app_inventory_add` 405; `app_inventory_loot` 141; `app_inventory_use` 374 | 920 lines in one file |
| `AppInventoryDrag` | 924 | `app_inventory_drag` 795; `app_inventory_icons` 129 | 924 lines in one file |

`Rabbids/UserInterface/GamePad/DrcManager/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `DRCManager` | 1493 | `drc_manager` 758; `drc_manager_methods` 72; `drc_manager_touch` 53; `DRCManager` 610 | pair split by name (`DRCManager.h` / `DRCManager.cpp`); hub: header included by 105 files |
| `DrcManagerApps` | 202 | `drc_manager_jamming` 71; `drc_manager_loot_trace` 53; `drc_manager_macro_map` 52; `drc_manager_scanner` 26 |  |

`Rabbids/UserInterface/GamePad/MacroMap/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `APPMacroMap` | 907 | `app_macro_map` 175; `app_macro_map_life` 225; `app_macro_map_methods` 88; `app_macro_map_save` 79; `APPMacroMap` 340 | pair split by name (`APPMacroMap.h` / `APPMacroMap.cpp`) |
| `AppMacroMapScreen` | 608 | `app_macro_map_input` 350; `app_macro_map_screen` 258 |  |

`Rabbids/UserInterface/GamePad/MiniMap/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `MiniMap` | 979 | `minimap` 449; `minimap_camera` 93; `minimap_floors` 100; `MiniMap` 337 | pair split by name (`MiniMap.h` / the old `minimap` source) |
| `MiniMapPlaces` | 314 | `minimap_dangers` 102; `minimap_doors` 78; `minimap_exits` 85; `minimap_trust` 49 |  |
| `MiniMapIcons` | 861 | `minimap_icons` 376; `minimap_markers` 168; `minimap_sonar` 317 |  |

`Rabbids/UserInterface/GamePad/MountedWeapon/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `AppMountedWeapon` | 602 | `app_mounted_weapon` 189; `app_mounted_weapon_camera` 39; `app_mounted_weapon_control` 78; `app_mounted_weapon_hud` 59; `app_mounted_weapon_look` 149; `AppMountedWeapon` 88 | pair split by name (`AppMountedWeapon.h` / `AppMountedWeapon.cpp`) |
| `AppMountedWeaponFire` | 386 | `app_mounted_weapon_animation` 100; `app_mounted_weapon_effects` 123; `app_mounted_weapon_fire` 163 |  |

`Rabbids/UserInterface/GamePad/Workbench/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `APPWorkbench` | 1019 | `app_workbench` 387; `app_workbench_carousel` 418; `APPWorkbench` 214 | pair split by name (`APPWorkbench.h` / `APPWorkbench.cpp`) |

### 4.9 Audio, Library, Math, Reflection

32 source files become 23 files (1 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **4.9a** (32 sources: `Music`, `SoundPlayers`, `SoundManager`, `Library`, `MsvcRuntime`, `StateMachine`, ...).

**Status (4.9a merged and rewritten, 2026-11-17)**: `Music`, `SoundPlayers`, `Library` (header), `MsvcRuntime`, `Vector`, `InverseKinematics` and `Reflection` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "4.9a"); no group needed a pragma or a split.

Groups (the folder is the target's folder; a file that only moves is not listed):

`Rabbids/Audio/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Music` | 318 | `MusicManager` 141; `MusicPlayer` 177 | done (4.9a, merge) |
| `SoundPlayers` | 477 | `snd_distance_player` 100; `sound_action` 94; `sound_area_for_manager` 60; `sound_bank_object` 35; `sound_kit_player` 188 | done (4.9a, merge); hub: header included by 40 files |
| `SoundManager` | 331 | `SoundManager` 331 |  |

`Rabbids/Library/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Library` | 499 | `ClassRegistration` 44; `Interfaces` 50; `Library` 405 | done (4.9a, merge); pair split by name (`ClassRegistration` / `Library.cpp`); hub: header included by 379 files |
| `MsvcRuntime` | 295 | `LocalTime` 41; `MsvcAlgorithm` 212; `Random` 42 | done (4.9a, merge); hub: header included by 68 files |

`Library/Tools` is not here any more: wave 3b split the old `Tools.cpp` into `Rabbids/Inspection/` (the class `Tools.h`, the export and eight inspector files) and `Rabbids/TestSupport/` (four fixture files), so 4.9 has no `Tools` to cut.

`Rabbids/Math/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Vector` | 224 | `Curves` 29; `Vector` 195 | done (4.9a, merge); hub: header included by 58 files |
| `InverseKinematics` | 201 | `ik_arm` 100; `ik_chain` 101 | done (4.9a, merge) |
| `Matrix` | 558 | `Matrix` 558 | hub: header included by 49 files |

`Rabbids/Reflection/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Reflection` | 652 | `Reflection` 610; `Tuning` 42 | done (4.9a, merge); hub: header included by 148 files |


### 4.10 Leftovers (files no table of 4.1 to 4.9 covered)

How the list was made (2026-11-17, at the main commit after wave 5.7 and 5.4c): every source and header under `engine/src/Rabbids/` (393 files) was matched against the files that the wave-4 merge and rewrite commits changed (`git log` over the 4.1 to 4.9 commits, renames followed, the `Zombies` folder read as `Bunnies`): a file whose largest change in those commits is a few lines (an include or a renamed accessor) was not rewritten. The result was checked against the tables above and against the folders' names in [cleanup-plan.md](cleanup-plan.md) section 12 (a file that no table names is a leftover). The files that a wave-4 table lists were all merged or rewritten; the 4.1d status paragraph already said that `HumanPuppet`, `PuppetActions`, `SoftCol` and `Steering` are "not in the table and are not rewritten".

**39 files, 10,407 lines** (headers and sources) in seven folders. A scan like the one above (unnamed hex literals in code, declarations of one to three letters that are not the allowed ones, `Tuning` variables that are not `tuning`) finds about 200 unnamed hex literals and about 350 short names in them (the scan also counts words such as `on` and `up`); `PlayerControllerWeapon` (menu button codes, `h`, `inv`), `DoorBlocker` (cursor and key tables, `cb`, `inv`), `Steering` (`l`, `p2`, `dot`), `HumanPuppet` (`b1`, `b2`, `pa`), `PlayerController` (`pm`, `h`), `PlayerInspection` (`pm`, `ccm`, `hat`) and the `Tuning` variables `v`, `s` and `p` (`Steering`, `Projectile_Base`, `SFX_ParticuleAutoDestroy`) are the worst. No file has a snake_case name (the underscores are the registered classes' own); `Steering.h` lines 57 and 96 hold two of the outdated comments of [untraced-audit.md](untraced-audit.md) section 4.

| folder | files | lines | notes |
|---|---:|---:|---|
| `Rabbids/Puppet/` | 8 | 2,602 | `HumanPuppet` (600), `PuppetActions` (539, `-ffp-contract=off`), `SoftCol` (184, in `sharedLib`, flagged), `Steering` (1,279, unflagged) |
| `Rabbids/Player/PlayerController/` and `HumanPuppetThird/` | 5 | 1,953 | `PlayerController` (483), `PlayerControllerLook` (632, flagged), `PlayerControllerWeapon` (478), `HumanPuppetThirdIK` (360, flagged) |
| `Rabbids/Gameplay/Doors/` and `Hazards/` | 6 | 2,183 | `DoorBlocker` (1,103, flagged), `C4_Wall` (267), `Destructible` (813) |
| `Rabbids/Weapons/Projectiles/` | 4 | 904 | `Projectile_Base` (529), `Projectile_SentFromHand` (375) |
| `Rabbids/Effects/` | 2 | 358 | `SFX_ParticuleAutoDestroy` (flagged) |
| `Rabbids/Inspection/` | 10 | 1,773 | the tools' readers (not in the DLL): `Tools`, `ObjectInspection`, `DoorInspection`, `PlayerInspection`, `ZombieInspection`, `LootInspection`, `FlowInspection`, `InterfaceInspection`, `EffectInspection` |
| `Rabbids/TestSupport/` | 4 | 634 | the fixtures: `PlayerTestSupport`, `ZombieTestSupport`, `FlowTestSupport`, `InterfaceTestSupport` |

**No merge commit** (checked group by group against the granularity rule of [target-structure.md](target-structure.md) 16.1, where a family of small things becomes a few files only when the stems share a base class, a registration, an owner or a doc section, and a base class and its subclasses never share a file): `Projectile_SentFromHand` is a subclass of `Projectile_Throwing` (in `ProjectileKinds`) and 375 lines; `SoftCol` is a registered class of the `sharedLib` namespace; `C4_Wall` and `Destructible` are different registered classes with different bases; `PlayerController`, `PlayerControllerLook` and `PlayerControllerWeapon` are already one class split by concern; the inspectors and the fixtures are one file per concern of the `Tools` class by design (wave 3b). Each of the 39 files keeps its name; the batch is the readability rewrite alone.

**Status (4.10 rewritten, 2026-11-17)**: all 39 files are rewritten ([cleanup-plan.md](cleanup-plan.md) section 12, "4.10"): 10,407 lines became 11,303 (names, constants for every hex literal, one statement per line, real file comments; 392 rows in the register). No function was cut (`Steering::sight`, `PlayerController::lookInput` and `weaponControl`, `HumanPuppetThird::aimingIk` stay whole: a cut changed the compiled code or the file is built with `-ffp-contract=off` and calls header inline math). The two outdated comments of `Steering.h` (lines 57 and 96) are fixed, and the door blocker's stale "isn't mirrored" notes with them; the other two outdated comments of the audit's list (`Lights.mm`, `DRCManager.h`) are not in these files.


## The groups, wave 5: the engine (`LyN/`), `Gear/` and `Abi/`

Sittings of about 50 sources, by module: **5.1** MotionLibrary (190 sources into 59 files; batches of 47 + 46 + 48 + 49); **5.2** Motion, Physics, Dynamics, CollisionObject (62 sources into 31 files; batches of 34 + 28); **5.3** K3D, Camera, RenderParams, Particles (104 sources into 55 files; batches of 37 + 35 + 32); **5.4** FIRe (147 sources into 66 files; batches of 52 + 51 + 44); **5.5** Sound (98 sources into 52 files; batches of 52 + 46); **5.6** World, Objects, Script, Zones, Tables, Texts, Strings, Skeleton, Animation, EdgeAnimation (102 sources into 54 files; batches of 33 + 37 + 32); **5.7** Pilot, Navigation, NavigationModifier, NodeNetwork, Events, Actions (113 sources into 54 files; batches of 39 + 38 + 36); **5.8** Math, AiNative, CRuntime, BigFile, Bink, Input, Reflection, Resource, SaveGame, Time, UserManager, BootEnvironment, Gear, Abi (131 sources into 73 files; batches of 47 + 47 + 37). FIRe, MotionLibrary, Sound and K3D are cut by sub-folder.

### 5.1 MotionLibrary

190 source files become 59 files (2 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **5.1a** (47 sources: `Body`, `RigidBody`, `Math`, `MotWorld`, `Polytope`, `Broadphase`, ...); **5.1b** (46 sources: `CollideConvex`, `CollideMesh`, `CollideSphere`, `Narrowphase`, `Contacts`, `Gjk`); **5.1c** (48 sources: `Overlaps`, `JointSpherical`, `Constraint`, `JointRows`, `Sweeps`, `ContactQueries`, ...); **5.1d** (49 sources: `WorldQuery`, `Rays`, `ShapeMesh`, `MeshTree`, `Shapes`, `ConvexPolytope`, ...).

**Status (5.1a merged and rewritten, 2026-11-17)**: `Body`, `Math`, `RigidBody`, `MotWorld`, `Polytope`, `PolytopeContacts`, `CollideTriangle` and `CollideBox` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.1a"); every file of the module is built with `-ffp-contract=off`, so no group is mixed. `Polytope` is two files (the table's 953 lines were over the soft cap), `Body`, `Math` and `Polytope` went through a temporary name (the target differs from a source by case only). The rewrite (17 files, 4,129 to 5,042 lines) cut no function: the module is built with `-ffp-contract=off` and a cut changes the inlining of the helpers.

**Status (5.1b merged and rewritten, 2026-11-17)**: `CollideConvex`, `CollideMesh`, `CollideSphere`, `Narrowphase`, `Contacts` and `Gjk` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.1b"); all are built with `-ffp-contract=off`. `Narrowphase` and `Gjk` went through a temporary name (case-only targets); the old `gjk_simplex` source is in a nested namespace (`LyN::MotionLibrary::Gjk`), so `Gjk.cpp` switches namespace between parts. The rewrite (12 files, 2,717 to 3,014 lines) cut no function either. 5.1c and 5.1d are next.

**Status (5.1c merged, 2026-11-17)**: `Overlaps`, `JointSpherical`, `Constraint`, `JointRows`, `Sweeps`, `ContactQueries` and `ContactMeshQueries` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.1c"); all built with `-ffp-contract=off`, all in one namespace. `Constraint` went through a temporary name (the target differs from the old `constraint` source by case only); three headers put a type before its first user (`Sweeps.h`, `Overlaps.h`, `ContactQueries.h`). The rewrite (14 files, 3,506 to 4,043 lines) cut no function either.

**Status (5.1d merged, 2026-11-17)**: `QueryRecord`, `WorldQuery`, `Rays`, `ShapeMesh`, `MeshTree`, `Shapes`, `ConvexPolytope`, `Islands` and `Solver` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.1d"); all built with `-ffp-contract=off`, all in one namespace. `WorldQuery` is two headers: `QueryRecord.h` (the old `query_record` alone, which the shapes include) and `WorldQuery.h` (the old `world_query` and `query_filter`, which include the shapes); one header would have been a cycle. `Solver` went through a temporary name (case-only target); `ShapeMesh.h` and `Solver.h` put a type before its first user. The rewrite (15 files, 5,335 to 6,262 lines) cut no function.

Groups (the folder is the target's folder; a file that only moves is not listed):

`LyN/MotionLibrary/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Body` | 600 | `body` 428; `body_contacts` 88; `body_overlaps` 46; `material` 38 | hub: header included by 46 files |
| `RigidBody` | 688 | `Entity` 124; `RigidBody` 431; `Rotation` 133 |  |
| `Math` | 220 | `math` 79; `v4` 141 |  |
| `MotWorld` | 430 | `MotWorld` 284; `world` 114; `world_desc` 32 | pair split by name (the old `world` header / `MotWorld.cpp`) |

`LyN/MotionLibrary/Collision/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Polytope` | 421 | `polytope` 33; `polytope_sat` 186; `polygon_clip` 160; `box_polytope` 42 | split in two (953 lines was over the soft cap) |
| `PolytopeContacts` | 532 | `polytope_contacts` 253; `polytope_segment` 279 | the other half of the old `Polytope` |
| `CollideTriangle` | 691 | `closest_point_triangle` 46; `collide_triangle_box` 58; `collide_triangle_capsule` 333; `collide_triangle_hull` 207; `collide_triangle_sphere` 47 |  |
| `CollideBox` | 437 | `collide_box_box` 234; `collide_box_capsule` 166; `collide_box_hull` 37 |  |
| `CollideConvex` | 446 | `collide_capsule_capsule` 246; `collide_capsule_hull` 167; `collide_hull_hull` 33 |  |
| `CollideMesh` | 328 | `collide_mesh_box` 72; `collide_mesh_capsule` 65; `collide_mesh_hull` 73; `collide_mesh_sphere` 64; `mesh_patch_filter` 54 |  |
| `CollideSphere` | 318 | `collide_sphere_box` 101; `collide_sphere_capsule` 79; `collide_sphere_hull` 79; `collide_sphere_sphere` 59 |  |
| `Narrowphase` | 596 | `collision_dispatcher` 97; `narrowphase` 266; `narrowphase_overlaps` 183; `collision_filter` 25; `collision_pair` 25 |  |
| `Contacts` | 418 | `contact` 40; `contact_record` 183; `contact_reduction` 80; `manifold` 115 |  |
| `Gjk` | 798 | `gjk` 146; `gjk_box_segment` 60; `gjk_hull` 81; `gjk_sides` 123; `Mpr` 156; `gjk_simplex` 232 | pair split by name (the old `gjk` header / `Gjk.cpp`) |
| `Overlaps` | 674 | `overlap_mesh_box` 86; `overlap_mesh_sphere` 91; `overlap_record` 100; `overlap_tests` 243; `overlap_triangle_box` 119; `overlap_mesh_filter` 35 |  |

`LyN/MotionLibrary/Joints/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `JointSpherical` | 362 | `cone_limit` 188; `joint_spherical` 174 |  |
| `Constraint` | 278 | `constraint` 107; `JointHinge` 133; `joint_point_to_point` 38 |  |
| `JointRows` | 403 | `joint_ccd` 151; `joint_rows` 252 |  |

`LyN/MotionLibrary/Queries/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Sweeps` | 839 | `CcdPass` 180; `sweep_mesh` 168; `sweep_shapes` 91; `world_sweeps` 254; `conservative_advance` 108; `sweep_convex` 38 |  |
| `ContactQueries` | 721 | `box_descriptor` 79; `contact_box` 110; `contact_query` 232; `contact_round` 40; `contact_shapes` 260 |  |
| `ContactMeshQueries` | 409 | `contact_mesh` 174; `contact_polytope` 198; `mesh_candidates` 37 |  |
| `QueryRecord` | 92 | `query_record` 92 | split from the map's `WorldQuery` in 5.1d (the shapes include it) |
| `WorldQuery` | 440 | `world_query` 296; `query_filter` 46; `world_overlaps` 98 | the header includes the shapes |
| `Rays` | 698 | `ray_box` 150; `ray_capsule` 198; `ray_hull` 80; `ray_mesh` 160; `ray_near` 28; `ray_sphere` 66; `Rays` 16 | pair split by name (`Rays.h` / `Rays.cpp`) |

`LyN/MotionLibrary/Shapes/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ShapeMesh` | 314 | `mesh_data` 253; `shape_mesh` 61 |  |
| `MeshTree` | 715 | `mesh_tree` 430; `mesh_tree_walk` 219; `MeshTree` 66 | pair split by name (`MeshTree.h` / `MeshTree.cpp`) |
| `Shapes` | 432 | `ShapesShape` 65; `shape_box` 80; `shape_capsule` 84; `ShapeConvex` 130; `shape_sphere` 73 |  |

`LyN/MotionLibrary/Shapes/Convex/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ConvexPolytope` | 734 | `convex_polytope` 285; `face_planes` 56; `mass_properties` 133; `support_map` 235; `point_box` 25 |  |

`LyN/MotionLibrary/Solver/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Islands` | 787 | `island` 277; `island_manager` 510 |  |
| `Solver` | 1273 | `solver` 175; `solver_contacts` 449; `solver_rows` 649 | 1000 lines in one file |

### 5.2 Motion, Physics, Dynamics, CollisionObject

62 source files become 31 files (6 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **5.2a** (34 sources: `PhysicsBody`, `HitSurface`, `ContactReports`, `PhysicsEntity`, `PhysicsWorld`, `PhysicsZones`); **5.2b** (28 sources: `MtnEffector`, `File`, `MotionSetupModifier`, `MotionBody`, `Queries`, `Dyn`, ...).

**Status (5.2a merged, 2026-11-17)**: `PhysicsBody`, `HitSurface`, `ContactReports`, `PhysicsEntity`, `PhysicsWorld` and `PhysicsZones` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.2a"); `HitSurface` is built unflagged, the other five flagged (`ContactReports` mixed: the unflagged `sound_play` has no float operation, the asm compare is equal); the zone parts shared `objectOf` and `len2` (kept once). The rewrite (11 files, 4,001 to 4,450 lines) cut no function: every long routine mirrors one exe routine in a flagged file. 5.2b is next.

**Status (5.2b merged, 2026-11-17)**: `MtnEffector`, `Queries`, `DynamicsModifier` and `CollisionModifier` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.2b"); `MtnEffector` is flagged, `Queries` and `DynamicsModifier` unflagged, `CollisionModifier` mixed (the flagged `Gmat` has no float operation) and equal by assembly. `File`, `MotionSetupModifier`, `MotionBody`, `Dyn`, `COB` and `Reaper` only keep their names.
 The rewrite (20 files, 5,601 to 6,534 lines) cut no function either. 5.2 is done; 5.3 is next.

Groups (the folder is the target's folder; a file that only moves is not listed):

`LyN/Motion/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `PhysicsBody` | 1326 | `body_box_query` 155; `physics_body` 1123; `physics_body_ignore` 48 |  |
| `HitSurface` | 384 | `collision_group` 63; `game_materials` 75; `geometry` 94; `hit_surface` 152 |  |
| `ContactReports` | 337 | `contact_analysis` 163; `contact_report` 112; `sound_play` 42; `overlap_report` 20 |  |
| `PhysicsEntity` | 886 | `Extraction` 170; `Joint` 212; `physics_entity` 291; `physics_shape` 213 |  |
| `PhysicsWorld` | 543 | `physics` 126; `physics_world` 417 |  |
| `PhysicsZones` | 629 | `zone_door` 81; `zone_floating` 376; `zone_repulsive` 172 |  |

`LyN/Motion/MotionSetup/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `MtnEffector` | 380 | `effector` 171; `mtn_constraint` 209 |  |

`LyN/Physics/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Queries` | 913 | `CapsuleCast` 127; `Queries` 786 |  |

`LyN/Dynamics/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `DynamicsModifier` | 434 | `DynamicsModifier` 120; `DynamicsNatives` 314 |  |

`LyN/CollisionObject/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `CollisionModifier` | 255 | `Gmat` 125; `CollisionModifier` 130 |  |

### 5.3 K3D, Camera, RenderParams, Particles

104 source files become 55 files (8 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **5.3a** (37 sources: `Scene`, `Curve`, `EffectModifier`, `LensFlare`, `Lights`, `Textures`, ...); **5.3b** (35 sources: `Visibility`, `ShapeSpriteGen`, `SpritePack`, `MaterialAnimation`, `MaterialAnimationProjector`, `Occluder`, ...); **5.3c** (32 sources: `VisualModifier`, `Visual`, `View`, `CameraModifier`, `RenderParamsModifier`, `ParticleModifier`, ...).

**Status (5.3a merged, 2026-11-17)**: `Scene` (its header takes the `Assets` cache's `AssetCache`), `EffectModifier` (with `Trail`), `LensFlare`, `Textures` and `WorldVisuals` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.3a"); every file of the batch is built without `-ffp-contract=off`, so no group is mixed. **`Lights` is not merged with `LightModifier`**: the modifier's header includes `Scene.h` and `Objects/ObjectModifier.h`, which reach the occluder headers, and those include the light header; merged, the pair would be a cycle (an include graph over the contracted headers shows it as the only cycle the batch's merges make), so the two files keep their parts (`Lights`, `LightModifier`: renamed only, the CSV rows say so). `LensFlare` went through a temporary name (the target differs from the old `lensflare` source by case only); `Scene.h` puts `AssetCache` before its first user. `Curve`, `Material`, `ObjectVolume` and `RenderParamsManager` only keep their names. The rewrite (22 files, 6,319 to 7,659 lines) cut one function, `parseLight`; `buildScene` stays whole (the cut changed the compiled code).

**Status (5.3b merged, 2026-11-17)**: `ShapeSpriteGen`, `SpritePack`, `MaterialAnimation`, `MaterialAnimationProjector`, `Occluder` and `OccluderFile` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.3b"). **The `Occluder` / `OccluderSelect` groups of the table are regrouped**: the three occluder headers would include each other, so `Occluder` holds `occluder` and `occlusion_view`, `OccluderFile` holds `occluder_file` and `hull`, and `OccluderSelect` is the old `occluder_select` alone (renamed). `ShapeSpriteGen` and `SpritePack` are mixed groups (the flagged `shape_sprite_gen` and `sprite_pack` with unflagged neighbours that have no float operation): merged flagged, equal by assembly in every float instruction. `Visibility`, `VisibilityInspect` and `OccluderNarrow` only keep their names. The rewrite (18 files, 5,435 to 6,326 lines) cut no function (`SectorSystem::build`'s cut outlined functions and was undone).

**Status (5.3c merged, 2026-11-17)**: `VisualModifier`, `View`, `CameraModifier`, `ParticleModifier` and `ParticleDefinitions` are merged and `ParticleSystem` is split into `ParticleSystem`, `ParticleSimulation` and `ParticleGeometry` ([cleanup-plan.md](cleanup-plan.md) section 12, "5.3c"). **Two groups of the table are not merged**: `Visual` + `Skin` (`skin` is flagged, `visual` is not: merged, `buildFromGpu` and `cullDistance` lost their fused instructions; two files, renamed only) and `ParticleModifier` + `ParticleVolume` (an include cycle: `ParticleSystem.h` includes the volume and the modifier includes `ParticleSystem.h`; `ParticleVolume` stays its own file). `View` is mixed and merged flagged (no float operation in the unflagged parts). The split of `ParticleSystem` shares two inline routines in a private header, `ParticleSimulation.h`. `GeometricRay`, `RenderParamsModifier` only keep their names. The rewrite (25 files, 5,948 to 7,657 lines) cut no function. 5.3 is done; 5.4 is next.

Groups (the folder is the target's folder; a file that only moves is not listed):

`LyN/K3D/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Scene` | 1498 | `AssetCache` 61; `Scene` 1437 | 957 lines in one file |
| `EffectModifier` | 415 | `EffectModifier` 165; `Trail` 250 |  |
| `LensFlare` | 236 | `lensflare` 112; `lensflare_modifier` 124 |  |
| `Lights` | 869 | `light` 475; `light_modifier` 394 | not merged (5.3a): an include cycle; two files, `Lights` 475 and `LightModifier` 394 |
| `Textures` | 666 | `lightmap` 81; `texture` 194; `texture_projector` 252; `texture_projector_manager` 139 |  |
| `WorldVisuals` | 325 | `natives` 51; `render_list` 123; `world_visuals` 151 |  |

`LyN/K3D/GpuSprite/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ShapeSpriteGen` | 809 | `shape_sprite_gen` 422; `shape_sprite_gen_file` 171; `shape_sprite_gen_modifier` 216 |  |
| `SpritePack` | 339 | `sprite_pack` 202; `sprite_pack_manager` 137 |  |

`LyN/K3D/MaterialAnimation/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `MaterialAnimation` | 765 | `material_anim` 295; `material_anim_commands` 159; `material_anim_layer` 311 |  |
| `MaterialAnimationProjector` | 526 | `material_anim_natives` 247; `material_anim_projector` 279 |  |

`LyN/K3D/Occluder/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Occluder` | 910 | `hull` 223; `occluder` 568; `occluder_file` 119 | regrouped (5.3b, an include cycle): `Occluder` = `occluder` + `occlusion_view`, `OccluderFile` = `occluder_file` + `hull` |
| `OccluderSelect` | 631 | `occluder_select` 318; `occlusion_view` 313 | regrouped (5.3b): `occluder_select` alone; `occlusion_view` is in `Occluder` |

`LyN/K3D/Visual/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `VisualModifier` | 671 | `natives` 101; `visual_modifier` 483; `visual_modifier_mat_anim` 87 |  |
| `Visual` | 1086 | `skin` 136; `visual` 950 | not merged (5.3c, a flag split): `Visual` 950 and `Skin` 136 |

`LyN/Camera/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `View` | 444 | `display_interface` 91; `View` 275; `display_viewport` 78 |  |
| `CameraModifier` | 156 | `modifier` 60; `natives` 96 | hub: header included by 54 files |

`LyN/Particles/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ParticleModifier` | 664 | `ParticleModifier` 273; `ParticleNatives` 216; `ParticleVolume` 175 | `ParticleVolume` not merged (5.3c, an include cycle): `ParticleModifier` 489 and `ParticleVolume` 175 |
| `ParticleDefinitions` | 587 | `ParticleEmitterDefinition` 456; `ParticleSystemDefinition` 131 |  |
| `ParticleSystem` | 259 | `ParticleSystem` 259 | split into parts |
| `ParticleSimulation` |  |  | split into parts |
| `ParticleGeometry` |  |  | split into parts |

### 5.4 FIRe

147 source files become 66 files (10 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **5.4a** (52 sources: `FIRePlayer`, `Manager`, `Draw`, `TextLayout`, `Interface`, `TextLines`, ...); **5.4b** (51 sources: `Activation`, `Value`, `ActionScriptObject`, `StageObject`, `ActionScriptRuntime`, `NumberString`, ...); **5.4c** (44 sources: `MovieClipBuiltins`, `DisplayObject`, `MovieClip`, `Records`, `Shape`, `Mesh`, ...).

**Status (5.4a merged, 2026-11-17)**: `FIRePlayer`, `Manager`, `Draw`, `TextLayout`, `Interface`, `TextLines`, `Matrix`, `Movie`, `ActionNames` and `ActionQueue` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.4a"); no file of `LyN/FIRe` is built with `-ffp-contract=off`, so no group is mixed. `Manager` went through a temporary name (case-only target); `Matrix` was merged first as the hub. 52 sources became 20 files. The rewrite (20 files, 6,143 to 7,380 lines) cut no function (five giants were tried; each cut changed the compiled code) and changed no instruction (all 683 objects IDENTICAL).

**Status (5.4b merged, 2026-11-17)**: `Value`, `ActionScriptObject`, `StageObject`, `Tweens`, `Builtins`, `PrimitiveBuiltins`, `ObjectBuiltins`, `GlobalBuiltins` and `ArrayBuiltins` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.4b"). **One group of the table is not merged**: `Gc` + `ActionScriptRuntime` (an include cycle: `ActionScriptObject.h` includes `Gc.h` and the runtime's header includes `ActionScriptObject.h`; two files, renamed only). `Builtins` went through a temporary name (case-only target). 51 sources became 24 files. The rewrite (24 files, 6,450 to 7,637 lines) cut no function (four giants tried or judged; each cut changed the compiled code) and changed no instruction (all 665 objects IDENTICAL).

**Status (5.4c merged, 2026-11-17)**: `MovieClipBuiltins`, `DisplayObject`, `Records`, `Shape`, `Mesh` and `Fix16Math` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.4c"); no file of `LyN/FIRe` is built with `-ffp-contract=off`, and the include-graph check over all groups of the module finds no cycle (`targets in cycles: []`). `Mesh` went through a temporary name (case-only target). 32 sources became 12 files, and `MovieClip`, `Edge`, `Strip`, `Stroke`, `Sweep` and `ShapePaths` only keep their names. Every merged file is equal by assembly except two functions of `Records` whose reader calls are inlined (`parseEditText`, `parsePlaceObject`). The rewrite (24 files, 5,437 to 6,240 lines) cut no function (`installMovieClipClass`, the one giant, changes the whole unit when cut) and changed no instruction (all 638 objects IDENTICAL). 5.4 is done.

5.4a and 5.4b are done and their full regress is clean ([cleanup-plan.md](cleanup-plan.md) section 12, "5.4 (first part)"); 5.4c (44 sources: `MovieClipBuiltins`, `DisplayObject`, `MovieClip`, `Records`, `Shape`, `Mesh`, ...) is done too ("5.4c, the full regress").

Groups (the folder is the target's folder; a file that only moves is not listed):

`LyN/FIRe/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `FIRePlayer` | 630 | `DebugRun` 97; `FIRePlayer` 489; `ScriptHost` 44 |  |
| `Manager` | 527 | `DPSRegistry` 87; `localizer` 75; `manager` 278; `manager_file` 87 |  |
| `Draw` | 1003 | `Draw` 532; `GradientRamp` 273; `Tessellator` 198 |  |
| `TextLayout` | 665 | `Font` 188; `TextBreak` 123; `TextLayout` 354 |  |
| `Interface` | 646 | `Fscommand2` 150; `Interface` 406; `RenderDevice` 90 |  |
| `TextLines` | 798 | `HtmlText` 353; `TextLines` 445 |  |
| `Matrix` | 517 | `Matrix` 385; `ScaleRotation` 132 | hub: header included by 49 files |
| `Movie` | 584 | `Movie` 424; `MovieElement` 160 |  |

`LyN/FIRe/ActionScript/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ActionNames` | 453 | `ActionNames` 225; `Coverage` 228 |  |
| `ActionQueue` | 407 | `ActionQueue` 143; `Intervals` 90; `TimelineScripts` 174 |  |
| `Value` | 461 | `Arithmetic` 107; `Conversions` 138; `Operators` 155; `Value` 61 |  |
| `ActionScriptObject` | 829 | `ArrayObject` 96; `Function` 176; `ActionScriptObject` 342; `Scope` 115; `SuperObject` 100 |  |
| `StageObject` | 786 | `DisplayBounds` 101; `ExtendedEvents` 180; `StageObject` 505 |  |
| `ActionScriptRuntime` | 613 | `Gc` 123; `ActionScriptRuntime` 490 | not merged (5.4b): an include cycle; two files, `ActionScriptRuntime` 490 and `Gc` 123 |
| `Tweens` | 282 | `Ease` 93; `Tweens` 189 |  |

`LyN/FIRe/ActionScript/Builtins/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Builtins` | 348 | `as_broadcaster` 101; `builtins` 43; `color` 92; `fire_globals` 55; `sound` 22; `Builtins` 35 | pair split by name (`Builtins.h` / the old `builtins` source) |
| `PrimitiveBuiltins` | 308 | `boolean_class` 40; `number_class` 77; `string_class` 191 |  |
| `ObjectBuiltins` | 188 | `error` 36; `function_class` 52; `object_class` 100 |  |
| `GlobalBuiltins` | 270 | `global_functions` 164; `math` 106 |  |
| `MovieClipBuiltins` | 825 | `movie_clip` 353; `text_field` 268; `text_format` 145; `movie_clip_methods` 37; `text_field_properties` 22 |  |

`LyN/FIRe/DisplayList/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `DisplayObject` | 450 | `DisplayObject` 268; `TextField` 182 |  |

`LyN/FIRe/Swf/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Records` | 445 | `EditText` 91; `PlaceObject` 122; `Records` 232 |  |
| `Shape` | 547 | `MorphShape` 274; `Shape` 184; `SwfShape` 89 | pair split by name (the old `SwfShape` header and the `Shape` source) |

`LyN/FIRe/Tessellation/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Mesh` | 386 | `coverage` 93; `mesh` 65; `Segments` 228 |  |
| `Fix16Math` | 427 | `fix16` 96; `scale` 82; `trig` 249 |  |

### 5.5 Sound

98 source files become 52 files (8 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **5.5a** (52 sources: `SoundNatives`, `SnkKit`, `SnlModifier`, `SoundWorld`, `SlibAI`, `SLibStream`, ...); **5.5b** (46 sources: `ChainSource`, `PlayModes`, `Set`, `Wave`, `Smx`, `Propagation`, ...).

**Status (5.5a merged, 2026-11-17)**: `SnkKit`, `SnkKitModifier`, `SnlModifier`, `Positioning`, `Mix`, `AuxBus` and `Mixer` are merged and `Volume` renamed ([cleanup-plan.md](cleanup-plan.md) section 12, "5.5a"); the map changed in four places because of include cycles (the kit player and the sound system; `volume` and `Set`) and one rename (`Positioning`). The rewrite (29 files, 6,326 to 7,466 lines) cut no function. 5.5b is next. The tables below are the groups as merged.

**Status (5.5b merged, 2026-11-17)**: `ChainSource`, `Set`, `Wave`, `Propagation`, `Micro`, `SLibSystem` (header), `SLibSystemProbes`, `BindShape` and `Field` are merged and the old `system` source is split into five files ([cleanup-plan.md](cleanup-plan.md) section 12, "5.5b"); three groups of the map changed (`PropagationWorld.h`, `FieldRuntime.h` and `BindGeometry` stay apart: a header that would make `SLibSystem.h` heavy, an include cycle and a second namespace) and the `system` source has five parts, not four. The rewrite (33 files, 10,082 to 12,301 lines) cut no function either. 5.5 is done; 5.6 is next.

Groups (the folder is the target's folder; a file that only moves is not listed):

`LyN/Sound/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `SnkKit` | 389 | `kit` 243; `kit_localizer` 91 | flagged by `kit_localizer`; the asm compare of the merge is equal (the localizer's float sum only) |
| `SnkKitModifier` | 253 | `kit_player` 72; `kit_modifier` 95; `SnkInterface` 45 | the kit player needs the sound system, which needs `SnkKit` (a cycle if all five were one header) |
| `SnlModifier` | 822 | `Link` 153; `SnlModifier` 621; `SnlInterface` 48 |  |

`LyN/Sound/SLib/Mixer/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Volume` | 246 | `volume` 38; `GainTables` 208 | a rename of two files (the leaf the sets and the other mixer files include; not merged with `attenuation` and `pan`, which include `Set`: a cycle) |
| `Positioning` | 313 | `attenuation` 113; `pan` 200 | where a source is heard: the 3D insert's distance gain and the pan |
| `AuxBus` | 529 | `AuxBus` 335; `Echo` 77; `Reverb` 117 |  |
| `Mix` | 429 | `mix_files` 131; `mix_ducking` 34; `mix_group_inserts` 69; `mix_param_volume` 137; `Category` 58 | the scene-mix tables and the category tree |
| `SLibMixer` | 544 | `SLibMixer` 544 |  |
| `Mixer` | 281 | `commands` 56; `kernel` 92; `stats` 133 |  |

`LyN/Sound/SLib/Resources/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ChainSource` | 264 | `ChainSource` 178; `SignalTracks` 86 |  |
| `PlayModes` | 602 | `PlayModes` 602 |  |
| `Set` | 728 | `RandomDraws` 156; `Set` 572 |  |
| `Wave` | 320 | `Smp` 173; `Wave` 147 |  |
| `Smx` | 501 | `Smx` 501 |  |

`LyN/Sound/SLib/System/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Propagation` | 878 | `PropagationWorld` 74; `Propagation` 685; `SystemPropagation` 119 | the three sources; `PropagationWorld.h` stays its own header (it names the physics and navigation worlds; `SLibSystem.h` includes `Propagation.h` and must not pull those in) |
| `Micro` | 314 | `MicAngle` 160; `MicroConfig` 122; `SystemMicro` 32 | flagged by `MicAngle`; equal by assembly |
| `SLibSystem` | 678 | `modifier_owner` 17; `system` 661 | the header: the class `System` and the switch owner of a modifier |
| `SLibSystem.cpp` and four parts | 834 + 347 + 244 + 402 + 759 | `system` 2,486 | split by what the member functions do, five files instead of the four of the map: the old second half (1,100 lines) is `SLibSystemUsers` (the inserts) and `SLibSystemUpdate` (snapshots, per frame) |
| `SLibSystemProbes` | 325 | `SystemKeyedProbes` 254; `SystemObjects` 71 |  |
| `SystemState` | 214 | `SystemState` 214 |  |

`LyN/Sound/Snf/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `BindGeometry` | 351 | `BindGeometry` 351 | stays alone: its code is in `LyN::Sound::Bindgeo`, the other bind files are in `LyN::Sound` (the census scopes a file by its first namespace) |
| `BindShape` | 342 | `BindShape` 216; `AreaRay` 126 | both flagged |
| `Field` | 700 | `Field` 341; `GlobalSnf` 143; `SnfInterface` 86 | `FieldRuntime.h` (130) stays its own header: it includes `SoundWorld.h`, which includes `Field.h` (a cycle) |

### 5.6 World, Objects, Script, Zones, Tables, Texts, Strings, Skeleton, Animation, EdgeAnimation

102 source files become 54 files (6 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **5.6a** (33 sources: `WorldGroup`, `WorldNatives`, `ObjectLists`, `Objects`, `ObjectsLevel`, `ObjectsRegistry`, ...); **5.6b** (37 sources: `Registry`, `Evaluator`, `Format`, `ScriptModifier`, `ScriptRuntime`, `ZoneModifier`, ...); **5.6c** (32 sources: `DialogSDK`, `StringSystem`, `Layout`, `SkeletonModifier`, `Skeleton`, `AnimationModifier`, ...).

**Status (5.6a merged and rewritten, 2026-11-17)**: `WorldGroup`, `WorldNatives`, `ObjectLists`, `World`, `Object` and `ObjectModifier` are merged and the `Objects` source is split into `Objects`, `ObjectsLevel`, `ObjectsRegistry`, `ObjectsModifiers` and `ObjectsPass` ([cleanup-plan.md](cleanup-plan.md) section 12, "5.6a"); the private `ObjectsModifierId.h` is new (the one helper two parts share). One map change from the include-graph check is for 5.6b: `Program` goes into `ScriptRuntime`, not `ScriptModifier` (the tables below show the groups as merged where a status line says so).

**Status (5.6b merged and rewritten, 2026-11-17)**: `Registry`, `ScriptModifier`, `ScriptRuntime`, `ZoneModifier`, `Zone` and `TableModifier` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.6b"); `Program` is in `ScriptRuntime` (the include cycle) and `Zone` is split by its flag into `Zone` and `ZonePoint`.

**Status (5.6c merged and rewritten, 2026-11-17)**: `DialogSDK`, `StringSystem`, `Skeleton`, `EdgeAnimation` and `AnimationTrackList` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.6c"); no map change, two mixed groups (`EdgeAnimation`, `AnimationTrackList`) merged flagged and equal by assembly.

Groups (the folder is the target's folder; a file that only moves is not listed):

`LyN/World/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `WorldGroup` | 462 | `WorldGroup` 296; `Loading` 166 |  |
| `WorldNatives` | 364 | `WorldNatives` 190; `QueryFilters` 174 |  |
| `ObjectLists` | 593 | `ObjectLists` 259; `ObjectsCheck` 334 |  |
| `Objects` | 585 | `Objects` 585 | split into parts |
| `ObjectsLevel` |  |  | split into parts |
| `ObjectsRegistry` |  |  | split into parts |
| `ObjectsModifiers` |  |  | split into parts |
| `ObjectsPass` |  |  | split into parts |
| `World` | 784 | `Sector` 139; `World` 552; `WorldCallbacks` 93 |  |

`LyN/Objects/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `GameObject` | 834 | `GameObject` 834 | hub: header included by 72 files |
| `Object` | 480 | `group` 60; `modifier` 279; `Object` 141 | hub: header included by 54 files |
| `ObjectModifier` | 333 | `modifier` 279; `modifier_header` 54 | hub: header included by 54 files |

`LyN/Script/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Registry` | 588 | `Environment` 249; `ScriptNatives` 244; `Registry` 95 |  |
| `ScriptModifier` | 128 | `modifier` 99; `world_reinit` 29 | hub: header included by 54 files |
| `ScriptRuntime` | 687 | `RuleStates` 130; `ScriptRuntime` 362; `Program` 195 | `Program` moved here in 5.6 (an include cycle with `ScriptModifier`) |

`LyN/Zones/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ZoneModifier` | 561 | `ZoneModifier` 400; `ZoneNatives` 161 |  |
| `Zone` | 346 | `ZoneWorld` 156; `zone` 129; `Zone` 61 | pair split by name (the header `Zone.h` and the old `zone` source); `zone_point` 107 is `ZonePoint` (flagged, a file of its own) |

`LyN/Tables/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `TableModifier` | 757 | `group` 53; `TableModifier` 514; `TableNatives` 114; `shape` 76 |  |

`LyN/Texts/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `DialogSDK` | 520 | `DialogSDK` 243; `TextModifier` 59; `DialogTexts` 218 |  |

`LyN/Strings/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `StringSystem` | 517 | `FontData` 95; `StringNatives` 183; `StringSystem` 239 |  |

`LyN/Skeleton/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Skeleton` | 355 | `SkeletonNatives` 217; `Skeleton` 138 |  |

`LyN/EdgeAnimation/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `EdgeAnimation` | 534 | `EdgeAnimation` 369; `EdgeSkeleton` 82; `Quaternion` 83 |  |
| `AnimationTrackList` | 443 | `Blend` 315; `AnimationTrackList` 55; `signal` 32; `track_list` 41 | pair split by name (the old `signal` header and `AnimationTrackList.cpp`) |

### 5.7 Pilot, Navigation, NavigationModifier, NodeNetwork, Events, Actions

113 source files become 54 files (10 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **5.7a** (39 sources: `NavMeshManager`, `AstarWithFanning`, `EdgeLinkBuilder`, `Geometry`, `NavLinks`, `NavMesh`, ...); **5.7b** (38 sources: `NavModifier`, `NodeNetwork`, `EventModifier`, `TrackList`, `Transport`, `Track`, ...); **5.7c** (36 sources: `CinematicTracks`, `Snapshot`, `Action`, `ActionSignals`, `ActionModifier`, `ActionNatives`, ...).

**Status (5.7a merged, 2026-11-17)**: `NavMeshManager`, `AstarWithFanning`, `EdgeLinkBuilder`, `Geometry`, `NavLinks`, `NavMesh`, `Pathfinder` (sources), `PathRequest` and `Implementation` are merged, `NavMeshFrame` and `Pathfinder.h` renamed ([cleanup-plan.md](cleanup-plan.md) section 12, "5.7a"); the map changed in three places because of include cycles and one flag (the leaf pair `PathRequest`, `NodeItem` into `Tree` for 5.7c, `NavMeshFrame` unflagged). The tables below are the groups as merged.

**Status (5.7b merged, 2026-11-17)**: `NavModifier` (five sources: `nmob_modifier` is the fifth; the hub header), `NodeNetwork` (the other hub header), `EventModifier` and `Track` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.7b"); no map change was needed, all four groups are unflagged and acyclic.

**Status (5.7 done, 2026-11-17)**: the three batches are merged and rewritten (56 files, 11,861 to 14,051 lines; [cleanup-plan.md](cleanup-plan.md) section 12, "5.7, totals"); 5.8 is next.

**Status (5.7c merged, 2026-11-17)**: `CinematicTracks`, `Action`, `ActionSignals`, `NodeBlend` and `Tree` (with `NodeItem`, instead of `Node`) are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.7c"); `Action` and `ActionSignals` are mixed by flag and equal by assembly.

Groups (the folder is the target's folder; a file that only moves is not listed):

`LyN/Pilot/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `NavMeshManager` | 375 | `ActorManager` 73; `NavMeshManager` 302 |  |
| `AstarWithFanning` | 956 | `AstarNodeHashMap` 130; `AstarOpenList` 154; `AstarWithFanning` 672 |  |
| `EdgeLinkBuilder` | 624 | `EdgeLinkBuilder` 347; `EdgeLinkGeometry` 277 |  |
| `Geometry` | 429 | `Geometry` 362; `Vec4` 67 |  |
| `NavLinks` | 430 | `global_nav_links_manager` 176; `nav_link_builder` 101; `nav_link_id` 111; `nav_index` 42 |  |
| `NavMesh` | 709 | `nav_mesh` 185; `NavMeshLocate` 295; `nav_mesh_query` 74; `NavMesh` 155 | pair split by name (`NavMesh.h` / `NavMesh.cpp`); `nav_mesh_frame` (56) became `NavMeshFrame` and stays its own unflagged file: its `Gear::Mat4` products are fused and the rest of the group is built with `-ffp-contract=off` (5.7a) |
| `Pathfinder` | 447 | `Pathfinder` 92; `PathfinderCorners` 355; the header `pathfinder` (52) only gets its PascalCase name | 5.7a: the leaf pair `path_cost_filter` and `path_request` left the group (the A* header includes them, the pathfinder header includes the A*: a cycle) |
| `PathRequest` | 75 | `path_cost_filter` 25; `path_request` 50 | headers only (5.7a: the leaf types of a search) |

`LyN/Navigation/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Implementation` | 323 | `EditorImplementation` 123; `Implementation` 200 |  |

`LyN/NavigationModifier/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `NavModifier` | 577 | `NavModifier` 181; `NavFile` 124; `nmob` 47; `delayed_placement` 66; `modifier` 159 | hub: header included by 54 files |

`LyN/NodeNetwork/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `NodeNetwork` | 154 | `modifier` 105; `natives` 49 | hub: header included by 54 files |

`LyN/Events/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `EventModifier` | 373 | `EventModifier` 313; `EventNatives` 60 |  |

`LyN/Events/Tracks/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Track` | 570 | `action` 51; `parameter` 68; `script` 82; `sound` 114; `Track` 97; `trigger` 80; `video` 78 |  |
| `CinematicTracks` | 623 | `CameraOrder` 162; `CinematicTrack` 209; `Transform` 252 |  |

`LyN/Actions/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Action` | 457 | `Action` 240; `ActionKit` 113; `MagicBox` 104 |  |
| `ActionSignals` | 207 | `CurSignals` 135; `SignalSounds` 72 |  |

`LyN/Actions/Tree/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Tree` | 360 | `Tree` 201; `NodeItem` 159 | (5.7c: the item node holds a `Tree`, so the old `NodeItem` header includes `Tree.h`, which includes `Node.h`: one header with `Node` would be a cycle; `Node` stays alone) |
| `NodeBlend` | 487 | `NodeBlend` 209; `NodeMix` 278 |  |

### 5.8 Math, AiNative, CRuntime, BigFile, Bink, Input, Reflection, Resource, SaveGame, Time, UserManager, BootEnvironment, Gear, Abi

131 source files become 73 files (24 are one-class files that only move or rename).

Batches (about 50 sources each, cut between groups): **5.8a** (47 sources: `Float`, `Matrices`, `MathNatives`, `Vectors`, `Wml`, `Engine`, ...); **5.8b** (47 sources: `Msvcr110`, `Archive`, `ChunkCache`, `Lzo`, `Binkw32`, `Ffmpeg`, ...); **5.8c** (37 sources: `Perf`, `DebugSwitches`, `Log`, `Random`, `Math`, `AiEngineInterface`, ...).

**Status (5.8a merged, 2026-11-17)**: `Float`, `Matrices`, `Vectors` (`LyN/Math`) and `UniverseConfig`, `LibraryLoading`, `Engine`, `AiNativeModifier` (`LyN/AiNative`) are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.8a"); `Float` went through a temporary name (a case-only target); `Matrices` and `Vectors` are mixed by flag and equal by assembly (the scalar quaternions sit under a `contract(on)` pragma at the end of `Matrices`). The include-graph check over all of 5.8 found two cycles before anything was merged, both fixed in the map (`AiModel` stays its own header, the Bink stream goes into `Binkw32`: see 5.8b and 5.8c).

**Status (5.8b merged, 2026-11-17)**: `Msvcr110`, `Archive` (the hub header), `Binkw32` (with the stream: **not** `BinkPlayer`, which would have made a cycle), `Input`, `IdentifiableServices`, `SaveImplementation` and `BootEnvironment` are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.8b"); `Msvcr110` went through a temporary name (a case-only target). The tables below name the groups as the worklist first had them: `BinkPlayer` and `Binkw32` are `Binkw32` (stream part) and `BinkPlayer` (player only).

**Status (5.8c merged, 2026-11-17)**: `Types`, `Log`, `Random` (`Gear`) and `Reflection` and `SoundInterfaces` (`Abi`) are merged ([cleanup-plan.md](cleanup-plan.md) section 12, "5.8c"); **`AiModel` is not merged into `AiEngineInterface`** (an include cycle through `Reflection.h`: it stays its own header). The whole-project fingerprint after the hub merges is IDENTICAL for every object but `Log.cpp`.

**Status (5.8 done, 2026-11-17)**: the three batches are merged and rewritten (78 files; [cleanup-plan.md](cleanup-plan.md) section 12, "5.8, totals"); wave 5 is complete. The tables below are the groups as the worklist first had them (`AiModel` and `BinkPlayer` are not merged as listed: see the statuses above).

Groups (the folder is the target's folder; a file that only moves is not listed):

`LyN/Math/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Float` | 310 | `float` 77; `float_curve` 30; `float_math` 29; `RandomSeed` 124; `Sse` 50 |  |
| `Matrices` | 528 | `matrix` 268; `matrix_interp` 143; `quaternion` 117 |  |
| `Vectors` | 469 | `Trmatrix` 235; `vec_angle` 81; `vec_math` 153 |  |

`LyN/AiNative/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Engine` | 248 | `ClassRegistrator` 106; `Engine` 142 |  |
| `UniverseConfig` | 278 | `config` 62; `curves` 52; `reflection_files` 94; `universe` 70 |  |
| `LibraryLoading` | 461 | `function_table` 356; `interface_registry` 32; `library` 73 |  |
| `AiNativeModifier` | 283 | `Instance` 77; `AiNativeModifier` 206 |  |

`LyN/CRuntime/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Msvcr110` | 386 | `msvcr110` 15; `Libm` 231; `Qsort` 140 |  |

`LyN/BigFile/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Archive` | 421 | `Archive` 320; `OpenFiles` 101 | hub: header included by 72 files |

`LyN/Bink/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `BinkPlayer` | 425 | `BinkPlayer` 112; `BinkStream` 313 |  |

`LyN/Input/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Input` | 451 | `Input` 142; `LastDevice` 89; `Pad` 220 |  |

`LyN/Reflection/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `IdentifiableServices` | 389 | `IdentifiableServices` 263; `NodeStream` 126 |  |

`LyN/Resource/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `ResourceContainer` | 138 | `ResourceContainer` 138 | hub: header included by 71 files |

`LyN/SaveGame/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `SaveImplementation` | 319 | `files` 102; `jobs` 152; `SaveImplementation` 65 | pair split by name (`SaveImplementation.h` / the old `files` source) |

`LyN/BootEnvironment/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `BootEnvironment` | 160 | `boot_sequence` 122; `implementation` 38 |  |

`Gear/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Types` | 150 | `Bytes` 20; `InlineVec` 74; `ThreadQos` 26; `Types` 30 | hub: header included by 201 files |
| `Perf` | 120 | `Perf` 120 |  |

`Gear/Logging/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Log` | 192 | `Fatal` 67; `Log` 86; `NanTrace` 39 | hub: header included by 157 files |

`Gear/Math/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Random` | 135 | `CrtRand` 27; `Random` 108 | hub: header included by 68 files |
| `Math` | 169 | `Math` 169 | hub: header included by 163 files |

`Abi/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `AiEngineInterface` | 184 | `AiEngineInterface` 136; `AiModel` 48 | hub: header included by 94 files |
| `Handles` | 122 | `Handles` 122 | hub: header included by 103 files |
| `Reflection` | 199 | `Reflection` 126; `ReflectionIdentifiable` 41; `ReflectionValue` 32 | hub: header included by 148 files |
| `SoundInterfaces` | 203 | `SLibAi` 98; `SnfInterface` 48; `SnkInterface` 24; `SnlInterface` 33 |  |


## The groups, wave 6: the host (`Host/`)

The host's own merges, for completeness; its splits (`PlayerTool`, `Viewer`, `Sound`, `RendererImpl`) are rows of the CSV and wave 6's.


163 source files become 89 files (20 are one-class files that only move or rename).

**Status (6a done, 2026-11-17)**: the host's non-tool folders (`App`, `DebugFeatures`, `Overlay`, `Platform`, `Render` with `Render/Metal`) are merged, moved to the per-OS layout and rewritten ([cleanup-plan.md](cleanup-plan.md) section 12, "Wave 6"; [wave6-platform-layout.md](wave6-platform-layout.md)). Differences from the tables below: the three cmake scripts, `BuildInfo`, `DebugCollision`, `DataFolder`, `MouseLog` and `GpuProfiler` are not merged (each is its own concept or a `cmake -P` script); `FramePool`, the bundle lookup and `bench_stats` went to the platform (`Platform.h`, `Platform/MacOS/`); `StatusOverlay` is one portable file; `RendererImpl.h` is split into `GpuTypes.h`, `Materials.h`, `DrawItem.h` and seven per-pass headers; `Viewer.cpp` (2,667 lines) and `Renderer.mm` (2,024) are documented giants (their long functions changed the compiled code when cut). `Host/Tools` (6.0c, 6.0d) is wave 6b.

Batches (about 50 sources each, cut between groups): **6.0a** (43 sources: the app's plist, `App`, `Bench`, `Main`, `Viewer`, `DebugFeatures`, ...); **6.0b** (44 sources: `AmbientOcclusionBloom`, `BenchSupport`, `Debug`, `Device`, `PostEffects`, `UserInterface`, ...); **6.0c** (43 sources: `Scr`, `Dump`, `GeometryChecks`, `WorldChecks`, `Fire`, `FireChecks`, ...); **6.0d** (33 sources: `MotionCcd`, `MotionChecks`, `MotionPairChecks`, `Physics`, `Checks`, `InputScript`, ...).

Groups (the folder is the target's folder; a file that only moves is not listed):

`Host/App/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `App` | 139 | `app_icon` 18; `clone_data` 35; `zombi_app` 86 |  |
| `Bench` | 697 | `bench_run` 265; `bench_stats` 432 |  |
| `Main` | 345 | `bundle` 47; `data_folder` 136; `Main` 73; `MouseLog` 89 | pair split by name (`MouseLog.h` / `Main.cpp`) |
| `Viewer` | 6 | `Viewer` 6 | documented giant |

`Host/DebugFeatures/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `DebugFeatures` | 131 | `DebugFeatures` 122; `debugfeatures` 9 |  |

`Host/Overlay/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `StatusOverlay` | 338 | `build_info` 26; `BuildInfo` 25; `StatusOverlay` 287 |  |

`Host/Platform/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Platform` | 202 | `App` 78; `Audio` 111; `FolderDialog` 13 |  |

`Host/Platform/Sdl/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `App` | 455 | `App` 419; `FolderDialog` 36 |  |
| `SdlInput` | 444 | `Gamepad` 183; `Keyboard` 148; `MouseDiag` 113 |  |

`Host/Render/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Renderer` | 464 | `DebugCollision` 130; `FramePool` 13; `Renderer` 321 |  |

`Host/Render/Metal/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `AmbientOcclusionBloom` | 264 | `ambient_occlusion` 168; `ldr_bloom` 96 |  |
| `Debug` | 826 | `Debug` 624; `GpuProfiler` 202 |  |
| `Device` | 950 | `device` 733; `encoder_state` 145; `Device` 72 | pair split by name (the header and the source) |
| `UserInterface` | 828 | `fire` 505; `str` 87; `video` 124; `UserInterface` 112 | pair split by name (the header and the source) |
| `FrameBuffers` | 327 | `FrameBuffers` 55; `frame_buffers` 122; `frame_pool` 13; `gbuffer` 137 | pair split by name (the header and the source) |
| `Particles` | 545 | `gpu_sprites` 232; `particles` 173; `trails` 140 |  |
| `PostProcessing` | 506 | `post_process_mask` 159; `postprocess` 347 |  |
| `Projectors` | 436 | `projector_material` 146; `texture_projection` 290 |  |
| `Renderer` | 1800 | `Renderer` 1800 | documented giant |
| `RendererImpl` |  |  | documented giant |
| `Resources` | 947 | `resource_sweep` 134; `resources` 813 | 947 lines in one file |
| `Shadows` | 813 | `shadows` 420; `sun` 393 |  |

`Host/Tools/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Bink` | 985 | `Bink` 985 |  |
| `Nav` | 666 | `Nav` 377; `nav_edge_check` 167; `nav_nmob_check` 54; `navigation_listing` 68 |  |
| `Scene` | 749 | `Scene` 749 |  |
| `Scr` | 1303 | `Scr` 1303 | documented giant |

`Host/Tools/Dump/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `GeometryChecks` | 855 | `edge_weights_check` 245; `occluder_check` 297; `particle_follow_check` 64; `particle_volume_check` 114; `render_sort_check` 61; `view_pointer_check` 74 |  |
| `WorldChecks` | 402 | `item_spans_check` 94; `save_stream_check` 127; `str_timed_check` 100; `world_natives_check` 81 |  |

`Host/Tools/Fire/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `FireChecks` | 771 | `fire_matrix` 189; `fire_number` 181; `fire_ramp` 137; `fire_tess` 264 |  |

`Host/Tools/Physics/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Censuses` | 593 | `cob_census` 97; `gmat_census` 143; `motion_census` 232; `motion_ignore_census` 121 |  |
| `RayChecks` | 388 | `geo_ray_check` 184; `reaper_check` 204 |  |
| `MotionChecks` | 726 | `motion_chain` 279; `motion_drop` 141; `motion_overlap` 306 |  |
| `MotionPairChecks` | 743 | `motion_ignore` 159; `motion_mesh` 292; `motion_pairs` 226; `motion_tribox` 66 |  |

`Host/Tools/Play/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Checks` | 298 | `aim_snap_check` 192; `kit_triggers` 106 |  |
| `PlayerTool` | 7 | `PlayerTool` 7 | documented giant |
| `PlayerSession` | 2164 | `PlayerSession` 2164 | documented giant |

`Host/Tools/Sound/`

| target | lines | sources (lines) | notes |
|---|---|---|---|
| `Sound` |  |  | documented giant |

**Status of 6.0c and 6.0d (wave 6b, 2026-11-17):** done: the 76 sources of the two batches are merged and rewritten, with these differences from the tables above: `navigation_listing` is `Play/NavigationListing` (a part of the play library, not of the Nav tool), the Nav group is `NavChecks` only, `Sound` and `Scr` and `PlayerSession` are split by command or topic (`Sound`: six files, `Scr`: two, `PlayerSession`: three and `PlayerSessionFiles.h`), `PlayerTool` is the entry plus `HeadlessOptions`, `HeadlessRun` and twelve command files. The record is cleanup-plan.md, wave 6b.

## Reproducing

```
python3 tools/cleanup_target_map.py lint
python3 tools/cleanup_target_map.py report
python3 tools/cleanup_target_map.py moves relocate
```

The tables of the sections above were made from the CSV and the tree with a throw-away script (the group's sources in merge order with their lines, the include fan-in of each source header, the pairs split by name); the CSV is the record, so when it changes the tables are re-made the same way. The counts of "names that are still ugly" are the scan described there.
