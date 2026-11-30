# Marker sweep, 2026-11-24

One list of every place where this project says, in its own words, that a piece of the original game is **not mirrored, not traced, not implemented, not decoded, left open or still to be checked**, and where that gap could change what a player sees, hears or does. Written 2026-11-24 on the tree at commit `f1da1369e`. Read and grep only: nothing was built or run, and no code was changed. It is a refresh of the older [../marker-sweep.md](../marker-sweep.md) (2026-11-13) and [../open-traces.md](../open-traces.md) (2026-11-11), which it cites row by row instead of copying, and it adds what happened since: the untraced-items audit of 2026-11-16 ([untraced-audit.md](untraced-audit.md)), the render-order and monitor work of 2026-11-23 and 2026-11-24, and the live reports in [../roadmap.md](../roadmap.md).

## 1. Summary

**Counts.** Bucket A (the exe, the DLL or the data can answer it, and it can be built now): **38 items** that group 171 open-trace rows, plus 16 quick censuses that may turn a B row into an A item. Bucket B (provably not reachable with the shipped data or code): **17 proof groups** that hold 354 open-trace rows. Bucket C (needs a retail check by the user): **111 checks**, of which **26 are rated LOW, 69 MEDIUM and 16 HIGH** on how sure we already are that our behaviour matches retail. Bucket D (a duplicate or already done): 23 rows of the tracking tables that are done but still listed, plus the fixes since 2026-11-16 and the old tracker's stale counts (section 6).

**Recommended order.** (1) Bucket C, LOW only: one sitting of 26 checks. The six marked "do these first" answer the most rows (the walking speed, the green glow, the minimap screenshot, the lockpick, the lamp glow). The MEDIUM and HIGH checks need no sitting: our side is traced, and they can be closed by reading the evidence. (2) Bucket A, in the order of section 3: first the items a player can see or hear (M001 to M006), then the render and sound constants, then the large structural items last (the world chain, the object pass, streaming, the k-d tree), each of which needs a full regress round on its own. (3) Bucket B is bookkeeping, not work: mark each group "not reachable" in its spec with the census as the reason, so nobody raises it again; the 16 censuses at the end of section 3 come first, because a hit moves a B row to A. (4) Bucket D is deletions: remove the done rows from the A tables and fix the tracker's counts.

**What changed against the 2026-11-13 sweep.** The tracking tables were last worked on 2026-11-16, so the A, B and C rows are as they were then, except: OT-0116 and OT-0153 (the exe's draw order for ties) were built on 2026-11-23 but left switched off; the Safe House monitor flip that was the reason for leaving it off was fixed on 2026-11-24 by another cause (D); and three A items and three retail checks have no OT row (the Nightmare arms' trigger, the SelfIllum pass, the exe options; the decals, the arms and the subtitles) - they are marked "no OT row" and should get one when worked.

## 2. How to read this

- **IDs.** `M001` upward, one per item, in the order of the sections. An item groups the rows of the tracking tables that name the same piece; where two rows are one item both numbers are listed.
- **Locations.** "OT-0178 (a-sound-misc.md:57)" means the row OT-0178 in `docs/open-traces/a-sound-misc.md` at line 57; the row names the original address and the doc line it came from. A path with a line number is a real line of the tree at the commit above; the quoted words are on that line.
- **Size.** S is about an agent-hour, M a few hours, L a day or more (the open traces' scale).
- **Words you may not know** (the full list is in [../glossary.md](../glossary.md)): *the exe* is `ZOMBI.exe`, the original engine; *the DLL* is `Rabbids.win32.f.dll`, the original game code; `[I]` marks a detail we inferred; *a trace* is reading the original's code to find what it does; *a census* is counting how often the shipped data uses something; *regress* is `tools/regress.sh`, the comparison of our renders and checks against stored baselines; `T###` and `known-bugs #N` are rows of [../deviations.md](../deviations.md) and [../known-bugs.md](../known-bugs.md).
- **What was left out on purpose:** `[I]` details that change nothing observable (the last bits of a maths library, log wording, debug text), constants named by use, and the permanent platform adaptations (macOS in place of Windows, Metal for Direct3D, the audio engine): those are rows of the permanent table in [../deviations.md](../deviations.md) and `docs/open-traces/e.md` (109 rows, not repeated here).

## 3. Bucket A: traceable and buildable now

Ordered by what a player can notice first, then by size. For every item the exe, the DLL or the data answers the question; "start from" names the function or file. Every A item is worked as in [../roadmap.md](../roadmap.md) "How to work": trace, transcribe, cite the address at the code, retire the deviation row, run `tools/regress.sh` sized to the change.

| ID | Item | Effect on the game | Size |
|---|---|---|---|
| M001 | Make the exe's draw order for equal-distance items the default | Which of two overlapping transparent things (smoke and fire, an overlay and a video) is drawn on top when ... | S |
| M002 | The Nursery fall cinematic shows none of its planks and plaster pieces | A visible cinematic prop set is missing in the Nursery's floor fall. | M |
| M003 | The sound zones' fade of global sound parameter 0 | Audible: ambience and music level inside and outside those zones. The row says the number of shipped ID-5 ... | M |
| M004 | The crosshair frames for a hostile target | Visible on the HUD: the crosshair does not change when it is on an enemy. | S |
| M005 | The virucide extraction's ray from inside a body, and its approach | Reachable: every skeleton extraction period asks for it; a hit from inside a body is missed. | M |
| M006 | What makes the exe rebuild the first-person arms' lighting at a cinematic's start | Visible: the arms' brightness in the shaft (matches the user's retail observation), and possibly in any other ... | M |
| M007 | The object pass, deletion queue and first-load order against the exe's | Callbacks of destroyed objects land one frame early; OT-0044 is audible (the Safe House hanging zombie's booh ... | L |
| M008 | The sun's shadow cascades: hull planes, the quarter-size mask pass, candidate order | Visible at shadow edges and at the cascades' borders; one frame of mask artefact after a handover. | M |
| M009 | Culling by the exe's volumes: skinned draws, the view far test, item distances | Visible only at the edges: a thing popping in or out a little earlier or later. | M |
| M010 | Particle step timing and the shared random generators | Subtle: which random numbers a smoke puff gets and when out-of-view systems age. | M |
| M011 | Particle spawn flags, speed types, orientations and mesh emitters' angles | Visible, subtle: some one-shot effects are oriented or moved a little differently. | S |
| M012 | Particle sprite materials of other classes, generator parameters and camera vectors | Visible, subtle (sprite look and timing). | M |
| M013 | The wound projector has no sun, and its environment box is off | A wound decal is drawn without the sun's light (visible outdoors in sunlight). | M |
| M014 | Texture sampler states: filter bits, light-shaft samplers, the lightmap key byte | Visible, subtle: edge blending and shaft borders. | M |
| M015 | Small shader and light constants: spot shadow bias, CrackDirt write mask, fog stencil, smog blend, instance colour, light timing | Visible only in particular places (decal edges, sky fog, a light that fades); each is one pixel-level ... | S |
| M016 | Run-time lights, hidden instances and visuals drawn through their render instance | Visible only where a script shows an object the engine does not run; the pickups' highlight is the one known ... | L |
| M017 | Material animation: updates by view, layer-class parameters, spot shadows of splash layers | Visible, subtle: clocks of unseen items and a missing shadow of a splash effect. | M |
| M018 | The G-buffer depth prepass | Visible only on coplanar surfaces (decals, double geometry). | L |
| M019 | Views and the minimap's picture-in-picture | Visible: the minimap's brightness and the picture of a second view. Wait for retail check "the minimap's ... | L |
| M020 | Render-parameter groups: the objects' blocks, other views, the world's own blocks | Visible only where a script sets an object's block or a second view is drawn; none known in the shipped data. | M |
| M021 | The SFX manager's fade natives and its stack-word quirk | A scripted fade would do nothing if a shipped script called it (the row does not say one does). | S |
| M022 | SelfIllum layers: the "Z Color buffer" pass and what else is inferred | None known after the 2026-11-24 fix; could change a depth edge behind the CCTV monitors. | S |
| M023 | The shader audit's scope and the render-order readings still inferred | None known; the audit would find or rule out shader differences. | L |
| M024 | Player: the run roll, the outfit swap, one-frame input order, cinematic cameras | Visible, subtle: the first-person view while running; an outfit after a swap; a one-frame input difference. | M |
| M025 | What flips the on-screen glyphs between keyboard and pad | Visible: "Press E" against the pad's button picture while both are connected. | S |
| M026 | Zombie and weapon leftovers | Mostly order or presentation only; none known to be visible, the water test and holster exit possibly. | S |
| M027 | Sound: obstruction path timing, the interrupted-voice gate, the loop flag, multi-player flattening, stop timing | Audible, subtle: a sound ends or starts one update early or late; the stop timing re-baselines the sound ... | S |
| M028 | Action kit and skeleton: init order, KitMerge, blend and mix visitors, which objects compute | Possibly visible in the first frames of poses; the KitMerge end was reverted once because it lowered the ... | S |
| M029 | Events (EVE): optional binding records, trigger stock, the one-cue track | None known (all 250 shipped files parse; none has a one-cue track per T327). | S |
| M030 | Host side: kit worlds, loader tables, manager reset order at the area commit, the launch-screen quad | None in play; the kit objects' jingle (`SND_Seq_ActivateUpgradeWeapon`) was not seen to evaluate headless. | L |
| M031 | FIRe: number parsing, bounds, the HUD draw target, a font flag, the store count, the timeline queue | None observed: the nine movies compare identical in drawn pixels (OT-0245 measurement). | S |
| M032 | The engine runs every level object (the world chain behind the 47 inert classes) | Visible only where a script shows or moves an object the engine does not run; none found in the shipped data ... | L |
| M033 | Area streaming prefetch | Load times (the first visit to an area), nothing else. | L |
| M034 | The broadphase k-d tree, the proxies' serial order, the DYN's sweep-and-prune pairs | Order only: which candidate is met first; no known visible output. | L |
| M035 | Small traces: point-triangle distance, the .oli loader, variant ids, engine-side reflection | None known. | S |
| M036 | The C4 charge's ghost is never destroyed when the state's worlds are dropped | A leak: 4 KB of heap and 0.14 to 0.38 MiB of GPU memory per Supermarket load. | S |
| M037 | The shelters' rugs, the flare's colour curves, the weather lists and the effect-runtime umbrella | Visible only in a shelter sleep (the rug) and in rare effects; the rest unknown. | S |
| M038 | The exe's command-line options and the first frame's settings | Only for someone launching with those options. | S |

### M001. Make the exe's draw order for equal-distance items the default

- **Missing:** The exe collects each view's items sector by sector, each sector's array sorted by view distance; the engine builds the same arrays (K3D/SectorItems.h) but keeps them switched off, so two items at the same distance are drawn in the engine's own order.
- **What a player could notice:** Which of two overlapping transparent things (smoke and fire, an overlay and a video) is drawn on top when their distances tie. It was switched off only because it seemed to make the Safe House monitors flip; that flip was later traced to another cause and fixed (SelfIllum pass), so the reason for the switch-off no longer holds.
- **Where it is said:** rows OT-0116 (`a-rendering.md:46`), OT-0153 (`a-rendering.md:80`), OT-0117 (`a-rendering.md:47`), OT-0118 (`a-rendering.md:48`), OT-0120 (`a-rendering.md:50`), OT-0164 (`a-rendering.md:91`); first row says: "Render collection order for ties between different items: the exe's sector item arrays (insertion 0x4A1CC0, re-sorted 0x4A25C0, equal distances in ..."; `engine/src/Host/Render/Metal/Forward.mm:321` ("Off by default: with it the Safe House monitors"); `docs/deviations.md:256` ("**off by default** (`ZD_LIST_COLLECTION_ORDER=s`"); `docs/roadmap.md:79` ("the SelfIllum layers of mask `0x120` leave the transparency list")
- **Start from:** Run the Safe House desk sweep and `forward_sort_order` with `ZD_LIST_COLLECTION_ORDER=s`; if the monitors are steady, make it the default and re-store the render baselines. The remaining parts (view distance made again after a placement, `0x4A25C0`; the volume-query classes) are one M item after that.
- **Size:** S for the switch, M for the rest
- **Status (2026-11-24): the switch is done** (commit f88ec8e67). The sectors' item arrays are the default order of equal keys in the transparency and G-buffer lists (`ZD_LIST_COLLECTION_ORDER=e` is the old one). The desk cases (`video_safehouse_*`, the yaw -35 `_cctv_edge`) and the whole regress (263 render cases) come out pixel for pixel as before; in the desk sweep of `forward_sort_order` (192 views) the order of one pair of items differs in 2 views (a desk's glass against a window's at yaw -2, a plank pickup's highlight against a puddle at yaw 10.5), neither changing a pixel; the new line of that check pins the arrays' order in those two views. It is the exe's order as far as `K3D/SectorItems.h` is (the arrays against the exe's routines under Unicorn, `sector_items`). Left, as before: the volume-query classes, the view distance made again and its reposition (`0x4A25C0`), the queued registrations, the oriented-box pair test (T312 (1)).

### M002. The Nursery fall cinematic shows none of its planks and plaster pieces

- **Status:** **Traced 2026-11-24, blocked on retail check 9.6 (e)** (commit 508ddc7b6): the type-22 stocks are on the player and the cue-1 script tracks destroy the props; nothing in the event shows them.

- **Missing:** The cinematic `CineEVT_RTC_BrKLnNur_A_M01_FallInNursery` binds 25 planks and 15 plasters and moves them with position, rotation and scale tracks; the engine draws none of them after the event takes them in. The route the exe uses to show them (a type-22 trigger stock on three bound objects, the event binding, or neither) is untraced.
- **What a player could notice:** A visible cinematic prop set is missing in the Nursery's floor fall.
- **Where it is said:** rows OT-1213 (`a-rendering.md:98`); first row says: "What shows the Nursery fall cinematic's props in the exe: `CineEVT_RTC_BrKLnNur_A_M01_FallInNursery` binds 25 planks and 15 plasters, moves them with ..."; `tools/check_nursery_plaster.py:2` ("plaster")
- **Start from:** Exe `0x83B340` -> `0x700CD0` (trigger stocks), `0x83AF50` (the CINA track), the event binding; `tools/check_nursery_plaster.py` prints the counts. Retail check 9.6 (e) is the confirmation.
- **Size:** M

### M003. The sound zones' fade of global sound parameter 0

- **Missing:** `SoundManager::update` (`0x102A51A0`) does not fade global sound parameter 0 by whether the listeners are inside the zones of ID 5; only parameter 16 is set.
- **What a player could notice:** Audible: ambience and music level inside and outside those zones. The row says the number of shipped ID-5 zones is not stated; count them first.
- **Where it is said:** rows OT-0178 (`a-sound-misc.md:57`); first row says: "SoundManager::update (0x102A51A0) does not fade global sound parameter 0 (+0x254) by whether the viewports' listeners are inside the sound zones ..."; `engine/src/Rabbids/Audio/SoundManager.cpp:313` ("The sound zones' fade with global parameter 0: not mirrored")
- **Start from:** Zone queries `0x102A4C00` / `0x102A4790`, the global parameter setter (slib::ai vt+0x88); capture parameter 0 as `tools/check_audio_propagation_flags.py` does.
- **Size:** M
- **Status (2026-11-24): closed as unreachable.** The zones are the zone modifiers of ID 5 (`OBJ_MDFGetByID(object, 0x13, 5)`, `0x102A4C00`); none of the 2,607 shipped `.zde` has that ID (0 x 2,435, 4 x 8, 11 x 8, 13 x 45, 14 x 91, 15 x 20: `tools/data_census.py zones`, asserted by `tools/check_data_census.py`), so the list is empty, no listener is inside and the fade stays 0; global parameter 0 is read by no shipped insert either. Not built; OT-0178 moved to b.md, T28 (4), census.md 2.2, sound.md and sound_audit/gaps.md SA-014 say so.

### M004. The crosshair frames for a hostile target

- **Status:** **Done 2026-11-24** (commit b107e24f9, regress `crosshair_hostile`).

- **Missing:** The crosshair's frames for a target under the ray (weapon vt+0x140 -> `0x10052C60`, the HUD crosshair's vt+0x1C call) are not mirrored.
- **What a player could notice:** Visible on the HUD: the crosshair does not change when it is on an enemy.
- **Where it is said:** rows OT-0356 (`a-enemies-combat.md:22`); first row says: "Crosshair frames for a hostile target (the GamePad aim application / entity under the crosshair ray, weapon vt+0x140 -> 0x10052C60) not mirrored"; `engine/src/Rabbids/Weapons/Weapon_Entity/WeaponEntityHolder.cpp:158` ("still unmirrored")
- **Start from:** `0x10052C60` and the HUD crosshair movie's call; check with a render of the crosshair on a zombie.
- **Size:** S

### M005. The virucide extraction's ray from inside a body, and its approach

- **Status:** **Done 2026-11-24** (commit 42f8d8cc1, regress `motion_ray_exits`; `motion_ragdoll_zcmd` and `motion_zombie_bones` change on purpose).

- **Missing:** The extraction's ray against a body (`physics::Interface` vt+0x80 with flag 0x2 on an entity, mask 0x20000, exe `0x72E2F0` -> `0x87E910`) is not transcribed, so it never hits from inside or reports the exit; the extraction's direct teleport also does not use the host's shared reach sweeps.
- **What a player could notice:** Reachable: every skeleton extraction period asks for it; a hit from inside a body is missed.
- **Where it is said:** rows OT-0050 (`a-physics-world.md:30`), OT-0342 (`a-enemies-combat.md:16`); first row says: "Extraction's ray against a body (physics::Interface vt+0x80 with flag 0x2 on an entity, mask 0x20000; hits from inside and exits) is not transcribed: ..."; `engine/src/LyN/Physics/Queries.h:146` ("isn't transcribed")
- **Start from:** `0x87E910` walk of the entity's shapes and the per-shape rays' flag-2 branches (`Rays.cpp`, the mesh's `0x8881A0`); check under the emulator with `tools/motion_mesh_emu.py`.
- **Size:** M

### M006. What makes the exe rebuild the first-person arms' lighting at a cinematic's start

- **Missing:** Retail's arms are dark from the first frame of the Nightmare shaft fall. The exe zeroes a render instance's lighting block when it rebuilds the instance, but three traces (the last in commit `637d36ebf`) found no event at a cinematic's start that does it; ours zeroes the arms' block at `PlayerManager::cinematicSet` as a stand-in (T360).
- **What a player could notice:** Visible: the arms' brightness in the shaft (matches the user's retail observation), and possibly in any other cinematic or probe-less dark place; unknown.
- **Where it is said:** no OT row; `docs/deviations.md:296` ("| T360 |"); `docs/roadmap.md:82` ("Live report 2026-11-23: the first-person arms are lit wrongly"); `engine/src/Rabbids/Player/PlayerManager/PlayerManagerLists.cpp:257` ("To revert: remove this call")
- **Start from:** The untraced links the trace names: the sender of `0x478F50`'s message and the writer of a view's `+0x2C4` / `+0x1B0`. If a fourth trace finds nothing, ask for retail checks in other dark rooms (C item "arms in dark areas").
- **Size:** M, hard (three traces found nothing)

### M007. The object pass, deletion queue and first-load order against the exe's

- **Status (2026-11-30, engine-order agent): partly done** (commit 420259d61). Built: the deletion queue (OT-0013, T27): `wor::Objects::destroy` is `0x632A60(1)` (the countdown at `+0x90`, at least 1, and the queue at `+0x418C`, none for an object with a group above it), `Objects::deletionRun` is `0x6014C0` (the queue walked with its size read at every step, an object at its second visit deleted and swapped out by the last entry, every modifier's vt+`0xC` read as the base's `return 1`: no modifier vtable of the exe overrides it), run in the frame's tail after the draw's work (render update, SLib's step, FIRe's advance) and before the deferred pauses and the reinit (`PlayerSession::frameRun`, the exe's step 8 of render-thread.md 1.2), so an object destroyed in frame N is deleted at the end of frame N + 1 (its `BeforeDestroy` callbacks, table link undoing and listener removal land there); `Objects::flush` is `0x610AE0` alone and a destroyed object keeps its pending changes to it; the direct deletions of the exe (`0x6311A0` from the world unload, a table's teardown) are `Objects::unload` (deleted at the first visit of the tail's walk [I]) and the reinit's sweep and the teardown are `Objects::deleteDestroyed` (at once, the queue emptied as `0x601880` does). Not mirrored, [I]: the walk's 5 ms wall-clock budget. Closed with their trace: OT-0071 (the universe's AI is applied by `0x61DDA0` before every world's own modifiers: `0x601010` runs it first, as `Objects::pass` does), OT-0041 and T130's first-load order (the load's reset walk, `0x601CF0(1)` -> `0x632250`, precedes each object's first apply here since the walk of T22: `applies()` refuses an object waiting for its init; the game flow's `WOR_Reinit` at the session's end is the exe's own), OT-0034 and OT-0040 (host adaptations of the rebuilt tables, E: nothing in the exe releases a dropped world's navigation meshes, and `0x600E50` skips a sector whose world is gone, where the host zeroes the counters of the worlds it keeps). The object pass runs 0x40 ranks in the exe and 256 here: no shipped object has a rank over 63 (census of 41,326 `.obj`: ranks 1 to 63). Not done: OT-0044 / T159 (tested again after the deletion queue and the load-order trace: unchanged, the hanging zombie's booh plays 42 times without the exception and once with it), OT-0264's early removal (the exe keeps a dropped world's copies until the next reinit's sweep; the managers' lists would have to survive the frames between), OT-0025's removal callers (indirect), OT-0033's evolving list, and the K3D update list's order (M010: the exe's list is the items' join order with a swap removal, `0x48D6C0`, `0x48D720`, `0x48D630`; ours sweeps the objects in their order). **Baselines that move, all deliberate** (full regress of 2026-11-30, 35 cases): the 14 whose `bullet impact` line now names its projectile, the object being deleted a frame later (crossbow_world, flare_attraction, flare_lifetime, grenade_damage, grenade_props, molotov_burn_zombie, molotov_wall, throwable_flare_quickslot, throwable_grenade_repeat, throwable_last_no_fallback, throwable_molotov_flight, throwable_pitch_velocity, throwable_sprint_aim, zombie_type_spitter); inventory_lost_items (`pickup gone` at frame 1825, was 1824); flow_nightmare_run (the spawners' destroyed copies stay in the listing a frame: 422 to 424 and the later ones); the Nightmare fall, whose flow runs a frame differently (eye_post, cinematic_blink_open, eye_remanence, eye_vignette_crossfade, nightmare_fall_arms, nightmare_fall_arms_sh: `nightmare_fall_arms` is identical again with the deletion put back right after the flush); the particles of zombie_explosive, zombie_explosive_corpse, circus_arena_flares and circus_flare_occlusion (their random draws follow the deletions' order); and four cases whose sounds' random volumes follow it: tower_helicopter_stream (frames 160 to 345: Zmb_Gen_Sfx_BodyFall_Water_Rnd -745 to -801 mB, three others by 1 mB), sound_music_nightmare_exit (174 lines, frames 424 to 2654: ONO_EFF_GEN_HARD_NORM_SRVM1 and ONO_ISHIT_GEN_SRVM1 -18 to -19 mB, the music's level -967 to -968), zombie_type_explosive (frames 33 to 136: ONO_ISHIT_EXPLO_SRVM1 -18 to -19, Zmb_Gen_Sfx_BodyFall_Gen_Rnd -255 to -490 at frame 71, Zmb_Gen_Sfx_BodySlide_Lp -1270 to -1068) and zombie_type_explosive_corpse (Sfx_Speaker_DRC_On 0 to 1 mB at frame 219, Sfx_Speaker_DRC_static_Lp -200 to -199 at 229). M035's own: nav_edge_geometry (the golden's 1,280 new lines), text_markup (87,732 texts to 90,592: the lines now hold their 32 languages) and the new text_lines. Not changes: door_async_load fails under the machine's load and passes alone, safehouse_navmesh differs by 461 pixels (max 13) the same with the engine's old distance and on a rerun (the known noise, a little above its 290).

- **Missing:** The exe deletes destroyed objects at the second visit with a 5 ms budget, runs a first-load reinit before the objects' first updates, and skips a copy that an earlier rank switched off; the engine deletes a frame early, updates first and reinitialises after, and a copy applies once more. Smaller pieces of the same area: who sets the "not inserted" flag, a modifier's teardown, the level swap's release of nav meshes, the stale-sector guard, the universe AI's place in the pass, copies of dropped objects.
- **What a player could notice:** Callbacks of destroyed objects land one frame early; OT-0044 is audible (the Safe House hanging zombie's booh signal, 45 sounds against 1 or 42).
- **Where it is said:** rows OT-0013 (`a-physics-world.md:14`), OT-0044 (`a-physics-world.md:27`), OT-0041 (`a-physics-world.md:26`), OT-0025 (`a-physics-world.md:19`), OT-0033 (`a-physics-world.md:20`), OT-0034 (`a-physics-world.md:21`), OT-0040 (`a-physics-world.md:25`), OT-0009 (`a-physics-world.md:10`), OT-0012 (`a-physics-world.md:13`), OT-0264 (`a-player-ui.md:34`), OT-0071 (`a-physics-world.md:37`); first row says: "Deletion queue 0x6014C0 not applied (count 1, deletes at second visit once every modifier agrees, 5 ms wall-clock budget): engine deletes destroyed ..."; `docs/deviations.md:175` ("| T159 |")
- **Start from:** Deletion queue `0x6014C0`, reinit walk `0x601CF0` -> `0x632250`, object pass `0x601010`, level swap `0x610FD0` / `0x60E420`. Do OT-0013, OT-0041 and OT-0044 in one branch: a full-suite regress round with re-stored baselines, run alone.
- **Size:** L

### M008. The sun's shadow cascades: hull planes, the quarter-size mask pass, candidate order

- **Missing:** The cascades' collection volume is the ortho box instead of the exe's welded hull clipped by four planes (`0xB72F10`, `0xB72650`); the sun mask's quarter-size edge pass (`0x4B4BA0`) is replaced by the full-size filter; the sun candidates' order and the first frame after the buffer is handed out (`0x4B4950` returns 0) are not mirrored.
- **What a player could notice:** Visible at shadow edges and at the cascades' borders; one frame of mask artefact after a handover.
- **Where it is said:** rows OT-0105 (`a-rendering.md:35`), OT-0106 (`a-rendering.md:36`), OT-0107 (`a-rendering.md:37`), OT-0108 (`a-rendering.md:38`), OT-0128 (`a-rendering.md:58`); first row says: "Sun shadow mask quarter-size pass (0x4B4BA0 tech_SunLR_Edge/Stencil/Copy, refined at edges) and the mask's real format (taken as 8 bits [I]); engine ..."; `docs/formats/lighting.md:190` ("0x4B4BA0")
- **Start from:** `0x49DA40`'s tail (the +0x60 record), `0x47C670` via `0x4B4150`, `tech_SunLR_Edge` / Stencil / Copy; the oriented-box tests are already golden-checked (`tools/occluder_golden.py`).
- **Size:** M
- **Status (2026-11-24): the candidates' order done, the rest not built** (commit 43a3e5c2e). The sun candidates are ordered by the traversal's pairs and the sector arrays, the last collected wins as `0x505A40` does (OT-0108 (4); no render changes: one sun per area). OT-0128 (the first frame's mask) is closed as unreproducible: the exe reads a freshly made render target nothing drew, whose contents Direct3D 9 does not define. Not built: the hull planes (OT-0106, OT-0107: the tail of `0x49DA40` needs the eight points' table (`afStack_470`, per cascade count), the light matrix and `0xB72F10` / `0xB72650` / `0xB72780` carried through, about 400 lines of decompiled code; the volume test they feed is now golden-checked, so only the construction remains) and the quarter-size mask pass (OT-0105: new shaders `tech_SunLR_Edge`, `_Stencil`, `_Copy`, and the full-size filter drawn at the edges only; it belongs with the shader rewrite, M023). Only `SUN_Thunder` (the Front Gates strike) draws a sun with shadows.
- **Status (2026-11-29): the hull planes done** (OT-0106, OT-0107; the commit is in the roadmap's list of this round). `K3D/SunCascades.cpp` mirrors the tail of `0x49DA40` (the cascade's box and its +0x60 hull record), `K3D/PolygonClip.cpp` is `0xB72AD0` / `0xB72650`, `planeAlongDirection` is `0xB72780`, and the collecting view takes the hull's planes in place of the camera frustum (`SectorCamera::hull`, `0x47C670`). The check is the exe's whole `0x49DA40` under Unicorn (`tools/occluder_golden.py` kind W, 400 views, 1,180 cascades: the light's view, the boxes and the planes to the bit; the decompiler groups the first far corner's sum wrongly, the assembly's order is what matches; the qsort of up to eight elements in the emulator is the CRT's selection sort, since the near quad's points tie). - **Status (2026-11-29, the mask pass):** the quarter-size mask pass done too (OT-0105, its own commit): `lighting/shadowFiltering.hlsl` gained `ps_Main_SunLR_Shadow`, `_Edge`, `_Copy` and `_Refine` and `encodeSunShadowMask` draws them as `0x4B4BA0` does (`docs/formats/lighting.md`, The shadow mask: the stencil states 1, 6, 8 and 0xB decoded, the mask's format traced to A8R8G8B8). Left of M008: OT-0108 (5), the suns in environment captures (see that row).

### M009. Culling by the exe's volumes: skinned draws, the view far test, item distances

- **Missing:** Skinned draws are culled by a sphere around the `.geo`'s stored box (the exe: the instance's volume through its item matrix, `0x47D820` -> `0xB70D30`); the far test uses the draw's world box or sphere; the item distance is not remade at a placement; the view scale (`0x47C7B0`) comes from the engine's FOV; a sphere volume's radius, the spot light's box (`0xB79080`), the refraction list's own visibility test (`0x4A93C0`) and environment captures' collection order are the engine's.
- **What a player could notice:** Visible only at the edges: a thing popping in or out a little earlier or later.
- **Where it is said:** rows OT-0079 (`a-rendering.md:9`), OT-0123 (`a-rendering.md:53`), OT-0124 (`a-rendering.md:54`), OT-0125 (`a-rendering.md:55`), OT-0126 (`a-rendering.md:56`), OT-0149 (`a-rendering.md:76`), OT-0145 (`a-rendering.md:72`), OT-0129 (`a-rendering.md:59`); first row says: "Skinned draws are culled by the sphere around the .geo's stored box (the game: the instance's volume through its item matrix, 0x47D820 -> 0xB70D30); ..."; `engine/src/Host/Render/Metal/Scene.mm:163` ("0xB79080 not traced")
- **Start from:** `0xB70D30` (golden-checked), `0x4D1D70` / `OBJ_UpdateCullingDistance`; render comparison of the 27 regress cameras.
- **Size:** M (eight S rows)
- **Status (2026-11-24): done, except two rows kept as they were** (commit 43a3e5c2e). The item test is the exe's: every draw of a visual carries its render instance's volume and matrix (`DrawItem::cullVolume`: the stored box, a sphere for the few meshes that store one, a LOD set's first level's) and the view tests it with `K3D/VolumeTest.h` (`0xB70D30`, `0xB65A20`, and the spot light's cone `0xB79080`, golden-checked under the emulator: `tools/occluder_golden.py` kinds F, Q, K, 1,600 cases, 0 differ), with the item's own far distance (`min(view far, +0x64 x scale)`) as the box's own test along the near plane; skinned run-time visuals included (OT-0079, OT-0124, OT-0169, OT-0958). Traced and closed: OT-0123 (the sphere's radius is its own `+0x20`, `0xB66A40`), OT-0149 (`0x4A93C0` has no visibility test: it appends items `0x47D820` collected), OT-0145 (the cone, mirrored for the light's sector pair), OT-0126 (the main view's scale equals the exe's `0x48C9F0` projection; the picture in picture's differs: M019). Kept: OT-0125 (3), the distance made again at a placement (no shipped script calls `OBJ_UpdateCullingDistance`, and the first placement may be at a scale the exe's first update never saw: moving this to B), OT-0129's particles (no volume test in a capture). Renders that changed (deliberately, edges only): see the report of 2026-11-24 (freezer_carcass_swing, loot_screen_badge, mounted_weapon_fire, safehouse_navmesh, subway_zombie_puffs, water_corpse_splash).

### M010. Particle step timing and the shared random generators

- **Status:** **Done 2026-11-24, partly** (commit 97138a578, regress `particle_spawn`; the particles' renders change through the random streams). Built: the spawn and the update draw the three shared sources in the exe's order (`ParticleSpawn.cpp`: the 17-bit generator, the four-lane one, the table at the shared cursor; the per-system seeds are gone), the sine table, the start colour's 128ths blend, the box slabs, the position ring, the rate against the item's speed, each generator's prewarm at its turn (`0x538480`'s loop). **Traced, not built:** the update list (`0x48D630`; its members are the particle systems, effects, trails, lens flares and shape sprite generators, in join order): the engine's list is the objects' order with the visuals and belongs to the object pass (M007). OT-0083 and OT-0111 done, OT-0082, OT-0110 and OT-0146 partly.

- **Missing:** The engine steps every registered particle system once a frame; the exe steps only the items its render reaches (`0x538420` -> `0x538480`). Particle spawns draw their own per-emitter generator where the exe draws the shared four-lane generator (`DAT_00D91CB0`) and the 17-bit one (`DAT_00D91CC0`); the render update list's order (`0x48D6C0`) is not mirrored.
- **What a player could notice:** Subtle: which random numbers a smoke puff gets and when out-of-view systems age.
- **Where it is said:** rows OT-0082 (`a-rendering.md:12`), OT-0083 (`a-rendering.md:13`), OT-0111 (`a-rendering.md:41`), OT-0146 (`a-rendering.md:73`), OT-0110 (`a-rendering.md:40`); first row says: "Run-time particle system steps once a frame after the flush with the frame's dt for every registered applied one (exe steps only the K3D items its ..."; `engine/src/Gear/Math/Random.h`
- **Start from:** Spawn `0x4E60A0`; the sound code already shares the table `DAT_00DB9360` (OT-0181 done), so look at both generators in one branch.
- **Size:** M

### M011. Particle spawn flags, speed types, orientations and mesh emitters' angles

- **Status:** **Done 2026-11-24** (commit 33a9e9838, regress `particle_spawn`; `zombie_explosive` and `palace_spitter_spit` change). A census of the 1,142 `.pam` (`zd_dump --census-particles`) decided it: PARFlags 0x40000 (5 emitters), speed type 0xF (27), orientation 0x10 (5) and the mesh emitters' Euler angles (11) are built, and 0x8000 (3) and 0x20000 (1), missing in the same function, too; **closed as unreachable:** speed types 0xB and 0xC and orientations 5 and 6 are in no emitter. [I]: the nearest view, the item's `+0x80` and 0x8000's vector (T370 to T372). OT-0157, OT-0158, OT-0142, OT-0159 done.

- **Missing:** Velocity inheritance (PAMFlags 0x40000), speed types 0xB, 0xC, 0xF, orientations 5, 6 and 0x10 (they fall to the camera-facing default) and the mesh emitter's Euler angles (`0xB62440`) are not modelled.
- **What a player could notice:** Visible, subtle: some one-shot effects are oriented or moved a little differently.
- **Where it is said:** rows OT-0157 (`a-rendering.md:84`), OT-0158 (`a-rendering.md:85`), OT-0142 (`a-rendering.md:70`), OT-0159 (`a-rendering.md:86`); first row says: "Particle spawn flags not modelled: velocity inheritance (PAMFlags 0x40000, x OBJTFactor; kInheritVelocity in pam.h is defined but unused)"; `engine/src/LyN/Particles/ParticleSimulation.cpp:35`
- **Start from:** docs/formats/vfx.md:172 lists the data's own users of each; do the ones the census says the data uses first.
- **Size:** S each

### M012. Particle sprite materials of other classes, generator parameters and camera vectors

- **Status:** **Done 2026-11-24, partly** (commit 97138a578). Traced and closed: OT-0161 (the camera of the view being drawn, `0x498850`), OT-0162 (no restart without the script's reset command), OT-0163 (the direction curve read twice: known-bugs #266), OT-0165 (the global colour and size, `0x4E6D60`); OT-0084: the setter's emission switch resets nothing (the engine's reset was an [I] and is gone), the rest (`0x3C`, the generator's own) is in no gamecode call. OT-0112 and OT-0113 looked at, no difference in output. **Blocked:** OT-0160, the 8 BasicRabbids emitters are the elements of two RTS-kit objects (`Flag_Domination_Puppet`, `SafeHouseCorePuppet`) that nothing traced starts, and their draw is the material code's.

- **Missing:** Eight BasicRabbids emitters are not drawn as the exe does; the generator's own parameters (`0x48FB50`), the restart command (`0x490420`), where its camera vectors come from, the twice-read `+0x21C` curve, one-shot restarts, the global colour and size (+0x1B0 / +0x1AC), the GPUSprite packs' release (`0x4FB450`) and the .ssg's 14-byte block are untraced.
- **What a player could notice:** Visible, subtle (sprite look and timing).
- **Where it is said:** rows OT-0160 (`a-rendering.md:87`), OT-0161 (`a-rendering.md:88`), OT-0162 (`a-rendering.md:89`), OT-0163 (`a-rendering.md:90`), OT-0165 (`a-rendering.md:92`), OT-0084 (`a-rendering.md:14`), OT-0112 (`a-rendering.md:42`), OT-0113 (`a-rendering.md:43`); first row says: "Particle sprite materials of other classes (8 BasicRabbids emitters) not drawn as the exe does"; `docs/formats/vfx.md:192` ("Open questions")
- **Start from:** `0x4D36F0`, `0x48FB50`, `0x490420`, `0x4FB450` -> `0x499320`.
- **Size:** M

### M013. The wound projector has no sun, and its environment box is off

- **Missing:** The wound projector draw has no `USE_SUN` and `BOX_ENV` stays off (class flag 0x40 masks it); the reason in T58 is out of date because forward draws take the sun now.
- **What a player could notice:** A wound decal is drawn without the sun's light (visible outdoors in sunlight).
- **Where it is said:** rows OT-0089 (`a-rendering.md:19`); first row says: "Wound projector draw has no sun (USE_SUN) and BOX_ENV stays off (class flag 0x40 masks it); the T58 reason 'the engine draws none' is out of date ..."; `docs/formats/lighting.md:172`
- **Start from:** The wound projector draw and the forward sun path (`Forward.mm`); the T58 text.
- **Size:** M
- **Status (2026-11-24): closed as unreachable in the shipped data** (commit f88ec8e67). The projector's forward draw gets `USE_SUN` through the per-item light pick like every forward draw, but the sun's constants carry a colour only for a sun in the forward list (`+0x10 & 0x8000`) and the only live sun, `SUN_Thunder`, is deferred only (`0x4000`): the term is zero in the exe too. `BOX_ENV` is masked by the class flag `0x40` (`0x4FDFF5`), which both shipped layers lack (flags `0x32`). T58 (3), OT-0089.

### M014. Texture sampler states: filter bits, light-shaft samplers, the lightmap key byte

- **Missing:** Only the diffuse's address modes are used; the filter bits and other slots' modes are the engine's; the light shafts' sampler is clamp / wrap by guess (the texture's own state, set via `0x4ACCB0`, is untraced); the lightmap sampler keys differ in a byte (5) nothing traced reads.
- **What a player could notice:** Visible, subtle: edge blending and shaft borders.
- **Where it is said:** rows OT-0115 (`a-rendering.md:45`), OT-0127 (`a-rendering.md:57`), OT-1217 (`a-rendering.md:99`); first row says: "Per-texture sampler states: the diffuse's address modes (+0x4E U, +0x4F V: clamp/wrap/mirror/mirror-once/border, 0x54D430) are used since 2026-11-12 ..."; `docs/formats/lighting.md:336`
- **Start from:** `0x54D430`, `0x54D430`, `0x4ACCB0`, `0x4823C0`; a census found 25,324 textures all wrap except 7.
- **Size:** M
- **Status (2026-11-24): done except the other slots' own states** (commit f88ec8e67). The filter bits are `+0xC` of the `.tex`; `0x54D970` makes the code and `0x5BDA90` / `0x5A2320` give Direct3D 9 the mag, min and mip filters: 25,053 of 25,482 textures are code 4 (bilinear, the **nearest mip**, no anisotropy), now the default sampler (it was trilinear with anisotropy 8, so this changes every textured render: 232 of the 260 render cases beyond the regress's threshold, 14 more by a few pixels, and the 14 that stay are screens without a scene), 260 are code 5, 110 code 6, 52 code 7 (anisotropy 9), 7 point; the lightmap samplers are code 4; the light shafts' textures take their own states (`0x4ACCB0` is the texture's `+0x54`); the key byte 5 of OT-1217 has no reader in the Direct3D 9 path. `check_texture_filters` (regress `texture_filters`) pins the census. Left: a layer's other slots are sampled with its diffuse's state (the census says nearly every texture is code 4 and wrap). OT-0115 (part), OT-0127, OT-1217.

### M015. Small shader and light constants: spot shadow bias, CrackDirt write mask, fog stencil, smog blend, instance colour, light timing

- **Missing:** Each is one untraced constant or timing: the spot shadow casters' per-draw bias is taken as 1 (`0x5A6580` / `0x5A8770`); the CrackDirt decal write-mask bits (0x700 / 0x7000) do not map onto the engine's three outputs; which passes set the stencil bit the fog quad (`0x4C3550`) tests (does the sky get fog); the fog's smog density / power blend (`0x6AADC0`); the instance colour upload; an environment cubemap's multiplier; the precomputed-light group factors' timing (`0x529FF0`); a light multiplier reaching the renderer one frame late (`0x4B1CC0`).
- **What a player could notice:** Visible only in particular places (decal edges, sky fog, a light that fades); each is one pixel-level difference at most.
- **Where it is said:** rows OT-1219 (`a-rendering.md:100`), OT-0133 (`a-rendering.md:62`), OT-0130 (`a-rendering.md:60`), OT-0143 (`a-rendering.md:71`), OT-0166 (`a-rendering.md:93`), OT-0102 (`a-rendering.md:32`), OT-0104 (`a-rendering.md:34`), OT-0078 (`a-rendering.md:8`); first row says: "The spot shadow casters' per-draw bias factor is taken as 1. `0x5A6580` passes `0x5A8770` the factor `(group record float at +0x10 of 0x14 bytes) × ..."; `engine/src/Host/Render/Metal/RendererImpl.h`
- **Start from:** Each row names its function; do them one per branch with a render baseline.
- **Size:** S each
- **Status (2026-11-24): four of eight** (commit f88ec8e67). Done: OT-0143 (`0x6AB320` fades all six floats `+0x108..+0x11C` by the side's flags word and `0x6AADC0` takes the highest-priority volume's flags: the engine did neither; no standard render changes: the 45 smog cases were run with and without), OT-0102 (closed by the code: the three environment draws read no colour or multiplier), OT-0166 (traced: bytes lowest first, x 1/255, the engine's conversion), OT-1217 with M014. Traced further, not built: OT-1219 (the factor is the draw program's entry float times the instance's `+0xB8`; the entry float's writer is not found, and the per-draw bias needs the `.vii` float in `DrawItem`), OT-0130 (the fog quad's depth-stencil state is mode 10, `0x518F50`; which passes write the bit it tests needs the state records decoded). Not done: OT-0133 (CrackDirt write mask), OT-0104 and OT-0078 (they show only with a second view or a script that raises a light).
- **Status (2026-11-24, second round):** OT-0133 decoded further (the write mask is RGB of target 0 with a bump map, 1 with a specular map, 2 always, 3 with a diffuse: the draw setup `0x4EFF50` sets three variant bits only), the mapping to the engine's attachments needs the G-buffer's target order (`0x4CA310`); OT-0104 and OT-0078 again not built (the picture in picture's other group settings; the render queue's multiplier), OT-1219 and OT-0130 as traced before. No code change.
- **Status (2026-11-29): OT-0133 closed** (no code change; the engine writes what the exe's pixel shaders write). The exe's G-buffer targets are RT0 normal/position, RT1 light properties, RT2 albedo + fresnel, RT3 precomp lighting (the debug marks of `0x47FAF0`); the mask's nibbles are `COLORWRITEENABLE` / `1` / `2` / `3` (`0x5A1510`, `0x5A1820`); the compiled `crackDirt.fx` shaders write `oC0`, `oC1` and, with a diffuse, `oC2`, never `oC3`, so the mask's RT2-always and RT3-with-a-diffuse enable targets the shader leaves unwritten (Direct3D 9 undefined: known-bugs #268, retail check 3.22, five multiply decals only). Open of M015: OT-1219, OT-0130, OT-0104, OT-0078 as before.

### M016. Run-time lights, hidden instances and visuals drawn through their render instance

- **Missing:** Run-time objects' lights (show-all bit, fathers, volume from modifiers `0x63DB30`), level objects not rendered from load (`hiddenInstances`) and a level visual with a material animation drawn as a run-time item are the engine's representation, not the exe's.
- **What a player could notice:** Visible only where a script shows an object the engine does not run; the pickups' highlight is the one known case (matched by a hide rule).
- **Where it is said:** rows OT-0077 (`a-rendering.md:7`), OT-0080 (`a-rendering.md:10`), OT-0093 (`a-rendering.md:23`); first row says: "Run-time objects' lights: show-all bit (DAT_00D32724 +8 & 4), fathers/hide-all/world flag, DYN's own object moves noted for the flush, volume from ..."; `docs/deviations.md:110` ("| T73 |")
- **Start from:** The scene-only children chain (see the world chain item); these three are its render half.
- **Size:** L
- **Status (2026-11-24): not started** (the agent of this round put its time into M009, M008's order and the censuses below). Nothing new traced; the item is the scene / run-time split (T73) and wants the world chain (M032).

### M017. Material animation: updates by view, layer-class parameters, spot shadows of splash layers

- **Missing:** Material-animation instances update every registered item once a frame (the exe: the instances a view collects, `0x529FF0` -> `0x52A470`); the SplashRabbids UV mapper (`0x4ECB50`) and BasicRabbids own parameters (`0x4FF5E0`) answer as the base class; splash layers cast no spot shadow (`0x499AA0`).
- **What a player could notice:** Visible, subtle: clocks of unseen items and a missing shadow of a splash effect.
- **Where it is said:** rows OT-0086 (`a-rendering.md:16`), OT-0136 (`a-rendering.md:65`), OT-0087 (`a-rendering.md:17`), OT-0088 (`a-rendering.md:18`); first row says: "Material animation instances update once a frame for every registered visual item (wor::Objects::renderUpdate) where the exe updates the render ..."; `engine/src/LyN/K3D/MaterialAnimation/MaterialAnimation.cpp:413` ("BasicRabbids' own 0x4FF5E0 isn't mirrored")
- **Start from:** `0x529FF0` callers; `SfxMat.fx` skinned `tech_ZOnly`.
- **Size:** M
- **Status (2026-11-24): traced, not built** (commit f88ec8e67). The id-to-field maps of BasicRabbids' own parameters (`0x4FF5E0` / `0x4FFA20`: `0x10006` the float at `+0x78`, `0xD0005`..`0xD0007` the rim values at `+0xF0`..`+0xF8`, `0xE0002`..`0xE0005` the floats at `+0x104`..`+0x110`) and of SplashRabbids' UV mapper (`0x4ECB50` / `0x4EC900`) are in T44 (3). The gamecode's recovered calls send only `0x10000001`, `0x1C`, `0x1D`, `0x10006` and the effect tables' ids; whether a shipped `.mta` makes `0x10006` reach a BasicRabbids layer (the mounted gun's barrel glow) is the check to make before building the BasicRabbids half. The updates by view (`0x529FF0` per collected item) need the views' per-frame collection, and the skinned `tech_ZOnly` of the splash layers' spot shadows the matanim instance's pass mask: neither is built.
- **Census (2026-11-24, second round):** the mounted gun's barrel (`SFX_M2_Heating.mta`, the only sender of `0x10006` named for BasicRabbids in the earlier notes) has two SplashRabbids layers, so the BasicRabbids half is not reached there; the other senders' target classes were not enumerated (a runtime log of non-Splash layers' parameter writes over the text cases would do it). Nothing built.

### M018. The G-buffer depth prepass

- **Missing:** The exe draws a depth prepass (`0x4CA930`, every draw marking stencil 0x01) then the G-buffer with LESSEQUAL and no depth writes; the engine draws in one pass with depth writes, so coplanar draws keep the first draw's mark.
- **What a player could notice:** Visible only on coplanar surfaces (decals, double geometry).
- **Where it is said:** rows OT-0085 (`a-rendering.md:15`); first row says: "G-buffer draws in one pass with depth writes; the exe draws a depth prepass (0x4CA930, every draw marking stencil 0x01) then G-buffer with LESSEQUAL ..."; `docs/deviations.md:81` ("| T43 |")
- **Start from:** `0x4CA930`; full render baseline round.
- **Size:** L
- **Status (2026-11-24): not started.** It rebuilds the G-buffer's encoding (a depth and stencil pass over the same list, then the colour pass with LESSEQUAL and no depth writes) and belongs with a full baseline round of its own.
- **Status (2026-11-29): done** (commit `1ac76d484`, the cases it moved are in the report). The prepass the item named (`0x4CA930`) is the forward mode's (`0x47FA10`, `+0x3E0` = 1); the deferred frame's is the "Z Color buffer" pass (`0x4CA3C0`, begin `0x4CA4B0`: colour write mask 0, depth states of variant 0 modes 4 / 5), then the G-buffer pass proper with LESSEQUAL and no depth writes (variant 2): each G-buffer pipeline now has a colour-less twin and the list is drawn twice (`Renderer.mm`, `drawGBufferList`). OT-0085, T43 (5).

### M019. Views and the minimap's picture-in-picture

- **Missing:** The exe's PC composition of views into the window, the views' displays and rectangles, per-view LOD, shadow maps and post chain for the minimap's view, and which of the TV view's targets shows through the minimap rectangle are kept or approximated; the minimap plan reads about twice as bright as the retail photos for an unfound cause.
- **What a player could notice:** Visible: the minimap's brightness and the picture of a second view. Wait for retail check "the minimap's brightness" (6.2) before the brightness row.
- **Where it is said:** rows OT-0109 (`a-rendering.md:39`), OT-0114 (`a-rendering.md:44`), OT-0141 (`a-rendering.md:69`), OT-0095 (`a-rendering.md:25`), OT-0091 (`a-rendering.md:21`), OT-0094 (`a-rendering.md:24`), OT-0137 (`a-rendering.md:66`); first row says: "The minimap PiP view's per-view LOD levels, run-time visuals, shadow maps and post chain's noise are left as the main view had them (the exe's ..."; `docs/gameplay/minimap.md:20`
- **Start from:** `0x62A6D0` -> `0xAD8220` -> `0xC3B5C0` (the HUD target), `0x649DF0` -> `0x48C7A0` (view to 2D), the per-view parts of the exe.
- **Size:** L
- **Status (2026-11-24): not started; one finding for it.** The exe's projection of a display view (`0x48C9F0`, vertical focal on PC) is `_22` = cot(f / 2) x H / Hd and `_11` = cot(f / 2) x H / Wd with H the viewport's height and Wd x Hd the display's size, so the view scale `0x47C7B0` reads (`min(_11, _22) x 0.6553853 x` the settings' factor) is smaller by H / Hd for a viewport smaller than its display (the minimap's picture in picture); the engine takes the picture in picture's own aspect (equal for the main view only). Whether the plan's camera is perspective (the scale applies) or not was not checked.

### M020. Render-parameter groups: the objects' blocks, other views, the world's own blocks

- **Missing:** Objects' class-40 render-parameter blocks as an update source, the other views' composites, kit-world blocks, the key offsets of `MDF_Getf` / `MDF_Setf` (`0x7E7730` / `0x7E8750`) and the world blocks going unused (inferred, `0x6A6940`) remain; only view 0 is updated.
- **What a player could notice:** Visible only where a script sets an object's block or a second view is drawn; none known in the shipped data.
- **Where it is said:** rows OT-0099 (`a-rendering.md:29`), OT-0152 (`a-rendering.md:79`), OT-0100 (`a-rendering.md:30`), OT-0103 (`a-rendering.md:33`), OT-0090 (`a-rendering.md:20`), OT-0072 (`a-physics-world.md:38`); first row says: "Part done 2026-11-14 (the composite is a source; the objects' class-40 blocks' switching remains). Render-parameter update sources: the volumes' ..."; `docs/formats/postprocess.md:64` ("The bookkeeping, per view")
- **Start from:** `0x6A6940`, `0x6A7C50`, `0x6A94F0`; census of the objects' blocks first.
- **Size:** M
- **Status (2026-11-24): OT-0072 traced further, nothing built** (OT-0072: `0x6A6940` reads the base block and the manager's list `+0x4A78`, not a world's block; who fills the list is not traced). OT-0099 / 0100 / 0103 / 0152 / 0090 untouched.

### M021. The SFX manager's fade natives and its stack-word quirk

- **Missing:** `Exec_FadeToBlack` / `Exec_FadeToWhite` (`0x1028DBC0` / `0x1028DBF0`, 1 s) and the GamePad map's travel fades (`0x10216770`) are not registered; `Exec_StartFade` leaves an id unwritten.
- **What a player could notice:** A scripted fade would do nothing if a shipped script called it (the row does not say one does).
- **Where it is said:** rows OT-0101 (`a-rendering.md:31`), OT-0148 (`a-rendering.md:75`); first row says: "The SFX manager's Exec_FadeToBlack / Exec_FadeToWhite (0x1028DBC0, 0x1028DBF0: 1 s) and the GamePad map's travel fades (0x10216770) are not registered"; `docs/formats/postprocess.md:232` ("T166")
- **Start from:** Count the calls in the script graph first; if there are none this moves to B.
- **Size:** S
- **Status (2026-11-24): closed.** The two execs: the data's 169 called methods (6,600 calls) don't name them (`tools/level_scripts.py --methods`), so they are unreachable (OT-0101 moved to b.md). The map's travel fades are mirrored already (`APPMacroMap::travelChoose`, both sites of `0x10216770`: the row was stale). The unwritten word of `Exec_StartFade` (`0x10022C70` builds the four words on its stack and never writes +0xC; `FadeToBlack` / `FadeToWhite` and the death exit do the same) is the stack's of the exe's trigger dispatcher: it cannot be read from the code, so it stays -1 [I] and is a retail check (OT-0148, c.md: which sound the airlock fade plays).

### M022. SelfIllum layers: the "Z Color buffer" pass and what else is inferred

- **Missing:** Whether the G-buffer list's own draw (`0x4CA3C0`) draws SelfIllum items too: which technique words `0x4CA4B0` excludes and whether file 29's `tech_RenderSelfIllum` is among them is untraced; depth marks from that pass are not mirrored.
- **What a player could notice:** None known after the 2026-11-24 fix; could change a depth edge behind the CCTV monitors.
- **Where it is said:** no OT row; `docs/deviations.md:298` ("| T362 |")
- **Start from:** `0x4CA4B0`, `DAT_00D93E78`..`DAT_00D93F0C`; render the Safe House desk.
- **Size:** S
- **Status (2026-11-24): traced as far as the exe's tables allow, open piece named** (commit f88ec8e67). The words `0x4CA4B0` stores are not technique words but the shader defines' bits (`USE_RLI1`, `USE_SUN`, `USE_FOG`, `BOX_ENV0` ...): the "Z Color buffer" pass (the mask-`0x20` list, not the mask-`0x40` G-buffer) strips the lighting defines from every draw's key and excludes no technique by them. Whether file 29's technique 0 draws there depends on the pass mask of the technique entries in the draw program, whose writer is not found (`FxDescription_PC.fxd` holds names only): T362 (1).
- **Status (2026-11-24, second look):** `0x5AEF40` is the draw program's constructor (sizes and offsets of its blocks), not the writer of the entries' pass masks; the writer is still not found.
- **Status (2026-11-29): done** (commit `b8aefbac4`). The writer of an entry's pass mask is the base layer method `0x4ED900` (layer vt+`0x18`, called by `0x499C70` for each layer of a part and stored by `0x5ADEA0`): it fills, for each of up to five programs of the layer, the program and the layer's own pass mask (`+0x10`), `0x120` for a SelfIllum layer with state `0x1B` / `0x1A`; `0x5A6EA0` draws an entry when `entry mask & pass mask` is non-zero, so the "Z Color buffer" pass (mask `0x20`) draws the SelfIllum items, depth only (its blend state `0x14` writes no colour), and the G-buffer pass proper (`0x40`) does not. The engine draws them in the Z pass (`Renderer.mm`, `selfIllumGBuffer`'s twin): the screens' depth is in the depth buffer before the lights. What the G-buffer holds under a screen is stale in the exe (nothing clears its targets, FillHole does not reach a pixel with a depth): the engine's is zero [I], T362. T362 (1).

### M023. The shader audit's scope and the render-order readings still inferred

- **Missing:** 1,838 PC cache shader entries were not disassembled and compared; the depth-state word's bits and the draw masks of particles, trails, effects and sprite packs are read as compare and write by guess; LOD use by spot shadows and captures, the material-less meshes' skip and the oriented-box acceptance (`0xB70D30` golden) are unchecked.
- **What a player could notice:** None known; the audit would find or rule out shader differences.
- **Where it is said:** rows OT-0156 (`a-rendering.md:83`), OT-0154 (`a-rendering.md:81`), OT-0155 (`a-rendering.md:82`), OT-0167 (`a-rendering.md:94`), OT-0168 (`a-rendering.md:95`), OT-0169 (`a-rendering.md:96`); first row says: "Audit scope: the 1,838 PC cache shader entries were not disassembled and compared instruction by instruction (only chosen variants, e.g. the five ..."; `docs/formats/shader-audit.md`
- **Start from:** `docs/formats/shader-audit.md` section "Audit scope"; the `0x4ABA00` depth-state table.
- **Size:** L (the audit), S (the rows)

### M024. Player: the run roll, the outfit swap, one-frame input order, cinematic cameras

- **Status:** **Looked at 2026-11-24, not done** (commit 50a50921f): the leftovers are at or below 1e-7, or need the full-suite round, or code the Ghidra database lacks.

- **Missing:** The first-person IK run roll's set arithmetic (`SKL_OwnerRotationSet`, `0x10078E90`) and the later pitch set's order (`0x10079530`); a new copy's outfit from the save's shape (`0x1026D7E0`, `0x1026E7C0`, `0x1027B0D0`) with the rain channels; the GamePad applications testing bindings live before the objects (`0x10001A80`); the four cinematic-camera callers besides the two mirrored setters (`0x102E07D0` / `0x102E0890`).
- **What a player could notice:** Visible, subtle: the first-person view while running; an outfit after a swap; a one-frame input difference.
- **Where it is said:** rows OT-0237 (`a-player-ui.md:25`), OT-0254 (`a-player-ui.md:32`), OT-0290 (`a-player-ui.md:37`), OT-0304 (`a-player-ui.md:39`); first row says: "First-person IK: the run roll's set arithmetic: the DLL sets Spine2's rotation into the skeleton (SKL_OwnerRotationSet, 0x10078E90) and reads ..."; `docs/player.md:511` ("The look (`0x100EFA70`")
- **Start from:** Each row names its addresses; OT-0290 is a full-suite round.
- **Size:** M each

### M025. What flips the on-screen glyphs between keyboard and pad

- **Status:** **Traced again 2026-11-24, blocked on retail check 3.21** (commit a36a504a9): nothing in the exe reads which device was used last.

- **Missing:** The traced rule (`0x101990B0`) is a registered pad whose in-use flag (`DAT_00DF7FD0`) is set; what sets the flag in retail (a stick, a button, a mouse move) is not traced, so ours is a guess.
- **What a player could notice:** Visible: "Press E" against the pad's button picture while both are connected.
- **Where it is said:** rows OT-1218 (`a-player-ui.md:50`); first row says: "What makes the retail game draw the keyboard's keys with a pad connected, and the pad's buttons once the pad is used. The traced rule (`0x101990B0`) ..."; `docs/deviations.md:292` ("| T356 |")
- **Start from:** The writers of `DAT_00DF7FD0` / `0xBB81F0`; also retail check 3.21.
- **Size:** S

### M026. Zombie and weapon leftovers

- **Status:** **Partly 2026-11-24** (commit 50a50921f): OT-1226's water byte has no reader and the holster exit is a single-player no-op; the other rows are untouched.

- **Missing:** Some parameter-10 transitions and class-field branches of the puppet (m_Type, bZombie, Wii U head scales); the weapon's viewport masks (vt+0xA0); where the engine calls the weapon's machine build (vt+0xC, `0x100514A0`); the weapon puppet's movement step (`0x102751C0`); the crosshair's stick from the input map's device; projectile sound kits and visuals (vt+0x64, 0x74, 0x84); the actors' may-think gate (`0x10288E70`); the order of a zombie's water ray against its footsteps; the grab counter's separate input; the voice-kit rank of each zombie sound; the weapon puppet's water test, upgrade visuals and holster exit (`0x10273F90`, `0x10053D30`).
- **What a player could notice:** Mostly order or presentation only; none known to be visible, the water test and holster exit possibly.
- **Where it is said:** rows OT-0326 (`a-enemies-combat.md:8`), OT-0327 (`a-enemies-combat.md:9`), OT-0329 (`a-enemies-combat.md:10`), OT-0330 (`a-enemies-combat.md:11`), OT-0332 (`a-enemies-combat.md:12`), OT-0335 (`a-enemies-combat.md:13`), OT-0340 (`a-enemies-combat.md:14`), OT-0341 (`a-enemies-combat.md:15`), OT-0352 (`a-enemies-combat.md:19`), OT-0353 (`a-enemies-combat.md:20`), OT-1226 (`a-enemies-combat.md:31`); first row says: "BunnyPuppet/BaseEnemy 'some parameter-10 transitions and class-field branches (m_Type, bZombie, Wii U head scales)' and BeforeDestroy_CB / Wii U aim ..."; `engine/src/Rabbids/Weapons/Weapon_Puppet.h:43` ("0x102751C0"); `engine/src/Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h:70` ("aren't mirrored")
- **Start from:** One function diff each against the DLL; `--texts` regress.
- **Size:** S each

### M027. Sound: obstruction path timing, the interrupted-voice gate, the loop flag, multi-player flattening, stop timing

- **Missing:** The exe submits the two path requests and reads them on the next update (`0x5CF760`); the candidate-state gate `0x5C2940` is reduced to a set test; the instance loop flag (+0xC) is not kept; a lingering crossed sound signal's guard is ours; a multi-player's children are flattened into one instance; `System::stop` acts at once where the exe's request runs at the next update (`0x5D5560(2)` / `0x5D5500`).
- **What a player could notice:** Audible, subtle: a sound ends or starts one update early or late; the stop timing re-baselines the sound goldens.
- **Where it is said:** rows OT-0182 (`a-sound-misc.md:53`), OT-0180 (`a-sound-misc.md:59`), OT-0198 (`a-sound-misc.md:67`), OT-0199 (`a-sound-misc.md:68`), OT-0223 (`a-sound-misc.md:81`), OT-0224 (`a-sound-misc.md:82`); first row says: "Obstruction, the part left: the exe submits the two path requests (`0x5CF760`, path vt+`0xC`) and reads them on the next update only when their ..."; `docs/formats/sound.md`
- **Start from:** Do the stop timing (OT-0224) last: it moves the sound baselines in one commit.
- **Size:** S each
- **Status (2026-11-24): partly done.** Done: the stop timing (OT-0224: `System::stop` is the request, `System::stopInstance` runs it at the instance's turn after its own step, as `0x5C24E0` -> `0x5D5500`; the multi-player's group stop already ran at the children's turn of the same update) and, from OT-0223, the multi-player's children made as it starts (a deferred one's in the update that starts it, as `0x5DAED0` -> `0x5DB5A0`), which moves the creation and start draws of every gamecode multi-player play after the frame's other plays. Closed: the loop flag +0xC (OT-0198, moved to b.md: no set instance reads it). Traced, still open, each row says why: OT-0182 (the path request is the Pathfinder's slice `0x416AA0` / `0x416900`, status 2 until the search ends; the slice's budget isn't read), OT-0180 (the gate `0x5C2940` reads the first child instance's state: it needs the children as instances, with the rest of OT-0223), OT-0199 (no guard in the exe because its preparation `0x806040` drops the ended signals each frame for the visible objects; the host's guard stays until M028's visible-only rule), OT-0223 (the children as instances of their own; the exe's instance for a play that can't start).

### M028. Action kit and skeleton: init order, KitMerge, blend and mix visitors, which objects compute

- **Status (2026-11-24, engine side):** **Partly 2026-11-24** (bucket-A engine agent): done: the KitMerge end (OT-0205: the replaced-slot list and the visitor `0xCADE24`, `replacedSlotsVisit`; the 2026-11-10 camera shift does not reproduce, `player_kneel_return` and `player_equip_aim` are identical, the kneel makes no merge) and the weight visitor at the end of `0x77BE50` and `0x77B310` (OT-0204). Traced, not changed: the init order (OT-0173: the order of the two components in the object's file; the walk that calls the kit's vt+`0x24` is not found), the `+0xFD8` bitset (reference counting). Not done, each needs more than a trace: the blend and mix speed visitors `0x7813C0` / `0x77E0E0` (OT-0202: nothing the engine runs reads the speeds they set), the magic box copy (OT-0203), every model's action table (OT-0194, needs the kit worlds of M030), skeletons for visible objects only (OT-0201: it moves every pose read of an unseen object), the skinned hand-over `0x71B220` (OT-0175) and SKL `+0x65`'s reader (OT-0211).

- **Missing:** The action-kit component's (re)init order against the AI instance's (`0x75B7C0` vs `0x7032B0`); the replaced-slot bookkeeping of ACT_KitMerge (`0x857EC0`, `0xB7DBF0`); every model's action table; the blend and mix speed visitors (`0x7813C0`, `0x77E0E0`); the magic box copy; the weight visitor `0xC9DC70`; skeletons computed for unseen objects (the exe: visible ones, `0x63B9C0`); the skinned hand-over (`0x71B220`); SKL +0x65's reader; the KitMerge end (`0x8062D0`).
- **What a player could notice:** Possibly visible in the first frames of poses; the KitMerge end was reverted once because it lowered the first-person camera by 0.21 m for 150 frames (do it last).
- **Where it is said:** rows OT-0173 (`a-sound-misc.md:55`), OT-0206 (`a-sound-misc.md:74`), OT-0179 (`a-sound-misc.md:58`), OT-0194 (`a-sound-misc.md:66`), OT-0201 (`a-sound-misc.md:69`), OT-0202 (`a-sound-misc.md:70`), OT-0203 (`a-sound-misc.md:71`), OT-0204 (`a-sound-misc.md:72`), OT-0175 (`a-sound-misc.md:56`), OT-0211 (`a-sound-misc.md:77`), OT-0205 (`a-sound-misc.md:73`); first row says: "Order of the action-kit component's (re)init (0x75B7C0, when it enters the world) vs the object's AI instances' init (which builds the tree) not ..."; `docs/formats/animation.md:490` ("8. Open questions")
- **Start from:** Component init `0x75B7C0` against the AI reset `0x7032B0` around `0x601E90` / `0x632250`; check with `zd --bone-reads` and the idle/walk goldens.
- **Size:** S to M each

### M029. Events (EVE): optional binding records, trigger stock, the one-cue track

- **Status (2026-11-24, engine side):** **Done 2026-11-24** except one trace: the class-13 loader is `0x774DB0` and the "optional binding records" are the event list's labels (`numLabels`, then `f32_Time`, `u32_ID`, a 32-byte name and `u32_Color` each: OT-0187, OT-0188, T112 retired; `EventComponent::Label`); a one-cue track goes through `0x791060` like the others (OT-0208, T327 (2)). Left: the type-21/22 stock's listeners (OT-0189): `0x463890` is traced as the dispatcher over the listener list (flag `0x100000`, vt+`0x5C`), the registration of the listeners is in undefined code and the host crosses the boundary with a callback (T113 stays).

- **Missing:** The class-13 optional binding records (flags at data +0x16, 44 / 88 / 176 bytes) are skipped by size, their serializer unlocated; the type-21/22 trigger stock's other fields and listeners (`0x463890`) are untraced; a track with a single cue stops without applying it (`0x791060` applies first).
- **What a player could notice:** None known (all 250 shipped files parse; none has a one-cue track per T327).
- **Where it is said:** rows OT-0187 (`a-sound-misc.md:60`), OT-0188 (`a-sound-misc.md:61`), OT-0189 (`a-sound-misc.md:62`), OT-0208 (`a-sound-misc.md:76`); first row says: "EVE class-13 optional binding prefix: the serializer of the three optional fields (flags at data +0x16, 44/88/176 bytes per set bit) has not been ..."; `docs/deviations.md:271` ("| T327 |")
- **Start from:** Find the class-13 serializer beside `0x6FE970` / `0x6FFBF0`.
- **Size:** S

### M030. Host side: kit worlds, loader tables, manager reset order at the area commit, the launch-screen quad

- **Status (2026-11-30, engine-order agent): the commit's order traced, nothing built.** `0x60DE30` (the load's commit, run when the loader is not busy) does, in this order: `0x610AE0` (the change flush: the changes pending are handed to the modifiers first); the unload of the worlds the state drops, `0x610FD0`, which deletes each of their objects at once (`0x6311A0`, through `0x6A23C0`, clearing the owner word `+0x54` of the copies they made, which the next reinit's sweep deletes); when the sector table is dirty (`+0x8B50`) the sectors registered again (`0x6028F0`) and every object queued for the change `0x101` (`0x63C700`, `0x63C690`: its modifiers register again in the new sectors at the next flush); the loader's temporary lists freed; then the adds of the new worlds as a job (`0x60E8A0(0x60E420)`) or the load step (`0x60EF60`), and `0x63C690(0x101)` again. The host's swap (`PlayerSession::levelSwap`) destroys the dropped objects at the next walk of the frame's tail (`Objects::unload`), rebuilds the sector table and places every object again without the `0x101` change, and flushes the pending changes with the frame's own: the order of those three is the exe's to mirror (OT-0191, OT-0192) once a full-suite round is run for it; the early reset of the viewport manager (`0x102E0D30`) is still the host's own.


- **Status (2026-11-24, engine side):** **Partly 2026-11-24:** the launch screen's quad is traced as far as the size and the UVs (OT-0190: rectangle `(0,0)` to `(w', h')`, the fit of `0xBC1F10`, V running against y); the vertex transform, which says whether the black band sits above or below, is not followed, so the host's centred 16:9 viewport stays. Not done: the kit worlds at boot (OT-0046, OT-0048, OT-0170: an L item that changes what every state loads), the loader tables at the commit and the viewport manager's early reset (OT-0191, OT-0192: the order of `0x610FD0` / `0x601880` was not re-traced).

- **Missing:** The exe loads the kit worlds at boot (`0x45B830`); the host takes kit objects in by name and finds a kit model by key but not by a trigger parameter; the PC loader's exact reset order around `0x610FD0` / `0x601880` and the viewport manager's early reset (`0x102E0D30`); loader-table changes at the commit; the launch screen's final UVs (`0x480D90` / `0x48DB00`).
- **What a player could notice:** None in play; the kit objects' jingle (`SND_Seq_ActivateUpgradeWeapon`) was not seen to evaluate headless.
- **Where it is said:** rows OT-0170 (`a-sound-misc.md:54`), OT-0046 (`a-physics-world.md:28`), OT-0048 (`a-physics-world.md:29`), OT-0190 (`a-sound-misc.md:63`), OT-0191 (`a-sound-misc.md:64`), OT-0192 (`a-sound-misc.md:65`); first row says: "The kit worlds' objects other than the ones taken in by name (managers through static instances [I], the sound kit objects `SND_Dialog_Ducking`, ..."; `docs/deviations.md:48` ("| T10 |")
- **Start from:** `0x45B830`, groups `0x7E0D40`.
- **Size:** L (kit worlds), S the rest

### M031. FIRe: number parsing, bounds, the HUD draw target, a font flag, the store count, the timeline queue

- **Status (2026-11-30, engine-order agent): the four stale rows closed, two traces added, nothing built** (docs only; no code changed). OT-0314 (`parseFloat` in the x87's precision: `fire::as::x87::Extended`, `zd_fire --number-check`), OT-0316 (the HUD draws onto the post chain's output target, `0x4C1050`, `0x54D7F0`), OT-0317 (the `.ffd` loader `0xC3D160`, the `.fir` constants) and OT-0319 (the font's `+0x4E`, 0 in the five shipped files) were done by the FIRe rounds of 2026-11-12 and their rows are deleted. The timeline queue (OT-0245): `0xADF2D0` runs a placed sprite's class constructor at once, not queued, when the player's script depth `+0xCBC` is positive (a counter `0xB202D0` raises on entering the action dispatcher and `0xAF4C16` around a script call; the limit 256 is its `cmp 0x100`) and the node's `+0xD4` is -1, and a text field's or button's always; the engine queues every placed clip's: the nine movies draw the same either way (the 120-frame measurement of OT-0245), so it stays [I]. The store count (OT-0293): the gate `+0x4178` is cleared by the Bink player interface's per-frame sweep `0x6AE0D0` (`0x603290`) and set by `0x6AD7F0` / `0x6AD8C0` for a clip opened with flag `0x10`; no shipped opener of one was found (the DLL has no reference to `bink::BinkPlayerInterface`, the event video track goes through `vip::ManagerInterface`, and the two interface globals have no other reader), so the count runs without the gate here as it does in every shipped run found. OT-1206 (the bounds) is not worked.

- **Status (2026-11-24, engine side):** **Not worked 2026-11-24 beyond the rows' own status:** parseFloat (OT-0314), the HUD draw target (OT-0316), font `+0x4E` (OT-0319), `.ffd` loader (OT-0317) and the constructor queue (OT-0245) were closed by the FIRe rounds of 2026-11-12 and only their rows still said PARTLY. Open: the bounds behind `_width` / `_height` (OT-1206: `0xB0C8C0` walks the node chain with the matrices `0xB02EA0` and `0xB0A790` reads shape paths and text runs; it needs the box helpers `0xB034D0`, `0xB0C810` and a golden like `tools/fire_matrix_golden.py`), the STR count's gate (OT-0293: the Bink player's flag `0x10`; no shipped caller found), the ActionScript dispatcher end to end and the untraced natives (OT-0244, OT-0315). No pixel of the nine movies is known to differ.

- **Missing:** `parseFloat` rounds a double where the exe sums digits in x87 extended precision (`0xAF3340`); `_width` / `_height` use the box of four corners (the exe: `0xB0C8C0`, `0xB0A790`); whether the post chain's output is the HUD's draw target (`0x4C1050`) is inferred; font `+0x4E`; the STR count's world gate `+0x4178` (`0x4AAF70`); where a timeline-placed clip's constructor runs and the Startup event (`0xAF5620`); the ActionScript dispatcher (`0xB201F0`) traced end to end; the natives the movies call whose exe code is untraced (Array methods, `Function.call/apply`, `ASSetPropFlags` `0xB30750`); the .ffd font loader.
- **What a player could notice:** None observed: the nine movies compare identical in drawn pixels (OT-0245 measurement).
- **Where it is said:** rows OT-0314 (`a-player-ui.md:43`), OT-1206 (`a-player-ui.md:44`), OT-0316 (`a-player-ui.md:46`), OT-0319 (`a-player-ui.md:48`), OT-0293 (`a-player-ui.md:38`), OT-0245 (`a-player-ui.md:30`), OT-0244 (`a-player-ui.md:29`), OT-0315 (`a-player-ui.md:45`), OT-0317 (`a-player-ui.md:47`); first row says: "parseFloat / decimal ToNumber (0xAF3340) sums digit x 10^k in x87 extended precision; the engine rounds the double the digits give (can differ in the ..."; `docs/formats/fire.md:275`
- **Start from:** Each row names its address; `fire_run_all` as the golden.
- **Size:** S each

### M032. The engine runs every level object (the world chain behind the 47 inert classes)

- **Status (2026-11-24, engine side):** **Closed 2026-11-24 by census** (`tools/level_scripts.py --inert`, [formats/census.md](../formats/census.md) 2.1): 73 objects have only unregistered classes; 57 are named by nothing, 16 by reflected fields of RTS, DRC, label or crystal classes, and the seven that carry a collision, motion or zone are RTS puppets and crates: no shipped script shows or moves an object the engine does not run (OT-0008, OT-0011, OT-0038, OT-0039, OT-0070, OT-0074). Not part of the closure: the per-class box merge and the modifier insertion order (OT-0036, OT-0064).

- **Missing:** The engine takes in only level objects whose AI class the gamecode implements plus zones, events and props; the 47 inert classes' objects and scene-only children (door card lights, a tag) are not in the world; a hit on such a MOTION component returns a component-less stand-in; a box merge of each modifier (`0x631930`), modifier insertion order (`0x631E40`), the on-demand lookup that may take in a placed object, ANI-only objects.
- **What a player could notice:** Visible only where a script shows or moves an object the engine does not run; none found in the shipped data (OT-0010 was closed that way).
- **Where it is said:** rows OT-0008 (`a-physics-world.md:9`), OT-0011 (`a-physics-world.md:12`), OT-0038 (`a-physics-world.md:23`), OT-0039 (`a-physics-world.md:24`), OT-0070 (`a-physics-world.md:36`), OT-0074 (`a-physics-world.md:40`), OT-0036 (`a-physics-world.md:22`), OT-0064 (`a-physics-world.md:33`); first row says: "The engine's world takes in only level objects whose AI class the gamecode implements plus zone/event/prop objects (selective loading); the 47 inert ..."; `docs/deviations.md:60` ("| T22 |")
- **Start from:** The add walk `0x60D560`, the visibility manager's items `0x63F550`; changes what every level state loads: a full-suite round.
- **Size:** L

### M033. Area streaming prefetch

- **Status (2026-11-30): done** (commit 485de4964). The exe's prefetch is the loader's idle walk of the groups the loaded state's tree names at slots 1 to 9 (not 1 to 7: the data goes to 9), traced in [gameplay/flow/streaming.md](../gameplay/flow/streaming.md) 3.1: the set sorted by slot (`0x610CB0`, `0x612850`), the idle step (`0x613C00`: the queue, the loaded list, the cursor), a cycle's reads (the groups' `.wog` files `0x6EC650`, a world's load `0x60E940`, its initialisation `0x60F9B0`, the held list `0x60EB90`), the hand-over with the loader thread (`0x63AE00`, `0x63B230`, the reader callback `0x63AD90`, the busy status `0x60F340` the loading manager waits on), the cache's rules (no byte budget: the trees; `0x610FD0`'s keep) and a request in the middle (`0x614410`). Mirrored in `LyN/World/Prefetch.h` and the window's asynchronous loader (`Host/Tools/Play/PlayerSessionPrefetch.cpp`; T374, `ZD_PREFETCH=0` off); the headless mode's synchronous loads do not prefetch (no idle loader; every baseline is as it was). Not mirrored: the request's reload pass (`+0x4088`), the thread's mutex handshake, the held worlds' objects (T80). Cases `prefetch_plan`, `prefetch_first_visit`. First visit of the Palace's storage room: the worker takes about 280 ms without and about 250 ms with the walk done (most of a load is the host's rebuild of the kept worlds, T80 (2)). What the user can check by stopwatch in the live game: the first visit to a room behind a door (the Safe House's subway, the Palace storage room) after standing a moment in the area, against `ZD_PREFETCH=0`: the difference is some tens of milliseconds in our build; the retail's is not known.

- **Missing:** (done, see the status) Retail prefetches the later slots while the loader is idle, on a loader thread (`0x63AE00` / `0x63B230`).
- **What a player could notice:** Load times (the first visit to an area), nothing else.
- **Where it is said:** rows OT-0061 (`a-physics-world.md:32`); first row says: "Area streaming prefetch missing and native worker/sliced-commit representation (exe loader thread 0x63AE00/0x63B230)"; `docs/levels.md:81` ("prefetch")
- **Start from:** `docs/gameplay/flow/streaming.md` section 4.
- **Size:** L

### M034. The broadphase k-d tree, the proxies' serial order, the DYN's sweep-and-prune pairs

- **Status (2026-11-24, engine side):** **Not done 2026-11-24:** the k-d tree is an L item (ctor `0x8E2610`, split heuristic `0x915E10`, the segment walk `0x913A60`) that reorders which candidate is met first in queries, CCD and overlaps, and the DYN's sweep-and-prune pairs (`0x7B8F60`) replace its sphere test; both change the order of results the text baselines record, so they need their own full-suite round, run alone.

- **Missing:** The k-d tree (ctor `0x8E2610`, split heuristic `0x915E10` not decoded, segment walk `0x913A60`) is not built: the engine tests every body against every proxy; the order in which queries, CCD and overlaps meet candidates differs; the DYN uses every COB overlapping the shapes' spheres, not the sweep-and-prune pairs (`0x7B8F60`).
- **What a player could notice:** Order only: which candidate is met first; no known visible output.
- **Where it is said:** rows OT-0056 (`a-physics-world.md:31`), OT-0024 (`a-physics-world.md:18`), OT-0001 (`a-physics-world.md:7`); first row says: "Broadphase k-d tree (0x8E2610 ctor, split heuristic 0x915E10 not decoded, 0x915BD0/0x911E10/0x916420, segment walk 0x913A60 not transcribed) is not ..."; `docs/formats/motion_library.md:375`
- **Start from:** Build the manager under the emulator with random boxes, as `tools/motion_pairs_golden.py` does; a full-suite round, run alone.
- **Size:** L

### M035. Small traces: point-triangle distance, the .oli loader, variant ids, engine-side reflection

- **Status (2026-11-30, engine-order agent): partly done** (commit 882ebe5ba). Done: the point-triangle distance (OT-0014): `0x407B00` is not a function in Ghidra, so its 583 instructions were disassembled from the file; the engine's Eberly regions were the exe's in its operation order, but the engine answered -FLT_MAX for a collapsed triangle and took the absolute value of the result, where the exe, with its fourth stack argument 0 (the nav mesh's locators `0x429540` and `0x429910`), answers the distance to the point or the longest segment the triangle has collapsed to (`0x40811B` on, through the segment helper `0x406DC0`), 999900032 with it 1 (the radius query `0x42E400`), and returns the sum as it comes; `tools/pilot_edge_golden.py` runs it under Unicorn (1,280 cases, both flag values, collapsed triangles of every kind) and `zd_nav --edge-golden-check` (`nav_edge_geometry`) finds 0 differ. The `.oli` (OT-0016): the class that loads it is not located, but a census of all 2,837 files (`zd_dump --check-text-lines`, regress `text_lines`) found the layout read off the data wrong in two ways, both fixed: the four version 1 lines (`Tuto.txd`) have a 9-byte header, and 240 files give the data section a size that ends before their last 4 to 6 languages ("NOT_LOCALIZED" placeholders; the exe's serializers read the stream through), so the engine had returned nothing for a language past the 26th of those; every line holds 32 languages. The variant ids (OT-0018): every variant of the shipped files is an entry of its own file (270 of 270), so the engine's resolution agrees. Not done: the engine side of reflection (OT-0003, OT-0068, OT-0213, OT-0214): `0x7032B0` calls `0x704790(this, 1)`, which reads the instance's stored `.reflx` through its class's serializer (vt+`0x28`, flags `0xFF`) and then its vt+`0x34`; the engine's instances read their fields once, each where its class chose, so a faithful re-read needs every class's reads gathered into one function first (M to L); the `.rflxi` merge and the unknown hashes are inside that serializer.

- **Status (2026-11-24, engine side):** **Not done 2026-11-24:** the point-triangle distance `0x407B00` is not a function in Ghidra (583 instructions of x87 and SSE) and needs a disassembler and the golden of `tools/pilot_edge_golden.py`; the `.oli` loader and the variant ids (OT-0016, OT-0018) are read through LyN's serializer, whose class is not located; the engine-side reflection: `0x704790` re-reads the instance's stored `.reflx` buffer through the class's serializer (vt+`0x28`, flags `0xFF`) on the AI re-init and `0x7043D0` re-inits it, which is what OT-0068 asks (the re-init returns a changed field to the file's value); the `.rflxi` merge and the unknown hashes (OT-0213, OT-0214) live in that serializer, not traced.

- **Missing:** Point-triangle distance `0x407B00` is not transcribed in the exe's operation order (the engine skips four degenerate triangles of 209,782); the .oli text loader (`0x70A190`) and a text variant's id resolution (`0x6E2950`) are read off the data; the engine-side reflection (class registrator, the .reflx apply over .rflxi, the AI re-init `0x7032B0`) and what a .reflx lacking a field or carrying an unregistered hash does.
- **What a player could notice:** None known.
- **Where it is said:** rows OT-0014 (`a-physics-world.md:15`), OT-0016 (`a-physics-world.md:16`), OT-0018 (`a-physics-world.md:17`), OT-0003 (`a-physics-world.md:8`), OT-0068 (`a-physics-world.md:35`), OT-0213 (`a-sound-misc.md:78`), OT-0214 (`a-sound-misc.md:79`); first row says: "Point-triangle distance 0x407B00: the exe's operation order (Eberly region test) and its degenerate-triangle branch are not transcribed (the engine ..."; `engine/src/Abi/AiModel.h:23` ("applies the instance's values again")
- **Start from:** Each row names its address.
- **Size:** S each; reflection M

### M036. The C4 charge's ghost is never destroyed when the state's worlds are dropped

- **Status:** **Done 2026-11-24** (commit 1639b3b59, [I]: the maker rule covers the init walk; the exe deletes copies at the next load's WOR_Reinit).

- **Missing:** `rabbids::C4_Wall::stateApply` makes the ghost once per load of a state with a C4 wall (the Supermarket's) and nothing destroys it: the destructor only releases the reference and `worldsDrop` drops copies made by the object applying at the time, not copies made in the init walk.
- **What a player could notice:** A leak: 4 KB of heap and 0.14 to 0.38 MiB of GPU memory per Supermarket load.
- **Where it is said:** rows OT-1210 (`a-flow-gpe.md:7`); first row says: "`rabbids::C4_Wall::stateApply` (`init`, `0x10183C90`) makes the charge's ghost (`GPE_C4_WithGhost.obj`, an `OBJ_Duplicate` of `m_C4Obj_Template`) ..."; `docs/performance_report.md:655` ("C4_Wall::stateApply")
- **Start from:** `0x10183C90`, destructor `0x10183B60`; `perf_bench --scene load_loop`. Left for the performance pass by policy.
- **Size:** S

### M037. The shelters' rugs, the flare's colour curves, the weather lists and the effect-runtime umbrella

- **Status:** **Partly 2026-11-24** (commit 38949641b): OT-0121 done (the rugs are applied by `CineEVT_RTC_BuckFG_Shelter`, regress `shelter_rugs`), OT-0138 closed as unreachable (78 instances, no colour curve); OT-0139, OT-0135, OT-0096 and OT-0134 noted, not done.

- **Missing:** `SFX_MaterialSetup` (the rugs, `0x1011ECE0`) is mirrored but no shipped run applies it: the sleep cinematics' event tracks that would are not traced; `GFX_LightAnim`'s colour curves; the weather's list materialisation and third-person rain FX; the order of a zombie's CharacterVFX draws; the EFF type-2 line's vertex variant (`0x52F0B0`); the umbrella row for the effect runtime (kit-template representation, prewarm timing, projector command timing).
- **What a player could notice:** Visible only in a shelter sleep (the rug) and in rare effects; the rest unknown.
- **Where it is said:** rows OT-0121 (`a-rendering.md:51`), OT-0138 (`a-rendering.md:67`), OT-0139 (`a-rendering.md:68`), OT-0135 (`a-rendering.md:64`), OT-0096 (`a-rendering.md:26`), OT-0134 (`a-rendering.md:63`); first row says: "rabbids::SFX_MaterialSetup (the shelters' rugs, 0x1011ECE0) is mirrored but no shipped run applies it: its objects are unapplied at load and only the ..."; `docs/gameplay/weather.md:51` ("Still open")
- **Start from:** OT-0121: trace the sleep cinematic's event list to the apply.
- **Size:** S to M

### M038. The exe's command-line options and the first frame's settings

- **Status (2026-11-24, engine side):** **Done 2026-11-24:** `/fullscreen`, `/res<W>x<H>` and `/vsync` override the profile's display fields after `0x6D81B0` as `0x5FEA10` does (`displayStartOptionsApply`), and the saved vsync is applied from the first frame (`WindowStart::vsync`, `Platform::run`); `zd_dump --check-display-start` pins them. `/nosound` in SLib: traced, flag 2 has no reader in the exe (T359 rewritten: the port's `ZD_NO_SOUND` stays a port feature). `/projectid` selects the project by index (`0x6066B0` -> `0x6E3CA0`); the list's other names were not read and nothing reads the choice.

- **Missing:** The exe's `/fullscreen`, `/res` and `/vsync` (they override the profile) stay ignored and the saved vsync is not applied before the intros; `/nosound`'s effect on SLib (flag 2, `0x5C1C50`) is untraced past "the sound system's modes"; `/projectid` knows one name.
- **What a player could notice:** Only for someone launching with those options.
- **Where it is said:** no OT row; `docs/roadmap.md:84` ("Not done: the exe's `/fullscreen`"); `docs/deviations.md:295` ("| T359 |")
- **Start from:** `0x6D81B0`, `0x45B590`, `0x45B710`; `docs/formats/engine_options.md` section 1.1 and 4.
- **Size:** S

### Quick censuses that may move a B row to A

Each of these 16 rows is filed under B but says in its own evidence "not censused", "unverified" or "census needed". One count each over the shipped data; zero keeps it in B and closes it, a hit makes it an A item (the second column says what to count).

| ID | Row | What to count | With |
|---|---|---|---|
| M039 | OT-0422 (`b.md:11`) | objects with a non-unit scale that call OBJ_PosInitGet | `data_census` |
| M040 | OT-0444 (`b.md:32`) | a floating, repulsive or door zone overlapping a static mesh | `zd_physics --motion-census` / `zone_pairs` |
| M041 | OT-0460 (`b.md:48`) | COB objects destroyed by the data's scripts | script graph |
| M042 | OT-0490 (`b.md:78`) | material index 0xFFFF in `.geo` | `zd_dump` over the shipped `.geo` |
| M043 | OT-0495 (`b.md:83`) | material-animation SplashRabbids layers with refraction, sky, smog or Projector in the G-buffer | list the characters' and weapons' material animations |
| M044 | OT-0537 (`b.md:123`) | zoom blur extended | the 479 `.rdp` |
| M045 | OT-0544 (`b.md:130`) | a shipped caller that sets forward mode (view +0x3E0 = 1) | script graph / DLL scan |
| M046 | OT-0552 (`b.md:138`) | non-trivial play flags of the sound helper's calls | call census |
| M047 | OT-0592 (`b.md:178`) | localizer follow lists (slib::ai +0x9C) | census over the data |
| M048 | OT-0620 (`b.md:205`) | STR_Set3D and viewport 1 or 2 arguments in the script graph | SCR census |
| M049 | OT-0622 (`b.md:207`) | circle and quad touch zones in the GamePad applications | zone census |
| M050 | OT-0652 (`b.md:238`) | whether a PC source reads Struggle's +0x2D20 input | DLL xref |
| M051 | OT-0655 (`b.md:241`) | link actions of non-zombie actors | NAV link crossers by class |
| M052 | OT-0661 (`b.md:247`) | spawner stance-29 scripted-phase entry | trace the entry |
| M053 | OT-0662 (`b.md:248`) | unresolved teleport-point keys | re-measure every shipped key |
| M054 | OT-0693 (`b.md:279`) | script-added inhibition zones | SCR graph census |

## 4. Bucket B: not reachable with the shipped data or code

Each group is a set of rows that share one proof, a census or a documented absence in the shipped data (see [../formats/census.md](../formats/census.md)). They are **safe to close as "not reachable"**: leave the stub or the `LOG_WARN` in the code, put the census as the reason in the spec, and do not raise the row again. Observable effect for all of them: none known, because nothing the game ships reaches them. The proof lines below are the old sweep's ([../marker-sweep.md](../marker-sweep.md) section 3), checked here only for the rows still existing in `docs/open-traces/b.md`; the census counts were not re-run.

| ID | Group | Rows |
|---|---|---:|
| M055 | World, objects, scripts (SCR/STR runtime), render ranks | 32 |
| M056 | MOTION library, DYN, COB, ZDE (shapes, joints, flags, rays no shipped data uses) | 31 |
| M057 | Navigation (Pilot, NAV, NET) and the .nav / geo format fields | 11 |
| M058 | k3d, VFX and data-format fields (materials, effects, particles, geo flags) | 21 |
| M059 | Metal renderer paths the shipped settings never select | 34 |
| M060 | Animation: ACT, Edge, ANI, EVE, SKL, TBL | 19 |
| M061 | Sound: SLib modes, inserts, music transitions, fields | 25 |
| M062 | FIRe, STR, text and Bink (movies and strings no shipped data reaches) | 23 |
| M063 | Zombies, entities, weapons, projectiles: classes and branches nothing in the data spawns | 42 |
| M064 | Script methods and triggers nobody calls | 20 |
| M065 | GPE: doors, ladders, movers, checkpoints, destructibles | 16 |
| M066 | Game flow, managers, music, dialogue: multiplayer, RTS, online and dead-end paths | 27 |
| M067 | DRC (GamePad applications), HUD, scanner loot, mission recap, macro map | 20 |
| M068 | Player: debug flags, versus flags, kick-out and vomit with no writer, second camera | 13 |
| M069 | Character VFX, SFX material setup and the sound helper | 6 |
| M070 | Tools-only and developer features | 1 |
| M071 | Rows added by the 2026-11-16 audit that are B (developer features, non-box sectors, enemy-manager sound instances, online screens, extra micros, localizer modes 5 to 7, latent writers, censuses of .skn and .sld) | 13 |

### M055. World, objects, scripts (SCR/STR runtime), render ranks

- **Proof (quoted from the old sweep):** census.md 1 (169 methods named by the data, 6,600 calls: 0 base-class walks, 0 trigger on a derived class, the unbound list empty), census.md 5 (the 149 shipped library procedures hold no wait or aliasing case), census.md 7.2 (volumes: occluder 11, effect 2, FIRe 1 of 39,268 sector-mask objects), 0 `.swp` of 213,235 resources (OT-0465, OT-0482), 159 SCR opcodes with no SF_* / PHOTO_* (OT-0458), the 23 shipped instance graphs hold no rule with group != 0xFFFF (OT-0456), `data_census groups` (804 objects, OT-0037 / OT-0042), shipped keys all resolve.
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0418 (b:7), OT-0419 (b:8), OT-0421 (b:10), OT-0423 (b:12), OT-0428 (b:17), OT-0446 (b:34), OT-0448 (b:36), OT-0449 (b:37), OT-0450 (b:38), OT-0451 (b:39), OT-0452 (b:40), OT-0453 (b:41), OT-0454 (b:42), OT-0455 (b:43), OT-0456 (b:44), OT-0458 (b:46), OT-0459 (b:47), OT-0461 (b:49), OT-0462 (b:50), OT-0465 (b:53), OT-0466 (b:54), OT-0469 (b:57), OT-0470 (b:58), OT-0482 (b:70), OT-0485 (b:73), OT-0486 (b:74), OT-0487 (b:75), OT-0584 (b:170), OT-0021 (b:330), OT-0022 (b:331), OT-0042 (b:333), OT-0060 (b:343)

### M056. MOTION library, DYN, COB, ZDE (shapes, joints, flags, rays no shipped data uses)

- **Proof (quoted from the old sweep):** no shipped `.mtn` has library type 7 (heightfield), a 6-DOF joint, body flag 0x1000 (0 of the shipped bodies, `zd_physics --motion-census`), callback constraints or an actions tree (T54, motion_library.md); `data_census dynamics` (11 `.dyn` files, 16 shapes, all spheres; no flag 2, no off-axis shape); the DLL makes 0 calls of `RAY_Async*` or the reaper casts (physics.md A.5); material 18 (damage) is on no collision geometry (OT-0467, OT-0468, OT-0670); no COB object has control 0x20000000 (OT-0460); no zone lacks an object (OT-0464). OT-0444 needs the census named in 3.2.
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0429 (b:18), OT-0430 (b:19), OT-0431 (b:20), OT-0432 (b:21), OT-0434 (b:22), OT-0435 (b:23), OT-0436 (b:24), OT-0437 (b:25), OT-0438 (b:26), OT-0439 (b:27), OT-0440 (b:28), OT-0441 (b:29), OT-0442 (b:30), OT-0443 (b:31), OT-0445 (b:33), OT-0463 (b:51), OT-0464 (b:52), OT-0467 (b:55), OT-0468 (b:56), OT-0471 (b:59), OT-0472 (b:60), OT-0476 (b:64), OT-0477 (b:65), OT-0478 (b:66), OT-0479 (b:67), OT-0481 (b:69), OT-0483 (b:71), OT-0484 (b:72), OT-0051 (b:334), OT-0052 (b:335), OT-0054 (b:351)

### M057. Navigation (Pilot, NAV, NET) and the .nav / geo format fields

- **Proof (quoted from the old sweep):** nav.md 6.3 (the only tie), 6.4, 205 (audit NAV-06: no shipped file reaches a different result), the data's links are on one mesh each (OT-0575), the DLL never requests the path cost filter 0xBD3620 (known-bugs #44), nothing shipped asks the three NETs for a route (campaign.md 4; OT-0447), all navmesh owners are static and unparented (OT-0457).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0424 (b:13), OT-0425 (b:14), OT-0426 (b:15), OT-0427 (b:16), OT-0447 (b:35), OT-0457 (b:45), OT-0473 (b:61), OT-0474 (b:62), OT-0475 (b:63), OT-0575 (b:161), OT-0576 (b:162)

### M058. k3d, VFX and data-format fields (materials, effects, particles, geo flags)

- **Proof (quoted from the old sweep):** census.md 7.2 and 3; vfx.md:172 ('unused by the data': speed types 8-0xC, adopting a parent, trails, rotation slots 9-15, constraint types 8/10/13); render_order.md:107-108 (no store of draw-mask bits 0x800 / 0x1000 in the exe), all shipped `.vii` have no sorting plane (OT-0545); SinusScale and PixelLitTransparency are in no drawn shipped part (OT-0527, OT-0546); the render-parameter block of view 0 only (OT-0503).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0480 (b:68), OT-0583 (b:169), OT-0492 (b:80), OT-0494 (b:82), OT-0497 (b:85), OT-0499 (b:87), OT-0503 (b:91), OT-0513 (b:100), OT-0515 (b:102), OT-0523 (b:110), OT-0527 (b:114), OT-0531 (b:117), OT-0533 (b:119), OT-0534 (b:120), OT-0536 (b:122), OT-0545 (b:131), OT-0546 (b:132), OT-0548 (b:134), OT-0549 (b:135), OT-0550 (b:136)
- **Rows no longer present in the tables** (closed or renumbered since): OT-0530

### M059. Metal renderer paths the shipped settings never select

- **Proof (quoted from the old sweep):** forward `USE_SUN` / `USE_SUN_SHADOW` is deferred only (only SUN_Thunder renders, and it is not in the forward list; OT-0507, OT-0508, OT-0520, OT-0521, OT-0547 are one item); post slots 9, 10, 12, 13 are 0 of 479 `.rdp` (OT-0540); zoom blur extended and shake are used by no setting (known-bugs #9; OT-0537, OT-0538); all 420 live shadowed spots have flag 0x800000 (OT-0526); no shipped planar mapper 0 has a normal map (OT-0528); no run-time object's material has the extra lists (OT-0488); box lights (type 5) have no live census (OT-0519, OT-0525). Unproven census: OT-0490, OT-0495, OT-0537, OT-0544 (see B?).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0488 (b:76), OT-0489 (b:77), OT-0493 (b:81), OT-0498 (b:86), OT-0505 (b:93), OT-0506 (b:94), OT-0507 (b:95), OT-0508 (b:96), OT-0509 (b:97), OT-0510 (b:98), OT-0512 (b:99), OT-0514 (b:101), OT-0516 (b:103), OT-0517 (b:104), OT-0518 (b:105), OT-0519 (b:106), OT-0520 (b:107), OT-0521 (b:108), OT-0522 (b:109), OT-0524 (b:111), OT-0525 (b:112), OT-0526 (b:113), OT-0528 (b:115), OT-0529 (b:116), OT-0535 (b:121), OT-0538 (b:124), OT-0539 (b:125), OT-0540 (b:126), OT-0541 (b:127), OT-0542 (b:128), OT-0543 (b:129), OT-0547 (b:133)
- **Rows no longer present in the tables** (closed or renumbered since): OT-0511, OT-0131

### M060. Animation: ACT, Edge, ANI, EVE, SKL, TBL

- **Proof (quoted from the old sweep):** census.md 3: 18 shipped `.ani` with no event list and no flag 0x20000 (OT-0560, OT-0561); 0 nodes of types 7, 9, 10, 8 in the 1,695 `.act` (OT-0579); 212 mixes all mode 0, flags 0, lead -1 (OT-0581); Edge bit-packed channels 0, user channels 0 (OT-0580); all 48 shipped EVE parameter tracks are float (OT-0564); all 250 `.tre` files parse (OT-0594); the only version-32 `.trl` has no used tracks (OT-0578).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0553 (b:139), OT-0554 (b:140), OT-0555 (b:141), OT-0556 (b:142), OT-0560 (b:146), OT-0561 (b:147), OT-0562 (b:148), OT-0563 (b:149), OT-0564 (b:150), OT-0569 (b:155), OT-0577 (b:163), OT-0578 (b:164), OT-0579 (b:165), OT-0580 (b:166), OT-0581 (b:167), OT-0582 (b:168), OT-0593 (b:179), OT-0594 (b:180), OT-0596 (b:182)

### M061. Sound: SLib modes, inserts, music transitions, fields

- **Proof (quoted from the old sweep):** `zd_sound --scan-modes`: shipped sets use modes 0..7 only (OT-0570, OT-0571); `zd_sound --scan-census`: types 7, 25, 28 inserts are in no set (OT-0217), the masked pan forms are in none (OT-0227), 2 kits have limit kind 2 (OT-0193, mirrored since OT-0200), all 5 random multi-players ignore the no-repeat depth (OT-0228); none of `ZombiU_Musics.sld`'s 42 transitions has `u_ModeStop`, an aux punch curve or mode 1 (OT-0565-0568, OT-0587, OT-0588, OT-0591); the binds' flags are 0 or 2 in all 14,700 (OT-0590); `zd_sound --scan-aux` (OT-0226 rest). Unproven: OT-0552 (play flags) and OT-0592 (follow-list census). OT-0589 and the bed positions of OT-0574 are dormant in the data.
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0557 (b:143), OT-0558 (b:144), OT-0559 (b:145), OT-0565 (b:151), OT-0566 (b:152), OT-0567 (b:153), OT-0568 (b:154), OT-0570 (b:156), OT-0571 (b:157), OT-0572 (b:158), OT-0573 (b:159), OT-0574 (b:160), OT-0585 (b:171), OT-0587 (b:173), OT-0588 (b:174), OT-0589 (b:175), OT-0590 (b:176), OT-0591 (b:177), OT-0193 (b:340), OT-0219 (b:341), OT-0228 (b:342), OT-0220 (b:349), OT-0226 (b:350), OT-0217 (a-sound-misc:80), OT-0227 (a-sound-misc:83)

### M062. FIRe, STR, text and Bink (movies and strings no shipped data reaches)

- **Proof (quoted from the old sweep):** fire.md 2.1, 2.3, 8.10: none of the nine movies sets flag 0x80 (the AA fringe, OT-0313, OT-0601), calls Try / Throw / With / Call / GetURL or the drawing API (103 runtimes, OT-0642, OT-0644), uses atlas tags 244/247/248/252/253 (OT-0646) or blend modes other than normal and multiply (OT-0647); the shipped movies call one fscommand2 (`Send`, 7 sites, OT-0638); the six STR_Set3D words occur only in unreached rules (OT-0621; T109); `0xAC2040` gives every movie flags 0x511 so the Startup event is never sent (OT-1205); Bink tracks 1-3 are absent from every shipped file (OT-0595).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0601 (b:187), OT-0602 (b:188), OT-0603 (b:189), OT-0604 (b:190), OT-0605 (b:191), OT-0606 (b:192), OT-0608 (b:194), OT-0619 (b:204), OT-0621 (b:206), OT-0632 (b:217), OT-0637 (b:222), OT-0638 (b:223), OT-0640 (b:225), OT-0641 (b:226), OT-0642 (b:227), OT-1205 (b:228), OT-0643 (b:229), OT-0644 (b:230), OT-0645 (b:231), OT-0646 (b:232), OT-0647 (b:233), OT-0313 (a-player-ui:42), OT-0595 (b:181)

### M063. Zombies, entities, weapons, projectiles: classes and branches nothing in the data spawns

- **Proof (quoted from the old sweep):** zombies.md 11 and 'Left open': no spawner has `m_Tank`, no spitter dying zone, no electrified paf (0x400) in any `m_EffectsType`, no Collector / GruntV2 / AI_WolfTrap instance (OT-0679, OT-0686), no Wii U head scale (game flags 6 and 12 never set); `data_census steering`: STEERING_SPEED_MAX_RUN_CURVE is 0 in every puppet (OT-0355); the 68 scripted phases' wait anims hold no 0x4000008 (OT-0654, OT-0661); material 18 on no geometry (OT-0670); no shipped action lacks SnapBox1 (OT-0651); fall-kill planes audited absent (OT-0678). Unproven: OT-0652, OT-0655, OT-0661's stance-29 entry, OT-0662 (see B?).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0648 (b:234), OT-0649 (b:235), OT-0650 (b:236), OT-0651 (b:237), OT-0653 (b:239), OT-0654 (b:240), OT-0656 (b:242), OT-0657 (b:243), OT-0658 (b:244), OT-0659 (b:245), OT-0660 (b:246), OT-0663 (b:249), OT-0664 (b:250), OT-0665 (b:251), OT-0666 (b:252), OT-0667 (b:253), OT-0668 (b:254), OT-0669 (b:255), OT-0670 (b:256), OT-0671 (b:257), OT-0672 (b:258), OT-0673 (b:259), OT-0674 (b:260), OT-0675 (b:261), OT-0676 (b:262), OT-0677 (b:263), OT-0678 (b:264), OT-0679 (b:265), OT-0680 (b:266), OT-0681 (b:267), OT-0682 (b:268), OT-0683 (b:269), OT-0684 (b:270), OT-0685 (b:271), OT-0686 (b:272), OT-0687 (b:273), OT-0688 (b:274), OT-0689 (b:275), OT-0323 (b:336), OT-0324 (b:337), OT-0328 (b:338), OT-0355 (b:339)

### M064. Script methods and triggers nobody calls

- **Proof (quoted from the old sweep):** census.md 1 (169 methods, 6,600 calls: none targets these); `tools/check_pad_methods.py` (OT-0731); `git grep ExitDoorPicking` finds only docs (OT-0724); no shipped object names Exec_ActivatorEventDRCUnlockDoorPlaceholder (OT-0729, OT-0730); all six SendPaf calls are mode 2 (OT-0721); all 200 shipped ActivatorEvents have fade way 0 (OT-0743); the play flags' extra bits are an uninitialised stack word (OT-0374).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0694 (b:280), OT-0695 (b:281), OT-0704 (b:290), OT-0705 (b:291), OT-0718 (b:304), OT-0720 (b:306), OT-0721 (b:307), OT-0722 (b:308), OT-0723 (b:309), OT-0724 (b:310), OT-0725 (b:311), OT-0726 (b:312), OT-0727 (b:313), OT-0729 (b:315), OT-0730 (b:316), OT-0731 (b:317), OT-0741 (b:326), OT-0742 (b:327), OT-0743 (b:328), OT-0374 (b:346)

### M065. GPE: doors, ladders, movers, checkpoints, destructibles

- **Proof (quoted from the old sweep):** mover.md ([V, tools/data_census.py]: nothing calls Test_IsMoving, Test_IsAtHalfCycle, Exec_HideObjectMover; 104 shipped instances all default direction; no endless reach); no shipped GPE_Destructible_Gen uses the push-only kick prompt or a dust with a GRP modifier (OT-0716, OT-0717, OT-0735); no trigger names Door CallbackPaf (OT-0412, OT-0697); versus-only entity-list removal (OT-0714); census of the instance triggers (6,493 objects) aimed at the commode doors (OT-0406, in the closed log).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0690 (b:276), OT-0691 (b:277), OT-0696 (b:282), OT-0697 (b:283), OT-0701 (b:287), OT-0707 (b:293), OT-0714 (b:300), OT-0716 (b:302), OT-0717 (b:303), OT-0719 (b:305), OT-0733 (b:319), OT-0735 (b:320), OT-0737 (b:322), OT-0738 (b:323), OT-0739 (b:324), OT-0412 (b:348)

### M066. Game flow, managers, music, dialogue: multiplayer, RTS, online and dead-end paths

- **Proof (quoted from the old sweep):** census.md 2.1 / 2.3 (multiplayer, versus and RTS classes are never instantiated; APPPaintSpray 28 and APPOnline 31 are reached only by the unreachable player behaviours 0x54 / 0x5E); the 74 MapOverwriter modifiers (`m_LifePool` set in 1, `m_MapType` in 3, `m_EnemyManager_IsUsed` in 5 of which 4 are dev maps: OT-0367, OT-0411); the cadavers list is cut to 8 each pass (OT-0365); the sniper app's group 0 cannot hold the Start path (OT-0706); 29 shipped music-player methods the gamecode does not register fail where the exe has a method (OT-0712: [I], unproven which).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0504 (b:92), OT-0625 (b:210), OT-0633 (b:218), OT-0692 (b:278), OT-0698 (b:284), OT-0699 (b:285), OT-0700 (b:286), OT-0702 (b:288), OT-0703 (b:289), OT-0706 (b:292), OT-0708 (b:294), OT-0709 (b:295), OT-0710 (b:296), OT-0711 (b:297), OT-0712 (b:298), OT-0713 (b:299), OT-0715 (b:301), OT-0728 (b:314), OT-0732 (b:318), OT-0736 (b:321), OT-0740 (b:325), OT-0744 (b:329), OT-0365 (b:344), OT-0367 (b:345), OT-0411 (b:347), OT-0420 (b:9), OT-0551 (b:137)

### M067. DRC (GamePad applications), HUD, scanner loot, mission recap, macro map

- **Proof (quoted from the old sweep):** census (`check_player_ui.py`, case `player_ui_census`): the 14 type-0x4B pickables all have m_messageLdType 2 (OT-0270); the loot sequence belongs to the one scanner pickable of type 0xB that needs the Ubisoft rendezvous service (OT-0269, OT-0610); power-up prefabs 209/210 appear only in the kit and no loot list names them (OT-0311); the minimap's delayed floor reveal is never entered in the PC DLL (OT-0288 = OT-0301); no PC code appends to the gland list (OT-0635); OT-0626 / OT-0628 / OT-0629 are out-of-bounds writes no legitimate save or data reaches.
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0607 (b:193), OT-0610 (b:196), OT-0616 (b:201), OT-0617 (b:202), OT-0618 (b:203), OT-0623 (b:208), OT-0624 (b:209), OT-0626 (b:211), OT-0627 (b:212), OT-0628 (b:213), OT-0629 (b:214), OT-0630 (b:215), OT-0635 (b:220), OT-0639 (b:224), OT-0037 (b:332), OT-0288 (b:352), OT-0301 (b:353), OT-0269 (a-player-ui:35), OT-0270 (a-player-ui:36), OT-0311 (a-player-ui:41)

### M068. Player: debug flags, versus flags, kick-out and vomit with no writer, second camera

- **Proof (quoted from the old sweep):** DLL scans 2026-11-10 (the flag writers are absent: stamina flags +0x1074 and bit 6, front kick +0xE20, vomit +0x32C, aim-assist gate +0x33A8 bit 14); the move/rotation/view CalibrationCurve is 0 in all 9 fields of PC_Actor.obj (OT-0238; `player_ui_census`); `Exec_StartRumble` is called by no shipped script (OT-0614); no shipped application uses circle or quad touch zones is stated but not censused (OT-0622, see B?).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0597 (b:183), OT-0598 (b:184), OT-0599 (b:185), OT-0600 (b:186), OT-0609 (b:195), OT-0611 (b:197), OT-0612 (b:198), OT-0614 (b:199), OT-0615 (b:200), OT-0631 (b:216), OT-0634 (b:219), OT-0636 (b:221), OT-0238 (a-player-ui:26)

### M069. Character VFX, SFX material setup and the sound helper

- **Proof (quoted from the old sweep):** gore.md 7.3 (`MATANIM_AddHole` is empty on PC); no state produces the electrified flag (T65; nothing in the data sends paf 0x400); `GFX_LightAnim`'s colour curve has no shipped user (OT-0502); no reader of the `m_MatAnimId_*` fields (OT-0532); single-player has one viewport so play-once equals the game's (OT-0552, play flags unproven).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0491 (b:79), OT-0496 (b:84), OT-0500 (b:88), OT-0501 (b:89), OT-0502 (b:90), OT-0532 (b:118)

### M070. Tools-only and developer features

- **Proof (quoted from the old sweep):** `m_CheatMode_Invisible` is read only by the debug menu and has no DLL counterpart for `notarget` (census.md 6, TLS-01).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-0586 (b:172)

### M071. Rows added by the 2026-11-16 audit that are B (developer features, non-box sectors, enemy-manager sound instances, online screens, extra micros, localizer modes 5 to 7, latent writers, censuses of .skn and .sld)

- **Proof (quoted from the old sweep):** docs/after-finishing/untraced-audit.md section 3 gives each its proof: OT-1225 (the Actor's six effect records are written only by GenericEnemy_Actor, which no data instances), OT-1229 and OT-1240 (censuses of the shipped .skn and .sld files), OT-1230 to OT-1233 (leaf notes with no caller in the data), OT-1234 to OT-1239 (the marker sweep's N-B-01 to N-B-06, each with its proof in docs/marker-sweep.md section 3.4).
- **Rows** (file without `.md`, in `docs/open-traces/`, and line): OT-1225 (b:374), OT-1229 (b:361), OT-1230 (b:362), OT-1231 (b:363), OT-1232 (b:364), OT-1233 (b:365), OT-1234 (b:366), OT-1235 (b:367), OT-1236 (b:368), OT-1237 (b:369), OT-1238 (b:370), OT-1239 (b:371), OT-1240 (b:372)

## 5. Bucket C: needs a retail check by the user

111 checks. The walk-through with the steps for every one is [../retail-checklist.md](../retail-checklist.md) (13 sittings in story order); this section adds a **confidence rating** to each: how sure we are that what our game does now already equals retail, from how well it is traced and what evidence we have. **HIGH**: traced from the exe or DLL, or taken from the data, so the check is a formality. **MEDIUM**: partly traced, or a sound inference. **LOW**: nothing to go off, a guess or an unknown. The ratings are mine, from the checklist text and the rows it settles; they are an estimate, not a measurement. Sorted LOW first; the user checks only the LOW ones.

**26 LOW, 69 MEDIUM, 16 HIGH.** The numbers are the checklist's sitting and item (`5.1` is sitting 5, item 1); `N1` to `N3` are retail checks written after the checklist, from [../roadmap.md](../roadmap.md).

| ID | Check | Item | Rating | Evidence |
|---|---|---|---|---|
| M072 | 2.14 | The walking speed (`docs/retail-checklist.md:203`) | LOW | The traced flag gives about 3.3 m/s against the settings' 3.0, so either something clears the flag that the trace missed or the flag is right; ours keeps it off by default. |
| M073 | 6.1 | Does a dead carrier keep its green glow after the scanner closes? (`docs/retail-checklist.md:452`) | LOW | The DLL clears the carriers' glow only on live zombies, but the user has never seen the glow in retail, so ours follows the user's observation against the code (deviation 12). |
| M074 | 6.2 | The minimap's brightness and the icons' lag (`docs/retail-checklist.md:457`) | LOW | Our minimap plan reads about twice as bright as the retail photos for a cause nobody found (OT-0137). |
| M075 | 5.1 | The lockpick: the dots and the pad (`docs/retail-checklist.md:380`) | LOW | Ours deliberately differs from the traced exe rule for the dots (deviation 13, the user's request) and nobody has seen retail's second door. |
| M076 | 5.10 | The glow of lamp bulbs (LDR bloom) (`docs/retail-checklist.md:431`) | LOW | Whether retail draws a halo round bulbs is unknown and the bloom multiplier is inferred (OT-1212). |
| M077 | 10.4 | The church's lights at night (`docs/retail-checklist.md:665`) | LOW | The same unknown as 5.10: whether retail's LDR bloom shows at all. |
| M078 | 1.4 | Which keys drive the menus; the menus' click areas (`docs/retail-checklist.md:103`) | LOW | Ours accepts only Return, keypad Enter, Esc, the arrows and Delete in the menus, while the DLL's second key set (W S A D, Space, Q, E) may be real; nothing says which. |
| M079 | 2.9 | Workbench and the CCTV app (`docs/retail-checklist.md:178`) | LOW | Ours has no workbench sound and a stand-in pointer animation (T271, T286, T321); nothing was traced to say what retail does. |
| M080 | 2.11 | The Safe House's sound (`docs/retail-checklist.md:188`) | LOW | The reverb is our delay and comb model standing in for XAudio2's, set by ear to +10 dB (deviation 25), with no capture of retail to compare. |
| M081 | 3.2 | Field of view, mouse, vault, camera height, shakes (`docs/retail-checklist.md:221`) | LOW | Field of view, mouse sensitivity, vault landing and the kneel's eye height are unmeasured numbers, and the kneel height has already been guessed twice (0.6736 m, a reverted 0.8867 m). |
| M082 | 3.12 | The crossbow's bolt (`docs/retail-checklist.md:272`) | LOW | An intermittent live report we cannot reproduce: ours keeps the bolt in every corpse we checked. |
| M083 | 3.17 | Distance, particles, arms in the dark, heads at doorways (`docs/retail-checklist.md:298`) | LOW | Culling by a sphere instead of the exe's volume, the arms' darkness and the heads-at-doorways case are all inferences with no retail look. |
| M084 | 3.21 | Which device's glyphs show (a pad plugged in) (`docs/retail-checklist.md:324`) | LOW | The device rule is the exe's but what flips it between keyboard and pad is a guess (T356's "guessed" list). |
| M085 | 4.1 | The hanged corpse and the loot stall (`docs/retail-checklist.md:335`) | LOW | The original's bug is reproduced from the DLL (known-bugs #257) but the user's live stalls have no found cause, and our guard is off by default. |
| M086 | 5.3 | Thunder: flash against sound (`docs/retail-checklist.md:390`) | LOW | The foley loss during thunder has no found cause and the strike's cascade edges are untraced. |
| M087 | 5.7 | Water: surface, flicker, splash, ripples, the crypt's beam (`docs/retail-checklist.md:411`) | LOW | The water equations were checked yet a flicker remains unexplained, and the splash owner and the ripple clean-up are inferred (#189, #192). |
| M088 | 5.9 | Colour, sky and lens flare against a PC screenshot (`docs/retail-checklist.md:426`) | LOW | The smog scale and the lens dirt's restore are values tuned by eye against one screenshot. |
| M089 | 7.4 | First-person arms in dark areas (`docs/retail-checklist.md:536`) | LOW | How dark the arms get depends on the lighting reset the exe does at a cinematic's start, which three traces failed to find (T360). |
| M090 | 7.6 | The M08 route that skipped the objective (`docs/retail-checklist.md:546`) | LOW | A live report whose route (which one skipped the objective) is unknown. |
| M091 | 8.4 | The catacombs' crawler and the nerve-centre bell (`docs/retail-checklist.md:582`) | LOW | Ours plays no stinger where the exe-derived expectation says one plays, so our sector rule is probably wrong (T333). |
| M092 | 8.5 | Footsteps in the Front Swamp's SAS1 room (`docs/retail-checklist.md:587`) | LOW | The first room's floor has no surface, and "keep the last one" (gravel) is our guess (known-bugs #244). |
| M093 | 8.7 | The helicopter on the Tower's roof (`docs/retail-checklist.md:597`) | LOW | A live report (the Tower helicopter at arrival) never reproduced here. |
| M094 | 9.6 | The Nursery: nav, sound, the scanner and the fall (`docs/retail-checklist.md:634`) | LOW | The fall's planks and plaster are not drawn in ours and the exe's route that shows them is untraced (OT-1213); the interior nav owner is also inferred. |
| M095 | 10.6 | Back at the church between the Circus and mission 15: the crowd and the Prepper (`docs/retail-checklist.md:675`) | LOW | Whether the arena crowd's emitters stay on in retail's mission-14 states is unknown; ours leaves them on. |
| M096 | 13.3 | John Doe's corpse after a round trip (`docs/retail-checklist.md:738`) | LOW | A live report on the user's build that has never been reproduced. |
| M097 | N1 | Decals flicker as the camera angle changes (live report 2026-11-18) (`docs/roadmap.md:80`) | LOW | A live report of decals flickering with the camera angle, investigated 2026-11-23 and not reproduced; nothing in the exe explains it. |
| M098 | 1.1 | A window that is not 16:9 (`docs/retail-checklist.md:88`) | MEDIUM | The viewport fit and the bar colour are the exe's (the 16:9 viewport `0x48D2D0`, roadmap row "UI doesn't fill the window"); the bars during the logos and the minimap rectangle's place are inferred. |
| M099 | 1.2 | Boot logos and the launch screen (`docs/retail-checklist.md:93`) | MEDIUM | The logo films and their sound come from the data; the launch screen's fit and its flipped coordinates are inferred from the asset (T114 [I]). |
| M100 | 1.5 | A clean install's settings, the pad's values and the display options (`docs/retail-checklist.md:108`) | MEDIUM | The 132 default PC bindings are read from the data; treating an all-zero binding array as "missing" is our inference. |
| M101 | 2.2 | The first banners, the objective lights, the Prepper's lines (`docs/retail-checklist.md:124`) | MEDIUM | The banners and tutorials are traced; the first-arrival spawner count is a census (21 of 34) and the "lost" Prepper lines rest on an inference about an empty trigger. |
| M102 | 2.3 | A zombie loses you round a corner; noise radius; crawl; one attacker (`docs/retail-checklist.md:129`) | MEDIUM | The timers and radii are read from the DLL; the panel's sight line (T22) and one sub-item are open. |
| M103 | 2.4 | A ladder with a zombie behind you (`docs/retail-checklist.md:141`) | MEDIUM | The ladder follower and exit placement are traced (T280); where retail zombies climb is unverified. |
| M104 | 2.5 | Bodies and props: the subway at the start (`docs/retail-checklist.md:146`) | MEDIUM | The physics is bit-exact against the exe's library; how the bodies settle and slide is only seen in ours. |
| M105 | 2.6 | Torch volumes, a shadow through a spot, bullet trails (`docs/retail-checklist.md:156`) | MEDIUM | No script links the torch to those volumes (census), but the spot shadow's refresh and the unapplied trail header are inferred (T26 (2), T317 (4)). |
| M106 | 2.7 | The Safe House's doors, shutters and keycards (`docs/retail-checklist.md:164`) | MEDIUM | Prompt texts and door rules are traced; the lone-player and carried-with-the-door outcomes are inferred (OT-0468). |
| M107 | 2.8 | Sleeping: the mine beside the bed, planks, the saving screen, the shelf (`docs/retail-checklist.md:173`) | MEDIUM | The mine timing and the plank save bit are traced (library step, known-bugs #148); the landing sound at the shelf is a guess about an 11 mm gap. |
| M108 | 2.10 | Death and rebirth (`docs/retail-checklist.md:183`) | MEDIUM | The death and rebirth flow is traced; the loading camera's one-frame hold is inferred (T103). |
| M109 | 2.12 | Animals: the Safe House can rat (`docs/retail-checklist.md:193`) | MEDIUM | The rat is a traced cinematic prop driven by event tracks; the bat-and-kick rule is from data. |
| M110 | 2.13 | Finishing a sleeper, and looting from both sides (`docs/retail-checklist.md:198`) | MEDIUM | The kick and loot gates are traced; the capsule height (0.43 m) is read from the data. |
| M111 | 3.1 | The shove, the aim while running, and the U-turn (`docs/retail-checklist.md:216`) | MEDIUM | The short-press binding is traced from the DLL; the forced run against the aim and the GamePad touch conditions are inferred. |
| M112 | 3.3 | Animation signals: ladder rumble, bite spray, grenade hand, no grabs during a push (`docs/retail-checklist.md:226`) | MEDIUM | The signals are read from the animation data; whether retail varies the reaction's end is untested. |
| M113 | 3.4 | The torch's shadows and its scripted modes (`docs/retail-checklist.md:231`) | MEDIUM | The torch modes are traced; whether weapons cast shadows into the beam (their draw masks) was not checked. |
| M114 | 3.5 | The sniper scope on a pad; the extraction approach (`docs/retail-checklist.md:236`) | MEDIUM | The scope coefficients come from the reflection data; the extraction approach is inferred (T279). |
| M115 | 3.6 | Pickups, gauges and prompts; the stamina breath (`docs/retail-checklist.md:241`) | MEDIUM | Prompt wording is from the data; the stamina breath as one loop take is an inference. |
| M116 | 3.8 | Impacts, how zombies react to a shot, how many shots kill (`docs/retail-checklist.md:253`) | MEDIUM | Impact and damage tables are traced; the hearing rule and the 19 to 20 hole limit are partly inferred. |
| M117 | 3.9 | Thrown things: grenade, flare, molotov, mine (`docs/retail-checklist.md:258`) | MEDIUM | The throw physics is bit-exact against the exe's CCD; the flare's brightness is inferred. |
| M118 | 3.11 | Gore (`docs/retail-checklist.md:268`) | MEDIUM | The gore code is traced but some draw-order details are inferred (OT-0135). |
| M119 | 3.13 | The backpack while a zombie chases you; Esc with the backpack open (`docs/retail-checklist.md:277`) | MEDIUM | The alert behaviour and the Esc rule are traced; some inventory-application code may be GamePad-only. |
| M120 | 3.14 | Positioned sounds: the pan matrix and what a wall or a door does (`docs/retail-checklist.md:284`) | MEDIUM | The pan and obstruction rules are traced in SLib; the final mixing is the host's, not XAudio2's. |
| M121 | 3.15 | Dialogue ducking, a burst of shots, a horde's voices, the pause fade (`docs/retail-checklist.md:289`) | MEDIUM | The ducking numbers and the pause fade table come from the sound audit's traces (SA-001, SA-023); nothing was heard against retail. |
| M122 | 3.18 | Skin tones and outfits (also in the Palace and the bunker) (`docs/retail-checklist.md:309`) | MEDIUM | The skin-set pick is traced; stained default materials on some characters were not compared. |
| M123 | 4.2 | Walking up to and into the supermarket (`docs/retail-checklist.md:340`) | MEDIUM | The sound field and route logic are traced; timing along the approach is unmeasured. |
| M124 | 4.4 | The market's burning barrel and the clouds (`docs/retail-checklist.md:350`) | MEDIUM | The render order is traced but ties between items are the engine's own order (T312). |
| M125 | 4.6 | Street echo, a shot in a doorway, a stun grenade (`docs/retail-checklist.md:360`) | MEDIUM | The echo parameters come from the data; the echo's own arithmetic is our stand-in for XAPOFX. |
| M126 | 4.7 | Crows (`docs/retail-checklist.md:365`) | MEDIUM | The crow is a traced cinematic prop; the model's action table is a stand-in (T293). |
| M127 | 4.8 | The torch in the supermarket (`docs/retail-checklist.md:370`) | MEDIUM | The same evidence as 2.6. |
| M128 | 5.2 | The lockpick horde (`docs/retail-checklist.md:385`) | MEDIUM | Wave timers are traced from the data; one hand-off (`Exec_ChangeZombiPerception`) is unverified. |
| M129 | 5.4 | The burning Chinook: fog against fire; smoke against fire; the sky in the smog (`docs/retail-checklist.md:395`) | MEDIUM | Smog-after-sky is traced; the fog cards' and the smoke's order depend on collection ties (T312). |
| M130 | 5.5 | The background tree line and the air conditioner (`docs/retail-checklist.md:401`) | MEDIUM | The stray mesh points are reproduced from the data (known-bugs #35); the tree line's blending is inferred. |
| M131 | 5.6 | Wet arms and a wet weapon (`docs/retail-checklist.md:406`) | MEDIUM | The weather channels are traced (`weather_weapon_switch`); the wet-arm report was never reproduced. |
| M132 | 5.8 | The Super zombie that stands still; interest points (`docs/retail-checklist.md:421`) | MEDIUM | The MOTION library is bit-exact and interest points are traced; the lip contact is only seen in ours. |
| M133 | 5.12 | Shelter wake-up and the first manhole shortcut (`docs/retail-checklist.md:441`) | MEDIUM | The missing wake-up dialogue is a traced original bug (#204); the gauge decay is inferred. |
| M134 | 6.3 | The Palace's digicode door and the sound fields (`docs/retail-checklist.md:462`) | MEDIUM | The bind rule is traced (known-bugs #37); the two fields' initialisation order is unverified. |
| M135 | 6.5 | The fire room from outside, the sleeper on the walkway (`docs/retail-checklist.md:472`) | MEDIUM | Render ties are the engine's order (T312); the sleeper's landing comes from the library. |
| M136 | 6.6 | The vent grab's one or two blank frames (`docs/retail-checklist.md:477`) | MEDIUM | The two blank frames come from the exe's own camera step (known-bugs #248); retail's frame count is unconfirmed. |
| M137 | 6.7 | Two zombies grabbing at once; the mouse; looting alignment (`docs/retail-checklist.md:482`) | MEDIUM | The paired grab's spacing is traced; the mouse capture is the port's own. |
| M138 | 6.8 | Are the Palace's guards the same each launch? (`docs/retail-checklist.md:487`) | MEDIUM | The character generator's draw order is traced; the seeding between launches is assumed. |
| M139 | 6.9 | Special zombies (as you meet them) (`docs/retail-checklist.md:492`) | MEDIUM | The special zombies' tables are traced item by item; only renders compare them. |
| M140 | 6.11 | The bunker's rooms: the torch, zombies behind a fence, the lab cabinet (`docs/retail-checklist.md:510`) | MEDIUM | The rooms' rules are traced; fence muffling and the lab cabinet's face are inferred. |
| M141 | 7.1 | Smoke and carcasses in the freezer's smog (`docs/retail-checklist.md:521`) | MEDIUM | The forward smog reads the buffer as the shaders do, but its thickness scale was matched to one retail capture only. |
| M142 | 7.5 | Glass, crystal and the CCTV screens (`docs/retail-checklist.md:541`) | MEDIUM | The shader audit covers chosen variants only; a script-only shader may differ. |
| M143 | 7.7 | The apartment music and the dance-room door (`docs/retail-checklist.md:551`) | MEDIUM | The filter numbers (2.4 kHz to 18.6 kHz) are from the data and the exe's weights (T331); the audible steps are untested. |
| M144 | 7.8 | The crows of the swamp and Ravens Flat (`docs/retail-checklist.md:556`) | MEDIUM | The same evidence as 4.7. |
| M145 | 8.1 | Sondra's laser line and the walkway (`docs/retail-checklist.md:567`) | MEDIUM | The line effect's vertex variant is unchecked (OT-0096); the walkway's collision is the library's. |
| M146 | 8.2 | The Tower dock ladder and the first crouch-area grab (`docs/retail-checklist.md:572`) | MEDIUM | The climb is traced (T280) and the blank frames are the exe's (#248); neither was compared with retail. |
| M147 | 8.3 | Sound on the Tower beach (`docs/retail-checklist.md:577`) | MEDIUM | The perimeter bind's rule is traced; the fade length and the step are only computed. |
| M148 | 8.6 | The beach's barrels and tanks at the level's start (`docs/retail-checklist.md:592`) | MEDIUM | The bodies' start state is the library's; a one-frame hop is not observable, so low value. |
| M149 | 9.1 | The pad's scan-hack and sonar (`docs/retail-checklist.md:608`) | MEDIUM | The scan timings are traced from the pad data; whether retail ever shows pad level 1 is untested. |
| M150 | 9.2 | The radar jammer on the minimap (`docs/retail-checklist.md:613`) | MEDIUM | The jammer's overlay is traced; its picture is the one open part. |
| M151 | 9.4 | The street and the rain at the Gas Station (`docs/retail-checklist.md:623`) | MEDIUM | The missing house is the data (#20); the smog over the sky and the rain tint are inferred. |
| M152 | 9.5 | The Nursery's hack door and the Gas Station's gate stay unlocked (the doors' persistence) (`docs/retail-checklist.md:628`) | MEDIUM | The persistence fix is traced and checked by the door trace; retail's re-lock behaviour is assumed. |
| M153 | 10.1 | The arena's flares and lamps (`docs/retail-checklist.md:650`) | MEDIUM | The flares are traced; the exe counts an unfinished occlusion query as visible and ours always has the result. |
| M154 | 10.2 | Die in the arena and replay (`docs/retail-checklist.md:655`) | MEDIUM | The arena retry flow is traced from the campaign scripts; the retry's presentation is inferred. |
| M155 | 10.5 | The church's hordes and spawners (`docs/retail-checklist.md:670`) | MEDIUM | Horde hand-offs are traced from the scripts; the spawners' missing family is inferred. |
| M156 | 10.7 | Boris's gate line in a fast Circus run (`docs/retail-checklist.md:680`) | MEDIUM | The sequencer's one-update delay is traced; only a compressed headless route was run. |
| M157 | 11.1 | The napalm yard and the vault's vent crawler (`docs/retail-checklist.md:691`) | MEDIUM | The paf mode 2 behaviour is traced (#219); the empty-AND rule for sequences is inferred. |
| M158 | 11.2 | Hair and eyes of special zombies (`docs/retail-checklist.md:696`) | MEDIUM | The hair and visor layers are decoded; only renders compare them. |
| M159 | 12.1 | The Safe House escape's horde (`docs/retail-checklist.md:707`) | MEDIUM | The horde's spawn rule is traced; the visible result is unverified. |
| M160 | 12.2 | The Tower extraction and the helicopter (`docs/retail-checklist.md:712`) | MEDIUM | The Doppler insert and the extraction script are mirrored; the music's length is from the data. |
| M161 | 12.3 | The ending route, the credits and the survival slot (`docs/retail-checklist.md:717`) | MEDIUM | The route and the credits are traced and headless-checked; the shot placement and signal sounds are only seen in ours. |
| M162 | 13.1 | A retail save in the port (`docs/retail-checklist.md:728`) | MEDIUM | The save reader handles STMF version 2 per the traced format; retail saves have not all been read. |
| M163 | 13.2 | The banners after Continue and the loading transition (`docs/retail-checklist.md:733`) | MEDIUM | The banner queue is traced from the HUD code; its timing is unmeasured. |
| M164 | 13.4 | Saved and unsaved spawners (`docs/retail-checklist.md:743`) | MEDIUM | The spawner record rules are traced; which respawn in retail is untested. |
| M165 | 13.5 | The Vikram route with a save made before it (`docs/retail-checklist.md:748`) | MEDIUM | The item removal is traced; the affected save has not been replayed. |
| M166 | N2 | The first-person arms in the Nightmare shaft, and in other dark rooms (T360) (`docs/roadmap.md:82`) | MEDIUM | Matches the user's retail check at the shaft's first frame, but the exe's own trigger is unknown and other dark places are untested (T360). |
| M167 | 1.3 | The title screen: music, fullscreen, the idle movie (`docs/retail-checklist.md:98`) | HIGH | The idle timer and the film it plays are the start-screen state's traced rules (OT-1193 closed 2026-11-13); the check is a formality. |
| M168 | 2.1 | What you start with, and a reborn survivor (`docs/retail-checklist.md:119`) | HIGH | The start kit, the rebirth kit and the loot deal's random order are traced from the DLL tables and the rand() census (OT-0387). |
| M169 | 3.7 | Aim, recoil, crosshair, fire rate, reload (`docs/retail-checklist.md:248`) | HIGH | The aim FOV, recoil and fire-rate numbers are from the weapon tables and the DLL. |
| M170 | 3.10 | Ragdolls: how many fall limp, how long they stay (`docs/retail-checklist.md:263`) | HIGH | The ragdoll cap (RagdollMaxCount 5) is read from the data and the hold times are measured on the exe's library. |
| M171 | 3.19 | The trader and the lost items (`docs/retail-checklist.md:314`) | HIGH | Both shipped human trader variants pass our check. |
| M172 | 3.20 | A zombie that dies where its area is switched off (`docs/retail-checklist.md:319`) | HIGH | The destruction at deactivation is the DLL's own (vt+0xBC) and is regress-checked (`zombie_type_stuck`, `horde_m03`). |
| M173 | 4.3 | The Prepper's hack door, before you scan it (`docs/retail-checklist.md:345`) | HIGH | The door's fail-text table and the prompt are traced. |
| M174 | 4.5 | Bottles hanging in the air in the basement (`docs/retail-checklist.md:355`) | HIGH | The bottles are drawn where the data places them (known-bugs #104). |
| M175 | 5.11 | The leaf pile and the RNM lightmap (`docs/retail-checklist.md:436`) | HIGH | The three-map RNM maths is bit for bit the cache blob's (`tools/check_rnm_lightmap.py`). |
| M176 | 6.4 | A gap in the wall beside the big room's door (`docs/retail-checklist.md:467`) | HIGH | The gap is in the data (known-bugs #28), and ours reproduces it. |
| M177 | 6.10 | The Bunker lift (`docs/retail-checklist.md:505`) | HIGH | The lift's sound bank is null in the data. |
| M178 | 7.2 | The Ravens Flat lift and its shaft zombies (`docs/retail-checklist.md:526`) | HIGH | The lift ride is bit-exact against the library (`dyn_lift_ride`). |
| M179 | 7.3 | Broken glass is noisy (`docs/retail-checklist.md:531`) | HIGH | The broken-glass noise rule is traced (zombies 5.10). |
| M180 | 9.3 | A door that cannot be opened by lockpick (`docs/retail-checklist.md:618`) | HIGH | `Test_LockPickUnlockLevel` is never true in the DLL (known-bugs #220). |
| M181 | 10.3 | The crowd's thrown props and the screams (`docs/retail-checklist.md:660`) | HIGH | The matrix transpose in `Exec_AddLinearImpulse` is the exe's own arithmetic, mirrored. |
| M182 | N3 | Intro film subtitles with the Subtitles option on (fixed 2026-11-23) (`docs/roadmap.md:81`) | HIGH | The subtitle gate is traced (`0x10298D60`, the slot's player) and the option default matches the exe; the check is a formality. |

### The LOW checks: what to look at and what each outcome means

Short and in the order to do them. "Do" is the retail game, not ours. The full steps, saves and places are in the checklist at the line given in the table above.

- **M072 (2.14) The walking speed.** *Do:* Walk 20 m on flat ground holding W only and time it; then sprint the same 20 m. *Meaning:* Walk about 3.0 m/s: ours is right as it is, close it. Walk about 3.3 m/s (a run about 10 % over 4.9): the flag is right and becomes our default. Tell us both times.
- **M073 (6.1) Does a dead carrier keep its green glow after the scanner closes?** *Do:* In the Brick Lane lab (auto-injector empty, so carriers are common) scan a carrier, kill or find a dead one, close the scanner and look at the body in light. *Meaning:* Green glow stays: the DLL's omission is real and visible and we switch to it. Never shows: the exe hides it somewhere we have not found; ours stays. Cannot tell: say how many dead carriers you looked at.
- **M074 (6.2) The minimap's brightness and the icons' lag.** *Do:* With the minimap on, take one screenshot at a place you can name (the Safe House kitchen), and turn fast to see the icons lag. *Meaning:* Send the screenshot with your display settings: it settles whether our plan really is twice as bright (floors about (8,30,48) in retail against (7,62,109) in ours).
- **M075 (5.1) The lockpick: the dots and the pad.** *Do:* Pick two doors one after the other in one session (the Front Gates fence has three pins) and see where each green dot sits; with a pad, ease the left stick back to the centre and watch the pick. *Meaning:* Dots stay where the first door's were: the exe's rule is real and deviation 13 stays as a logged fix. Dots land at each goal: the exe's rule is not what its FIRe does and ours is the better reading. Pick still snaps or stops short of the centre: say at what deflection.
- **M076 (5.10) The glow of lamp bulbs (LDR bloom).** *Do:* At the Front Swamp red tent shelter look at the hanging lamp at (-105.2, -32.6, -2.8) in the dark with bloom on. *Meaning:* A soft halo round the bulb: ours is right. No halo: our LDR bloom pass or its multiplier is wrong; say if retail's halo is stronger, weaker or another size. 10.4 is the church's string lights, the same question.
- **M077 (10.4) The church's lights at night.** *Do:* Look at the church's string lights at night (the same question as 5.10). *Meaning:* As 5.10: a soft halo is right; none means our bloom is wrong.
- **M078 (1.4) Which keys drive the menus; the menus' click areas.** *Do:* At the start screen, main menu, options and pause menu press W, S, A, D, Space, Q, E, Tab, Enter, Return and Esc one at a time; click the left edge, label and right edge of a row. *Meaning:* Keys beyond Return, Enter, Esc, the arrows and Delete work: the menu has a second key set and we add it (say which keys). They do nothing: ours is right.
- **M079 (2.9) Workbench and the CCTV app.** *Do:* Open the workbench and listen for any sound of its own; open the CCTV app's popup and use the pointer. *Meaning:* A sound or a pointer animation in retail: we add the workbench sound kit or the popup animation. Nothing: ours is right.
- **M080 (2.11) The Safe House's sound.** *Do:* Climb and slide the Safe House shutter, then walk living room, corridor and subway listening to the reverb; if you can, record one loud sound in the hall. *Meaning:* Reverb length and tone close to ours: done. Different: send the recording, it is the only reference for tuning the reverb (SA-024). Doubled footsteps while aimed mean the footsteps need the DLL's second source.
- **M081 (3.2) Field of view, mouse, vault, camera height, shakes.** *Do:* Measure the field of view with a ruler against a wall, the turn per mouse count, the vault's landing spot, the camera dip on a jump, and the first-person eye height in the backpack kneel over the first 2.5 s. *Meaning:* Each differing number is a value to bring back (FOV, sensitivity, landing offset, dip, kneel height: ours 0.6736 m). A shake of the first-person view on PC means a camera animation ours lacks.
- **M082 (3.12) The crossbow's bolt.** *Do:* Headshot zombies with the crossbow many times at different distances and watch whether the bolt stays in the head, neck and the loot. *Meaning:* A bolt that vanishes: note the zombie, distance and what you did before; it is a corpse-attachment bug. Never vanishes: close it.
- **M083 (3.17) Distance, particles, arms in the dark, heads at doorways.** *Do:* (a) Walk away from a small prop and note where it disappears (expect about 70 m); (b) look at the arms in the darkest places; (c) find smoke or fire under glass or the sky; (e) watch a zombie's head in a doorway; (f) look at a COP zombie for a green layer. *Meaning:* Each answer closes one inference: a different distance or a head that vanishes is a culling fix; a green layer absent in retail means our COP layer default is wrong.
- **M084 (3.21) Which device's glyphs show (a pad plugged in).** *Do:* Plug in a pad and start; read the prompt glyph at the start screen and at a door in play; then use only keys, then only the stick (not a button), then a mouse move, noting each time what the glyph is when the prompt shows again. *Meaning:* Tell us which input flipped it and which did not; that fixes the rule in `Input/Input.cpp`.
- **M085 (4.1) The hanged corpse and the loot stall.** *Do:* Cut the hanged zombie down, loot it at once and mash E, several times; also loot a corpse while a zombie is attacking so its blow starts with the screen open and then it dies or misses. *Meaning:* Retail also leaves you kneeling with no screen: the original has the bug and our guard stays optional. Retail lets you out: the exit comes from a path we have not found and the guard becomes the default. Note your frame rate.
- **M086 (5.3) Thunder: flash against sound.** *Do:* In Front Gates heavy rain walk through the thunder zone's entry and exit several times with headphones and watch a strike's shadow edges. *Meaning:* Delay, double thunder or footsteps dropping out in retail means the SCR zone's timing or the thunder mix differs; send a clip. Steady: close it.
- **M087 (5.7) Water: surface, flicker, splash, ripples, the crypt's beam.** *Do:* At the Front Underground (-91, 43, -7.97) yaw 180 and the crypt pool (-88.5, -49.5, -4.9) turn slowly with the flashlight off and on; drop a corpse at the swamp's far edge and listen; stand under the crypt grate looking up at the beam. *Meaning:* A flicker or loss of shine at some angles in retail too: the water is right and the flicker is original. Steady in retail: our forward light pick order is wrong. Splash heard at the object, not where it fell: ours is right.
- **M088 (5.9) Colour, sky and lens flare against a PC screenshot.** *Do:* Take screenshots at fixed places of the Front Swamp campfire, a sky, a lens flare and the lens dirt overlay. *Meaning:* Too bright or too dim sprites or sky against ours at the same camera means a shader constant (smog scale, lens dirt restore) is off; send the screenshots with the place.
- **M089 (7.4) First-person arms in dark areas.** *Do:* At Ravens Flat near (112.16, 22.44) aim the Browning at the wall with the torch on and off, in the stairwell (99.7, 48.4) and on the underground floor (125, 48.65, -19.24). *Meaning:* Arms as dark as ours: done. Darker or brighter: the arms' lighting lookup is wrong (see the Nightmare arms item).
- **M090 (7.6) The M08 route that skipped the objective.** *Do:* With your M08 save check that the M08 supermarket streams in and that entering the volume near (-28.05, 122.18, -0.03) validates the objective; look at the mission checkboxes. *Meaning:* If the objective was skipped, say which route; that names the streaming-order or script gate to fix.
- **M091 (8.4) The catacombs' crawler and the nerve-centre bell.** *Do:* At the catacombs climb through the crawlspace until the crawler pops out; listen for a sudden stinger as it appears or only music 0.7 s later; kill it; then walk to (-231.8, -53.2, -17.4) with it alive. *Meaning:* A stinger at the pop in retail: our sound-sector rule is wrong and needs changing. Only the music: ours is right.
- **M092 (8.5) Footsteps in the Front Swamp's SAS1 room.** *Do:* Start the `M09M10_FrontSwamptoFrontSwampSAS1` transition and walk the first room east to west listening to the footsteps. *Meaning:* Gravel in the first room: ours is right. Concrete or anything else: say what; the floor has a surface ours does not see.
- **M093 (8.7) The helicopter on the Tower's roof.** *Do:* Take an airlock in M10 (or M17) that keeps the beach loaded and look at the Tower roof (-193, -60, 1.7) from the beach before the helicopter event, then leave the sewer. *Meaning:* A parked or hovering helicopter with rotor sound where ours shows an empty sky, or the reverse, means the roof object or its activation is wrong.
- **M094 (9.6) The Nursery: nav, sound, the scanner and the fall.** *Do:* In the Nursery floor-fall cinematic watch whether planks and plaster pieces fall with you; in the interior watch whether zombies walk across the floors. *Meaning:* Props visible in retail (ours shows none): the route that shows them is the missing trace (OT-1213). Zombies not on the interior floors: the nav owner is wrong.
- **M095 (10.6) Back at the church between the Circus and mission 15: the crowd and the Prepper.** *Do:* Between the Circus and mission 15 go back to the church and into the arena; listen from the sewer, the ladder and the arena for the crowd. *Meaning:* A crowd in retail: ours is right. Silent: the crowd emitters are off in retail's mission-14 states and ours leaves them on; send where you stood.
- **M096 (13.3) John Doe's corpse after a round trip.** *Do:* After the M02 supermarket round trip and a save and Continue look whether John Doe's body returns; keep a copy of the save before. *Meaning:* If it returns in retail it is original behaviour; note the route and keep the copy.
- **M097 (N1) Decals flicker as the camera angle changes (live report 2026-11-18).** *Do:* Look at a far decal while turning the camera slowly (or send your next live log). *Meaning:* Flicker in retail too: original. Steady: our decals need a depth bias the exe does not set; send the place and angle.

How to report: one sentence per item, "same", "differs (how)" or "cannot tell"; screenshots with the place named. The rules for reporting are at the top of the checklist.

## 6. Bucket D: duplicates and what is already done

### Rows still listed in the A tables that are done or closed (delete them)

| ID | Row | Evidence it is done (the row's own words) |
|---|---|---|
| M183 | OT-0325 (`a-enemies-combat.md:7`) | Done 2026-11-13 (lane L8, marker-sweep A-24): every offset of `0x468..0xEF8` traced ([gameplay/zombie_actor_fields.md](../gameplay/zombie_actor_fields.md)); the reset's every clear, ... |
| M184 | OT-0350 (`a-enemies-combat.md:17`) | Done 2026-11-13 (lane L8, marker-sweep A-24): every offset of `0x468..0xEF8` traced ([gameplay/zombie_actor_fields.md](../gameplay/zombie_actor_fields.md)); the reset's every clear, ... |
| M185 | OT-0351 (`a-enemies-combat.md:18`) | Closed 2026-11-13 [V DLL, data: the name tag is mirrored; no shipped HUD movie draws it, zombie_actor_fields.md 6.7; the +0xEE8 object stays unreachable with its proof, 3.]. Former ... |
| M186 | OT-0354 (`a-enemies-combat.md:21`) | Closed 2026-11-13 (one item with OT-0351). The former survivor's HUD part (+0xE7A) and the optional zombie object +0xEE8 are not mirrored |
| M187 | OT-1223 (`a-enemies-combat.md:30`) | Done 2026-11-16: `BunnyActor::deathStart` calls `CharacterVFX::rainFxClear` for every zombie with a puppet, between the interest drop and the super-look release, as `0x10095D50` does; the ... |
| M188 | OT-0097 (`a-rendering.md:27`) | Done 2026-11-14 (the chain of cut-short fades equals the exe's copy; unbounded only for a lasting tie with a fade above 0, none in the data: T165) (the output copy as the fade's `Origin`, ... |
| M189 | OT-0098 (`a-rendering.md:28`) | Done 2026-11-14 (the composite is a source of `RenderParamsManager::viewUpdate`; the Nursery floor fall's 2 s return, `tools/check_nursery_fall_post.py`). The render-param volumes' ... |
| M190 | OT-0132 (`a-rendering.md:61`) | Done 2026-11-14 ([formats/lighting.md](../formats/lighting.md#rnm-lightmaps-type-3-use_rnm): the three maps by slot at stages 9 to 11 with the border-addressed sampler `+0x1438`, weighed by ... |
| M191 | OT-0147 (`a-rendering.md:74`) | Done 2026-11-14: PostProcessMask objects are drawn into the post chain's mask texture (`0x4B8950`, `PostProcessing.mm`; the scene's parts and a run-time item's active layers), and the main ... |
| M192 | OT-0150 (`a-rendering.md:77`) | Done 2026-11-14 (`blendGroup` `Group::kVignette`, `ViewSettings::vignetteOld` / `vignetteBlend`, `PS_Main`'s blend, regress `eye_vignette_crossfade`, `tools/check_eye_post.py`; known-bugs ... |
| M193 | OT-0151 (`a-rendering.md:78`) | Done 2026-11-14 (`Renderer::Impl::encodeRemanence`, `PS_RemanenceCopy`, regress `eye_remanence`, `tools/check_eye_post.py`; known-bugs #261; the traced draw is in postprocess.md, ... |
| M194 | OT-1211 (`a-rendering.md:97`) | Done 2026-11-14: CastShadowOnly's draw setup `0x4FAEF0` is a state block with the file byte `0xFE` and no constants; what the exe draws is set by its pass masks (`0x4FB2E0` 2, or 3 with ... |
| M195 | OT-1220 (`a-rendering.md:101`) | Done 2026-11-14 (traced, nothing to build): the shake effect (slot 11, group `0x400000`, in `_kit_PC_character.rdp`) runs only for a view whose bit is in `post+0x274`; `MDF_Seti` `0x322` ... |
| M196 | OT-1221 (`a-rendering.md:102`) | Done 2026-11-14 (census, nothing to build): no shipped file applies the blood kit's render parameters: the 36 `Exec_RenderParamActivate` calls name 50 to 55, 52 and 241; the interactive ... |
| M197 | OT-0231 (`a-sound-misc.md:84`) | Closed 2026-11-12 (sound audit area E, SA-020): `EventTransport::update` is 0x770B90 / 0x770770 (the first running sound track first, the others by the distance to its position, 0x6FF170), ... |
| M198 | OT-1228 (`a-sound-misc.md:92`) | Done 2026-11-16 (documentation, nothing implemented, as decided): recon.md lists all 107 with their call sites and calling DLL functions; `tools/check_abi_null_slots.py` (regress ... |
| M199 | OT-0261 (`a-player-ui.md:33`) | DONE (2026-11-13, agent pad): the whole function is `PlayerController::lookInput` (the controller's state: springs, ramp timers, 90-degree timers, U-turn latch, the flags +0x1A0 always 0 on ... |
| M200 | OT-0309 (`a-player-ui.md:40`) | DONE with OT-0261 (2026-11-13): the callers are the explore update (`0x100ED280`) and the locked update (`0x100EE2B0`), which pass the move input's blended stick and its run; the ... |
| M201 | OT-1224 (`a-player-ui.md:58`) | Done 2026-11-16: `BehaviourAfterRaise::update` sets `aimed_` and ends when the aim is wanted while 30 Weapon_TakeOut is the action, and its stop starts `BehaviourAim` (mode 0) as the weapon ... |
| M202 | OT-1219 (`a-player-ui.md:49`) | Done 2026-11-14 (the user's retail report: the lockpick's pick follows small deflections and goes to the centre only on release, the port snapped it near the centre): the stick the DLL ... |
| M203 | OT-0066, OT-0073, OT-0081 | the particle volumes, built 2026-11-13 (lane L5): "`LyN/Particles/ParticleVolume.cpp`, `ParticleVolume.h` (0x538730 / 0xB6FBC0 bit for bit under Unicorn" (`docs/marker-sweep.md`, A-04 status); the three rows are still in `a-physics-world.md` and `a-rendering.md` |
| M204 | OT-0010 | closed without code 2026-11-13: of the 264 objects whose visual lacks the render bit, 184 are named by an instance, event track, group or table and 80 by nothing that can act on an object (`tools/check_world_volumes.py`); the row is still in `a-physics-world.md` |
| M205 | OT-0207 | the console was removed 2026-11-14 ("moot, the console is gone" in `a-sound-misc.md`); the `god` cheat exists as `ZD_CHEATS=god` (`docs/roadmap.md`, Developer cheats) |

### Fixed since the old sweep (2026-11-16 to 2026-11-24)

| ID | What | Evidence |
|---|---|---|
| M206 | The Safe House CCTV monitors' flicker | commit `700845ee0` (merge `7bf5f08d3`): the picture's SelfIllum layers draw in the exe's "End final shading" pass, not the transparency list; `docs/roadmap.md` "Live report 2026-11-18 and 2026-11-24" |
| M207 | The wrong survivor after dying in the Nightmare | commits `2e663403d`, `67654ba65` (deviation 19; known-bugs 262 withdrawn after the user's retail check) |
| M208 | The flashlight starts empty in the Nightmare | commit `dd6d40639` (a new game ends with the torch refill, `0x101BB750` -> `0x101BDDF0`) |
| M209 | The game goes full screen only after the intros | commit `f6b17ab26` (the profile is read before the window, `0x6D81B0` before `0x45B590`) |
| M210 | No subtitles in the intro film | commit `ec9bd6ff3` (the dialogue manager tests player 0's slot, `0x10298D60`) |
| M211 | The Prepper's wake-up voice was clear instead of echoing | commit `23dda4d31` (the reverb output is +10 dB, deviation 25); the reverb model itself stays an open C item (check 2.11) |
| M212 | The facelift dropped none of the marker comments | `docs/after-finishing/untraced-audit.md` section 1: 706 marker comment blocks before and after |

### Duplicates (the same item under several numbers)

From [../marker-sweep.md](../marker-sweep.md) section 5.5 (line `docs/marker-sweep.md:751`): OT-0053 = OT-0001; OT-0062 = OT-0047; OT-0063 = OT-0041; OT-0067 = OT-0056; OT-0107 = OT-0106 (and OT-0128 repeats OT-0108 (7)); OT-0081 = OT-0066 = OT-0073; OT-0083 = OT-0111 = OT-0146; OT-0110 repeats OT-0146's update-list half; OT-0116 = OT-0153 (+OT-0117, OT-0118, OT-0120, OT-0164 as its parts); OT-0095 = OT-0141; OT-0097 / OT-0098 / OT-0099 are parts of OT-0152; OT-0142 is part of OT-0158; OT-0173 = OT-0206; OT-0187 = OT-0188; OT-0261 = OT-0309 (with OT-0257 = OT-0308 closed); OT-0325 = OT-0350; OT-0351 = OT-0354; OT-0288 = OT-0301; OT-0405 = OT-0364; OT-0410 = OT-0016; OT-0391 = OT-0733; OT-0845 = OT-0853 = OT-0854 = OT-0938 = OT-0838; OT-0801 = OT-0896; OT-0893 = OT-0894. Inside B (the 30 rows that are the same item as another): {OT-0288, OT-0301}, {OT-0507, OT-0508, OT-0547}, {OT-0513, OT-0533, OT-0542, OT-0543}, {OT-0565, OT-0567, OT-0587, OT-0591}, {OT-0566, OT-0588}, ...

### Stale statements in the trackers themselves

- `docs/open-traces.md` (line `docs/open-traces.md:5`) still counts 1,050 rows and A 205, B 361, C 209, D 167, E 108; the A tables still hold rows that are done (above), so its A count is high. The roadmap's "Open traces" paragraph points at it.
- `docs/marker-sweep.md` (the older sweep) carries counts of 2026-11-13 and 2026-11-14; this file replaces its numbers, not its proofs.
- The id OT-1219 is used twice: the lockpick's stick (`a-player-ui.md:49`, done) and the spot shadow bias (`a-rendering.md:100`, open, item M015); give the second a new number when it is worked. Six FIRe rows (OT-0239, OT-0242, OT-0244, OT-0250, OT-0315, OT-0317) say PARTLY: their done halves are closed by census, and the open remainders are in item M031 (read each row before deleting it).
- `docs/open-traces/a-sound-misc.md` still lists OT-0231 (closed) and OT-1228 (done) in its table, and `a-player-ui.md` lists OT-0261, OT-0309 and OT-1219 (done) with strikethrough text.

## 7. Method and limits

- **Searched:** `engine/src` for the phrases "not mirrored", "not traced", "untraced", "not implemented", "not done", "not verified", "TODO", "stand-in", "still open", "open question", "not decoded", "not built", "unmirrored", "isn't traced", "not transcribed", "never traced" (473 lines in 252 files); the same phrases over `docs/**/*.md` outside the trackers (192 lines) and in `tools` (18 lines); every open `- [ ]` row of `docs/roadmap.md`; the 108 items of the retail checklist (109 minus one pointer); every Temporary row of `docs/deviations.md`; `docs/sound_audit/gaps.md`; `data/*.csv` carry no such notes (0 hits).
- **Cross-checked:** each of the code lines that cites an address was looked up in all the docs: only 7 cite addresses that no doc names, and all 7 are leaf comments with no visible effect (a debug display `0x100AA9F0`, an unused list copy `0x101EE850`, a sound item name `0x1015A680` for the mounted gun's overheat, a vt+0x140 slot that is a bare `ret`, two `[I]` field types); the rest sit under a `T###` or `OT-` row. Of the Temporary rows of `docs/deviations.md` that contain a marker phrase, 8 are cited by no OT row: T325, T327, T331 (sound audit rows; their open pieces are in M027, M029 and M061), T346 (developer features, M070), T358 (names, no behaviour), T359 (M038), T360 (M006) and T362 (M022).
- **Not done:** the A, B and C rows were not re-traced; their status is the row's own text plus the commits to 2026-11-24 (no commit message after 2026-11-16 names an OT row except the draw-order work of 2026-11-23, OT-0116). The B census counts were not re-run. Ghidra was not used. Where the old sweep and a row disagree, the row wins.
- **The ratings in section 5** rest on the checklist's own wording and on the evidence the rows name. A rating can be wrong where a checklist item hides several sub-questions of unequal certainty; the first sentence of each rating says which one decides it.

## 8. For the user to answer

1. Do you want the LOW checks done in the order of section 5 (the six "do these first" first), or grouped by sitting as in the checklist?
2. M001 changes the default draw order of ties, and with it some render baselines. Is a retail comparison of the Safe House desk wanted before it is made the default, or is "the exe's own order" enough?
3. The user-reported items with no cause (3.12 the crossbow bolt, 7.6 the M08 route, 8.7 the Tower helicopter, 13.3 John Doe's corpse) can only be closed by a reproduction in retail or in our port with a live log: say whether to keep them open.
