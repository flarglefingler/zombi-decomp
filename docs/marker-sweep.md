# Marker sweep

> **Superseded 2026-11-30 as the list to work from** by [after-finishing/marker-sweep.md](after-finishing/marker-sweep.md) (2026-11-24, with each item's status): that file regrouped these rows into the M-items and records what the rounds since closed. This file (2026-11-13) stays for its row-by-row tables, the proofs it quotes and the old tracker's counts; its A, B, C and D tables are not kept current.

Written 2026-11-13 from a read-only survey (no build, no ZOMBI run, nothing changed but this file). Every place where the docs or the code say that a piece of the original is **not mirrored, not traced, not decoded, not implemented, left open, still to be checked**, or where a `LOG_WARN` stands in for the original's behaviour, sorted into four buckets: **A** traceable and buildable now, **B** unreachable with the shipped data, **C** needs a retail check by the user, **D** stale, duplicate or already done. Items that are only `[I]` stand-ins with no stated missing piece, and items that change nothing observable (libm last bits, log wording, debug text), are not listed.

This sweep sits on top of [open-traces.md](open-traces.md) (the 2026-11-11 sweep, 1,094 rows, `docs/open-traces/*.md`) and does not copy its rows: every item below cites its `OT-` numbers, and the row text stays where it is. What this file adds: (1) the rows merged into distinct items; (2) what the five rounds since 2026-11-11 closed, found by reading each row's status (50 rows in the A tables are done or closed and still listed); (3) what the open traces never held: code-comment and doc markers that have no row (N-A, N-B, N-C in 2.1, 3.4 and section 4), the `T322` to `T348` rows and the sound audit written after the sweep, `debug_features.md` section 9 and the `LOG_WARN` stubs; (4) a grouping of the 207 retail checks into 14 sittings; (5) the verification of the D claims against the code as it is today.

---

## 1. Summary

### 1.1 Counts

| Bucket | Rows in the open traces | Distinct items here | Where |
|---|---:|---:|---|
| A: traceable and buildable now | 199 open rows (of 258 listed: 57 are done, closed or moved) | 28 clusters (S 106, M 69, L 24 rows) + 19 sweep-found markers (N-A) | section 2 |
| B: unreachable with the shipped data | 356 rows (349 in b.md + 7 moved in from A) | about 326 distinct (30 rows are the same item, listed in 5.5) in 16 proof groups + 6 sweep-found (N-B); 16 rows have an unproven census (3.2) | section 3 |
| C: needs a retail check by the user | 204 live rows (207 listed, 3 already retired) | 14 sittings (14 rows are the same check as another, e.g. the virucide glow is five rows) + 1 (SA-024) | section 4 |
| D: stale, duplicate or already done | 52 rows in A tables + 166 rows in d.md + 3 in c.md; 4 code comments verified still stale today + 3 found | see section 5 | section 5 |
| outside the four: E (permanent platform adaptations 79, blocked on a capture or tool 30) | 109 rows | listed in section 6 only | section 6 |

The prior list's own totals (A 265, B 347, C 207, D 166, E 109, as of 2026-11-11) move as follows: A fell by 66 rows (265 to 199) (the rounds closed rows but left them in the tables), B grew by 9 (7 moved in from A; b.md holds 349 rows against the 347 its header counts), C lost 3 (retired), D is unchanged because nobody deleted the rows.

### 1.2 The ten most valuable A items, in suggested order

Ranked by what a player can see or hear in the shipped game, whether the data reaches it, and how clean the trace is. Sizes S about an agent-hour, M a few hours, L a day or more.

| # | Item | Why | Size |
|---:|---|---|---|
| 1 | A-28 / OT-1207 | Section_LD: a whole unregistered class that runs for 62 objects in 193 level states (every Revisit world and three story worlds); addresses and the picking rule are in the row; gameplay-visible and the only A item with a missing class. | M |
| 2 | A-14 / OT-0147 | **Done 2026-11-14** (T353, `PostProcessing.mm`, regress `scanner_mask`): PostProcessMask objects (68 materials, the scanner-highlighted pickups) are drawn into the mask texture (`0x4B8950`) the post chain's colour remap, desaturation and fullscreen colour read; known-bugs #6 is reproduced. | M |
| 3 | A-13 / OT-0132 | **Done 2026-11-14** (lane L3, [formats/lighting.md](formats/lighting.md#rnm-lightmaps-type-3-use_rnm), `tools/check_rnm_lightmap.py`, renders `rnm_leaves` and `rnm_generator`): RNM lightmaps, 75 entries and 129 maps, are lit with the three maps weighed by the tangent-space normal, the cache blobs' maths bit for bit; the Front Gates' leaf pile is the one surface that shows. | M |
| 4 | A-15 / OT-0144 | **Done 2026-11-13** (T351, T352; `tools/check_material_classes.py`): the 91 materials' five classes (PostProcessMask, SimpleSprite, LDRBloom, PixelLitTransparency, CastShadowOnly) plus one layer name the exe has no class for are decoded or explained: [formats/material.md](formats/material.md#material-layer-classes-ot-0144). Left: OT-1211 (CastShadowOnly's shadow draw), OT-1212 (retail: the LDR bloom's multiplier), OT-0147 (the mask draw). | M |
| 5 | A-13 / OT-0131 | **Done 2026-11-14** (T355, `tools/check_forward_smog.py`, regress `freezer_carcass_swing` and `freezer_light_flicker`): forward draws read the smog buffer after their fog (`smog.h applySmog` is called by `basic.hlsl`, `SfxMat.hlsl`, `GPUSprite.hlsl`; the buffer is bound at texture 12): [formats/lighting.md](formats/lighting.md), Fog and smog. Left: OT-1215 (retail look at the cold room's smoke). | M |
| 6 | A-03 + A-04 / OT-0010, OT-0066, OT-0073, OT-0081 | **Done 2026-11-13 (lane L5)**: the hidden static visuals need no code (census: no shipped script reaches the ones the engine does not run), the particle systems' and effects' volumes are built (T350). | M |
| 7 | A-02 / OT-0047 + OT-0050 | A static triangle-mesh body is never reported by the grenade/explosion sphere overlap, and the extraction ray cannot hit from inside; explicit stand-ins in code (`Overlaps.cpp:274`, `Queries.cpp`). | M |
| 8 | A-11 / OT-0097 OT-0098 OT-0099 OT-0152 | **Done 2026-11-14** (the tie freeze and the composite as a source; lane L7); remainders traced or proved by census 2026-11-14 ([T165](deviations.md), [postprocess.md](formats/postprocess.md), In the engine): the composite's priority 0 and the effect-off rule are the exe's (`0x48A7A0`, `0x6AC490`; no volume has its effect off), a tie goes to the composite, 318 of 338 volumes are `F1`; the objects' volumes switching and the other views' composites stay [I] with their proof of no shipped reach. | M |
| 9 | A-14 / OT-0151 + OT-0150 | **Done 2026-11-14** (lane L2; T357, known-bugs #260, #261, regress `eye_remanence`, `eye_vignette_crossfade`, `tools/check_eye_post.py`): remanence (the Nightmare's fall's eyelid; the blood kit is applied by nothing) and the vignette cross-fade between two textures are traced and drawn: [formats/postprocess.md](formats/postprocess.md#remanence-slot-6-v-exe-data-2026-11-14). | M and S |
| 10 | A-24 / OT-0325 + OT-0350 | ~~BunnyActor's 167 unnamed field offsets~~ **done 2026-11-13 (lane L8)**: [every offset traced](gameplay/zombie_actor_fields.md), the reset, the data's own phase list, the hanged body's and `m_Offset`'s loot points and the dead zombie's deactivation mirrored; the rest unreachable with proof; the name tag (A-25) mirrored 2026-11-13 and the `+0x18` gate proved null, the hanged and `m_Offset` points and the infected survivor given checks and a regress case ([6.7 to 6.9](gameplay/zombie_actor_fields.md)). | M |

Next five if the ten move: OT-0178 (global parameter 0 fade in the ID-5 sound zones, audible; count the zones first), OT-0261 / OT-0309 (pad look and aim assist, L), OT-0137 (minimap brightness, L; wait for a retail capture), OT-0044 with OT-0013 and OT-0041 (one full-suite round; OT-0044 is audible), OT-0106 / OT-0107 (the sun cascades' hull planes).

### 1.3 Which of them can run in parallel (separate agents, no shared files)

| Lane | Area | Items | Files | Conflicts |
|---|---|---|---|---|
| L1 | gamecode flow | OT-1207 (and OT-1209, OT-1210 afterwards) | Rabbids/Flow or gpe (a new file), library.cpp registration; LyN/Actions only for OT-1209 | disjoint from every other lane |
| L2 | post chain | OT-0147, OT-0151, OT-0150, OT-0101 | Host/Render/Metal PostEffects.mm, ViewSettings.cpp, post shaders; rabbids/vfx/sfx_manager for OT-0101 | shares ViewSettings.cpp with L7: run L2 before L7 or give both to one agent |
| L3 | lighting shaders | OT-0132 (done 2026-11-14), OT-0131 (done 2026-11-14) | Host/Render/Metal basic.hlsl, SfxMat.hlsl, GPUSprite.hlsl, lightmap code, smog.h; LyN/K3D light parser | shares RendererImpl.h with L2 and L7: small header edits, merge main often |
| L4 | materials | OT-0144 (done 2026-11-13) | LyN/K3D/Material.cpp, Host/Render/Metal/Resources.mm | disjoint from L2/L3 apart from Resources.mm comments |
| L5 | world volumes | OT-0010, OT-0066, OT-0073, OT-0081 (+ A-03 chain only if time) | LyN/World, lyn/vfx/modifier, K3D/ObjectVolume.h, K3D/Scene.cpp | disjoint from L4 (material.cpp) if the scene's hidden-instance code is left to this lane |
| L6 | physics queries | OT-0047, OT-0050 | LyN/MotionLibrary/Collision/Overlaps.cpp, MotionLibrary/Queries, physics/motion/extraction.cpp, Physics/Queries.cpp | disjoint from everything above; full physics regress (--texts and `zd_physics`) |
| L7 | render parameters | OT-0097, OT-0098, OT-0099, OT-0152 | lyn/k3d/render_params_manager, LyN/RenderParams, ViewSettings.cpp | after L2 (ViewSettings.cpp) |
| L8 | zombies | OT-0325, OT-0350 | Rabbids/Bunnies | disjoint from every other lane; `--texts` regress. **Done 2026-11-13** |

Lanes L1, L4, L5, L6 and L8 touch disjoint files and can start the same day. L2, L3 and L7 all end in `Host/Render/Metal` and share `RendererImpl.h` or `ViewSettings.cpp`: start L2 and L3 together (small header edits, merge `main` often) and L7 after L2. The full-suite rounds (A-01, A-02's OT-0028, A-05) move baselines: never in parallel with another lane that is merging; do them one at a time at a quiet point. Nothing in L1 to L8 needs a retail answer first, except OT-0137 (A-16), which waits for C-07.

### 1.4 For the user

- **Update 2026-11-14:** the retail checks are now one walk-through, [retail-checklist.md](retail-checklist.md): 13 sittings in story order, each item with the steps, what to look at, what each outcome means and the ids it settles, plus how to report; the 14 sittings below are its source.
- One sitting of retail checks: **section 4** groups the 204 live checks into 14 sittings (C-01 to C-14), each with the place, what to do, what to look for and what each outcome means. The two with the most value for the least time are C-07 (the virucide glow and a minimap screenshot: answers five rows and unblocks OT-0137) and C-06 (the walking speed: one stopwatch run settles the `OBJ_PosSetCut` trace that `a-physics-world.md` Round 3 left switched on).
- Deletable now without a decision: the 52 done rows in the A tables, the 3 retired rows in `c.md`, the 166 rows of `d.md` once its four stale code comments are fixed (section 5). **Done 2026-11-14** except `d.md`: the 52 rows and the 3 rows are deleted, the stale comments and docs are fixed, the counts are recounted, and `d.md` stays (5.3).

---

## 2. Bucket A: traceable and buildable now

Each cluster merges rows that name the same piece; `OT-` numbers are in `docs/open-traces/a-*.md` (physics-world, rendering, sound-misc, player-ui, enemies-combat, flow-gpe) and keep their text. **Visible?** says whether the change can alter a frame, a sound or play (order-only means a different order of identical results). Reach is the open trace's own census where it has one. Every A item is worked as in [roadmap.md](roadmap.md) How to work: trace, transcribe, cite the address at the code, retire the T-row, run `tools/regress.sh` sized to the change.

| Cluster | Item | Rows | S/M/L | Area |
|---|---|---|---|---|
| A-01 | MOTION broadphase k-d tree, the proxies' serial order and the DYN's sweep-and-prune pairs | 4 | 1/0/3 | LyN/MotionLibrary/Collision |
| A-02 | Mesh queries on the MOTION library: triangle-mesh AABB tree, mesh and type-7 overlaps, the entity ray, the resting distance | 4 | 1/2/1 | LyN/MotionLibrary/Shapes |
| A-03 | The engine runs every level object (selective world load): the chain behind the 47 inert classes' objects and scene-only children | 11 | 3/4/4 | LyN/World |
| A-04 | Run-time sector volumes that are not built: particle systems, effects and trails, the FIRe manager | 3 | 0/3/0 | LyN/Particles |
| A-05 | Object pass, reinit, deletion and loader timing against the exe's order | 12 | 7/2/3 | LyN/World |
| A-06 | The .oli text loader and the variant id resolution | 2 | 2/0/0 | LyN/Texts |
| A-07 | Point-triangle distance: the exe's operation order and degenerate branch | 1 | 1/0/0 | LyN/Pilot |
| A-08 | Reflection on the engine side and the .rflxi / .reflx loaders | 4 | 2/1/1 | LyN/Reflection |
| A-09 | Render collection, update-list and light-pick order | 11 | 4/6/1 | Host/Render |
| A-10 | Particle and effect runtime: step timing, random generators, spawn flags, speed types, generator parameters | 19 | 11/7/1 | LyN/Particles |
| A-11 | Render-parameter groups: cross-fade restart, volumes' composite, update sources, per-view blocks | 9 | 3/6/0 | LyN/K3D |
| A-12 | Culling volumes and the sun's cascades: hull planes, far test, view scale, mask pass | 14 | 8/6/0 | Host/Render/Metal |
| A-13 | Lighting shaders and lights: RNM lightmaps, forward smog, fog stencil, instance colour, light multiplier timing | 11 | 6/4/1 | Host/Render/Metal |
| A-14 | Post-process chain: scanner mask objects, remanence, vignette blend, the SFX manager's fades | 5 | 3/2/0 | Host/Render/Metal |
| A-15 | Materials and material animation: undecoded layer classes, instance updates, hidden instances | 13 | 7/5/1 | LyN/K3D |
| A-16 | Views and the minimap picture-in-picture | 8 | 2/2/4 | LyN/Camera |
| A-17 | Shader audit scope and per-texture sampler states | 2 | 0/1/1 | Host/Render/Metal + engine/shaders |
| A-18 | Sound: obstruction path timing, the zones' global fade, the interrupted-voice gate, the multi-player flattening, stop timing | 6 | 5/1/0 | LyN/Sound/SLib |
| A-19 | Action kit and skeleton: init order, KitMerge end, blend/mix visitors, skinned hand-over, which objects compute | 12 | 9/3/0 | LyN/Actions |
| A-20 | EVE: class-13 optional binding records, type-21/22 trigger stock, the one-cue track, the running-sound branch | 5 | 4/1/0 | LyN/Events |
| A-21 | Host side: loader tables, manager reset order, boot quad, console cheats (removed), kit worlds | 5 | 3/1/1 | Host/Tools |
| A-22 | FIRe: ActionScript semantics, timelines, text, gradients, natives without exe code | 12 | 7/4/1 | LyN/FIRe |
| A-23 | Player, pad and camera: look assist, run roll, input order, outfit swap, cinematic cameras | 7 | 1/5/1 | Rabbids/Player |
| A-24 | BunnyActor's remaining branches: pushed list, special timers, damage-type lists (the 167 unnamed field offsets) | 2 | 0/2/0 | Rabbids/Bunnies |
| A-25 | Zombie details: sound transitions, former survivor's HUD tag, grab counter input, voice-kit rank | 5 | 5/0/0 | Rabbids/Bunnies |
| A-26 | Weapons, puppets and projectiles: viewport masks, machine build call site, weapon puppet step, crosshair stick, projectile sound kits, crosshair for a hostile target | 6 | 6/0/0 | Rabbids/Weapons |
| A-27 | Zombie timing gate, water-ray order and the virucide extraction approach | 3 | 3/0/0 | Rabbids/Entity |
| A-28 | Flow and lifecycle items found by round 5: Section_LD, the hanged ragdoll's double 0x3D, the C4 ghost's leak | 3 | 2/1/0 | Rabbids/Flow or gpe |

#### A-01. MOTION broadphase k-d tree, the proxies' serial order and the DYN's sweep-and-prune pairs

- **Rows:** OT-0056, OT-0024, OT-0001, OT-0057 (S 1, M 0, L 3)
- **Where:** LyN/MotionLibrary/Collision (broadphase), MotionLibrary/Queries, MotionLibrary/Ccd; LyN/Dynamics
- **Visible or audible?** order only: which candidates a query, CCD or overlap meets first; no known visible output. Full-suite round, run alone (baselines move).
- **Start from:** k-d tree ctor 0x8E2610, split heuristic 0x915E10 (not decoded), 0x915BD0, 0x911E10, 0x916420, segment walk 0x913A60; proxy serial DAT_00D427C0 and the MTN walk 0x7C8150; DYN pairs 0x7B8F60, COB reference 0x6B9830 (0xBB6C40 / 0xBB66D0), box update 0xB7F900 -> 0xB85B00. Build the manager under the emulator with random boxes first, as `tools/motion_pairs_golden.py` does. OT-0057 is a scan of the world description's +0x1E/+0x1F/+0x20 readers.

#### A-02. Mesh queries on the MOTION library: triangle-mesh AABB tree, mesh and type-7 overlaps, the entity ray, the resting distance

- **Rows:** OT-0028, OT-0047, OT-0050, OT-0055 (S 1, M 2, L 1)
- **Where:** LyN/MotionLibrary/Shapes, MotionLibrary/Collision (Overlaps.cpp), MotionLibrary/Queries (WorldQuery.cpp, ray_*.cpp), physics/motion/extraction.cpp, Physics/Queries.cpp
- **Visible or audible?** OT-0047 and OT-0050 are visible: a grenade or explosion sphere never reports a static triangle-mesh body (Overlaps.cpp:274 returns false), and the virucide extraction's ray hits nothing from inside. OT-0028 is order only (tree = the pair order into the patch sort 0x909270).
- **Start from:** OT-0028: builder 0x884FB0 (top-down split), 12-byte quantised nodes 0x889880, box query 0x886F40 (round-4 plan in the row; full-suite round). OT-0047: caller 0x100407A0 in the DLL, neighbours of 0x889880/0x886F40. OT-0050: `physics::Interface` vt+0x80 with flag 0x2 on an entity, mask 0x20000, exe 0x72E2F0; per-shape rays exist in `LyN/MotionLibrary/Queries/Rays.cpp`. OT-0055: `MOTION_WorldRestingDistanceSet/Get` are the exe's no-op stub 0x829D80 with 0 DLL call sites, so only the default's value and its readers are left.
- **Update 2026-11-13 (MOTION 2):** OT-0028 done (the mesh tree's build and both walks, every mesh query's triangles in the tree's order, `motion_mesh`), OT-0047 done (the sphere-mesh and box-mesh overlaps against the exe, the zones' vt+4 twins too; the capsule overlap has no caller), OT-0055 and OT-0057 closed by proof (motion_library.md 8.4, 11); OT-0050 stays (reachable: the extraction's `0x87E910`, flag 2) and OT-0444 narrows to the capsule zone against a static group-12 mesh (`zd_physics --motion-census`). N-A-15's tree half is done.

#### A-03. The engine runs every level object (selective world load): the chain behind the 47 inert classes' objects and scene-only children

- **Rows:** OT-0008, OT-0011, OT-0038, OT-0039, OT-0070, OT-0074, OT-0010, OT-0046, OT-0048, OT-0064, OT-0036 (S 3, M 4, L 4)
- **Where:** LyN/World (+ obj, grp), LyN/K3D/Scene.cpp, host/tools/player_session
- **Visible or audible?** visible where a shipped script shows a hidden visual of an object the engine does not run: Safe House `DEC_MAP_SafeHouse_MC_Home_crossablepart`, the DayRain fog volumes _1 to _3, a nursery visual (OT-0010: 506 .vii lack the render-at-start bit); a MOTION hit on an unrun object returns a component-less stand-in (OT-0070).
- **Start from:** one prerequisite chain (the A1 round-3 note): the add walk 0x60D560 takes the 47 inert classes' objects and the scene-only children into the lists, the visibility manager's items 0x63F550, then the scene's static draws handed over; T22, T26. OT-0046: the kit worlds are loaded at boot in the exe (0x45B830, groups 0x7E0D40). OT-0036: 0x631930 merges each modifier's vt+0xB4 box (only some classes override). OT-0064: 0x631E40 inserts before the first modifier whose class key (+0x18) is greater, registry 0xB7E410. Changes what every level state loads: a full-suite round.
- **Status (2026-11-13, lane L5), OT-0010 only: closed without code** - of the 264 objects whose visual lacks the render bit, 184 are named by an AI instance, an event track, a group or a table (the engine takes an object into the world when it is first named) and 80 by nothing that can act on an object, so no shipped script shows a hidden visual of an object the engine does not run (deviations.md T25 (4), formats/visual.md Rendered at start, `tools/check_world_volumes.py`). The rest of A-03's chain (the 47 inert classes' objects, scene-only children) is untouched.

#### A-04. Run-time sector volumes that are not built: particle systems, effects and trails, the FIRe manager

- **Rows:** OT-0066, OT-0073, OT-0081 (S 0, M 3, L 0)
- **Where:** LyN/Particles (modifier), K3D/ObjectVolume.h (a `particleVolume` provider beside `lensFlareVolume`), LyN/Objects
- **Visible or audible?** 737 sector-masked objects (620 with no other volume) are placed by position instead of their volume; the census knows no shipped view that shows it, so possibly none.
- **Start from:** 0x538730 (with an empty emitter list +0x160 the item's own box 0xB770C0 on +0x184, else the union of the emitters' boxes), 0x538C70, 0x7595E0; the occluder volumes are already built (`OccluderFile::volume`, OT-0073 round 4). Compare `ZD_FIND` sector lists before and after, then the renders.
- **Status (2026-11-13, lane L5): done** - particle volume `LyN/Particles/ParticleVolume.cpp`, `ParticleVolume.h` (0x538730 / 0xB6FBC0 bit for bit under Unicorn, `particle_volume`), `vfx::Modifier::prepare`, `k3d::objectVolume` class 10 and 18; 485 of the 737 objects are prepared and placed by the item's box (125 placements reach more sectors), the rest by the volume as made; the effects' (2 objects) as made; FIRe's and the trails' volumes are traced and not built (no placed object). **2026-11-13 (second pass): done** - the render's uses of the volume (the item's cull `0x47D820` -> `0xB70D30` and sort centre `0x4D10D0` -> `0xB66800`, the mesh emitters' meshes as child items with their own key), the preparation's sector gate `0x602FE0`, the init walk's timing (`k3d::BuildActivity`) and the item's dirty flags (OT-0117, OT-0164, T350, known-bugs.md #256). Left: the instanced geometry's axis-aligned volume (`+0x534`, no traced reader), the exe's re-placement at a streamed state (`0x63C700`), whether the other modifiers' preparations are gated; a retail look at a play session's smoke and the Buckingham falling wood. docs/formats/vfx.md The volume, deviations.md T350, `tools/check_world_volumes.py`.

#### A-05. Object pass, reinit, deletion and loader timing against the exe's order

- **Rows:** OT-0013, OT-0041, OT-0044, OT-0025, OT-0033, OT-0034, OT-0040, OT-0012, OT-0009, OT-0061, OT-0071, OT-0264 (S 7, M 2, L 3)
- **Where:** LyN/World (objects.cpp, query_filters), LyN/Zones, LyN/Motion/MotionSetup, host/tools/player_session
- **Visible or audible?** callbacks of destroyed objects land one frame earlier (OT-0013); OT-0044 is observable and audible (a copy that applied at the pass's start still applies once after an earlier rank switches it off: the Safe House hanging zombie's booh signal, 45 sounds against 1 or 42); the rest is order inside a frame or a load.
- **Start from:** deletion queue 0x6014C0 (count 1, second visit, 5 ms budget), the reinit walk 0x601CF0 -> 0x632250 and 0x6CDCF0, the object pass 0x601010, level swap 0x610FD0 / 0x60E420, copies' sweep 0x601BC0 and 0x6311A0, the table modifier's vt+0xC0 0x73B400 (sets the 0x4000000 flag), loader thread 0x63AE00 / 0x63B230. OT-0013 and OT-0041 are full-suite rounds with re-stored baselines (their rows carry the written plans); OT-0044 waits on the same change (the init walk running inside the pass, T22), so do the three in one branch.

#### A-06. The .oli text loader and the variant id resolution

- **Rows:** OT-0016, OT-0018 (S 2, M 0, L 0)
- **Where:** LyN/Texts
- **Visible or audible?** none known (the layout is read off the data; entries are found by rank).
- **Start from:** 0x709E40 (lookup in the file's own id map), 0x6E2950 (variant from the pointer array +0x1C), loader 0x70A190; the `.oli` class itself still goes through LyN's serializer and is not found by its strings.

#### A-07. Point-triangle distance: the exe's operation order and degenerate branch

- **Rows:** OT-0014 (S 1, M 0, L 0)
- **Where:** LyN/Pilot
- **Visible or audible?** none (4 degenerate triangles of 209,782 in the 120 .nav files; the branch already exists).
- **Start from:** 0x407B00 (583 instructions of x87 and SSE; helpers 0x402C90 and 0x403790); transcribe from the disassembly and add it to `tools/pilot_edge_golden.py`.

#### A-08. Reflection on the engine side and the .rflxi / .reflx loaders

- **Rows:** OT-0003, OT-0068, OT-0213, OT-0214 (S 2, M 1, L 1)
- **Where:** LyN/Reflection (new home) + Rabbids/Reflection
- **Visible or audible?** structural; OT-0213/0214 settle what a .reflx lacking a field or carrying an unregistered hash does (111 such hashes in PC_Actor.reflx).
- **Start from:** `ClassRegistrator` and the apply of .reflx over .rflxi move from Rabbids/Reflection into the engine, keeping the key lookups as the gamecode's interface; AI re-init 0x7032B0 (applies the .reflx again: 0x704790, 0x7043D0); the RFXI loader is not traced.

#### A-09. Render collection, update-list and light-pick order

- **Rows:** OT-0110, OT-0116, OT-0117, OT-0118, OT-0119, OT-0120, OT-0129, OT-0153, OT-0154, OT-0155, OT-0164 (S 4, M 6, L 1)
- **Where:** Host/Render, LyN/K3D (visibility.cpp, gpu_sprite), Host/Render/Metal (lights.mm, forward.mm)
- **Visible or audible?** ties between equal sort keys only; a census of 55 regress transparency lists found ties between different items in 19 and none changed a render (OT-0116).
- **Start from:** sector item arrays: insertion 0x4A1CC0, re-sort 0x4A25C0, search 0x4A2230 (equal distances in reverse insertion order); render update list DAT_00D940E0 (0x48D6C0 / 0x48D720, run by 0x48D630); sphere light pick 0x4CF280 / 0xB70AF0; particle sort centre (done 2026-11-13: union of sub-systems' boxes 0x538730, 0x538C70, 0xB6FCC0, item matrix 0x4C2B90). OT-0164's 'sorts each mesh particle on its own' half is stale (mesh particles are one item since 2026-11-11).

#### A-10. Particle and effect runtime: step timing, random generators, spawn flags, speed types, generator parameters

- **Rows:** OT-0082, OT-0083, OT-0084, OT-0111, OT-0146, OT-0134, OT-0138, OT-0139, OT-0142, OT-0157, OT-0158, OT-0159, OT-0160, OT-0161, OT-0162, OT-0163, OT-0165, OT-0112, OT-0113 (S 11, M 7, L 1)
- **Where:** LyN/Particles (particles.cpp, pam.cpp, modifier.h), LyN/K3D/GpuSprite, Gear/Math/Random.h
- **Visible or audible?** visible, subtle: where the exe steps only the items its render reaches, the engine steps every registered applied system; the particles draw their own per-emitter generator instead of the shared 17-bit and four-lane ones; velocity inheritance (PAMFlags 0x40000), speed 0xF and orientations 5, 6, 0x10 fall to defaults.
- **Start from:** 0x538420 -> 0x538480 (steps), prewarm; particle spawn 0x4E60A0 draws the four-lane generator DAT_00D91CB0 and the per-particle draws DAT_00D91CC0 (17-bit), table DAT_00DB9360 (the SLib draws already share it: OT-0181 done); subFxSeti: generator restart 0x490420 (command 0x100C01 type 0, type 6, param 0x3C), param 3 0x4D36F0, generator parameters 0x48FB50; mesh emitter angles 0xB62440; GPUSprite packs 0x4FB450 -> 0x499320, 0x499280. OT-0134 is the umbrella of the effect-runtime limits (T42, T43, T47, T38).

#### A-11. Render-parameter groups: cross-fade restart, volumes' composite, update sources, per-view blocks

- **Rows:** OT-0072, OT-0090, OT-0097, OT-0098, OT-0099, OT-0100, OT-0103, OT-0143, OT-0152 (S 3, M 6, L 0)
- **Where:** LyN/K3D (render_params_manager), LyN/RenderParams, Host/Render/Metal (ViewSettings.cpp, RendererImpl.h)
- **Visible or audible?** visible: two blocks tied at the top priority restart the group's cross-fade every update so the group freezes at the view output copied at the switch (0x6A7C50; known-bugs #7 and #153); (2026-11-14: the view-output copy and the volumes' composite are mirrored, the Nursery floor fall's post-processing returns over 2 s; check_nursery_fall_post.py) the objects' class-40 blocks' switching is not an update source.
- **Start from:** 0x6A6940 (the update), 0x6A7C50 (cross-fade copy), 0x6A94F0 (group blend), 0x6AADC0 (smog group), 0x7E7730 / 0x7E8750 (MDF_Getf/Setf offsets for keys 202-204, 302, 400-402, 500-502); only view 0 (the TV's) is updated, kit-world blocks arrive with the session kit.

#### A-12. Culling volumes and the sun's cascades: hull planes, far test, view scale, mask pass

- **Rows:** OT-0079, OT-0105, OT-0106, OT-0107, OT-0108, OT-0123, OT-0124, OT-0125, OT-0126, OT-0128, OT-0145, OT-0149, OT-0167, OT-0169 (S 8, M 6, L 0)
- **Where:** Host/Render/Metal (Shadows.mm, shadowFiltering, scene.mm), LyN/K3D (visibility.cpp)
- **Visible or audible?** visible at the edges: skinned draws are culled by the sphere around the .geo's stored box (the exe: the instance's volume through its item matrix 0x47D820 -> 0xB70D30), the cascades' collection volume is the ortho box instead of the hull, the sun's mask has no quarter-size pass.
- **Start from:** cascade hull planes (+0x60 record from the tail of 0x49DA40; welded hull 0xB72F10 of 8 points, clip 0xB72650 against four planes; 0x47C670 via 0x4B4150), mask pass 0x4B4BA0 (tech_SunLR_Edge / Stencil / Copy), 0x4B4950 (first frame returns 0), view scale 0x47C7B0 (min(_11,_22) x 0.6553853), spot box 0xB79080, refraction collection 0x4A93C0; the oriented-box group tests 0xB65A20 / 0xB70D30 are golden-checked already (`tools/occluder_golden.py`) and `groupsHideOrientedBox` / `acceptsOrientedBox` are the pieces to use.

#### A-13. Lighting shaders and lights: RNM lightmaps, forward smog, fog stencil, instance colour, light multiplier timing

- **Rows:** OT-0077, OT-0078, OT-0089, OT-0102, OT-0104, OT-0127, OT-0130, OT-0132, OT-0133, OT-0166 (S 6, M 3, L 1; OT-0131 closed 2026-11-14)
- **Where:** Host/Render/Metal (basic.hlsl, SfxMat.hlsl, GPUSprite.hlsl, lights.mm, lightShaft.hlsl, crackDirt.hlsl), shaders/rabbids, lyn/k3d/light*
- **Visible or audible?** visible and reached by shipped data: ~~75 RNM entries (129 RNM maps, `USE_RNM`) are drawn as a plain lightmap (OT-0132)~~ **done 2026-11-14**; transparent forward draws behind a smog volume read no smog (OT-0131, closed 2026-11-14: it showed in the Brick Lane freezer, where the cold room's smoke particles are forward layers inside the volume, and by 13 pixels at the gas station; the Bucks-out volume (z -64.5, in the Front Gates cases' logs) changes none of the renders); the wound projector has no sun (OT-0089); CrackDirt write masks (OT-0133).
- **Start from:** ~~OT-0132: lighting.md:469, `Textures.cpp` (the old `lightmap` source) already parses `rnmKeys[3]`, the PC cache blob of `precompLighting` `USE_RNM` (sampler +0x1438, stages 9-11)~~ done (OT-1216 retail check, OT-1217 the samplers' byte 5); OT-0131 (done): `ComputeForwardFogAndSmog` in `smog.fxh`, `0x4C96C0`; fog quad 0x4C3550 (stencil bit); light multiplier queue 0x4B1CC0.

#### A-14. Post-process chain: scanner mask objects, remanence, vignette blend, the SFX manager's fades

- **Rows:** OT-0147, OT-0150, OT-0151, OT-0101, OT-0148 (S 3, M 2, L 0)
- **Where:** Host/Render/Metal (PostEffects.mm, ViewSettings.cpp), LyN/K3D, Rabbids/Effects (sfx_manager), drc/macro_map
- **Visible or audible?** visible: PostProcessMask objects (K3D_material_PostProcessMask, 68 materials: the scanner-highlighted pickups) are not drawn into the mask texture, so the colour remap, box blur and fullscreen colour cover the whole screen (known-bugs #6); remanence (2 .rdp: Eye and _kit_PC_character_Blood) and a vignette blend between two textures (66 settings have vignette textures) are absent.
- **Start from:** OT-0147: mask texture 0x4B8950 / 0x4B9120 (bug 0x4B9604); OT-0151: post slot 6, mask bit 6, group 0x1000, fields +0x190 / +0x194 / +0x1A0, half-size accumulation buffer; OT-0150: `ENABLE_VIGNETTING_BLEND`, old texture +0x2D0, factor +0x2D4, group blend 0x6A94F0; OT-0101: `Exec_FadeToBlack/White` 0x1028DBC0 / 0x1028DBF0 (1 s) and the GamePad map's fades 0x10216770 are not registered.

#### A-15. Materials and material animation: undecoded layer classes, instance updates, hidden instances

- **Rows:** OT-0080, OT-0086, OT-0087, OT-0088, OT-0092, OT-0093, OT-0096, OT-0121, OT-0122, OT-0135, OT-0136, OT-0144, OT-0168 (S 7, M 5, L 1)
- **Where:** LyN/K3D (material.cpp, material_anim/, scene), Host/Render/Metal (Resources.mm, VisualItems.mm), Rabbids/Effects
- **Visible or audible?** OT-0144 (closed 2026-11-13) was visible in two places only: the Front Swamp and Thames shelters' lamp (its LDRBloom base layer was a white stand-in, its BasicRabbids layer hidden) and the Safe House manhole plate's glow; the other 89 materials draw as before; OT-0093 draws level visuals with a material animation as run-time items; OT-0087 only SplashRabbids' and the Projector's layer parameters are mirrored.
- **Start from:** material anim instance update 0x529FF0 -> 0x52A470; UV mappers 0x4ECB50 / 0x4EC900 (SplashRabbids), 0x4FF5E0 / 0x4FFA20 (BasicRabbids); SfxMat skinned tech_ZOnly (spot shadow of splash layers, 0x499AA0); 0x63DAC0 (skinned binding hand-over, OT-0122); OT-0121 `SFX_MaterialSetup` 0x1011ECE0 is mirrored but no shipped run applies it (reachability to confirm, may move to B).

#### A-16. Views and the minimap picture-in-picture

- **Rows:** OT-0085, OT-0091, OT-0094, OT-0095, OT-0109, OT-0114, OT-0137, OT-0141 (S 2, M 2, L 4)
- **Where:** LyN/Camera, LyN/K3D, Host/Render/Metal, Host/Render/Metal
- **Visible or audible?** visible: the retail minimap plan reads about 0.45 to 0.5 of the engine's brightness (floors (8,30,48) against (7,62,109), outlines (17,55,58) against (11,109,121)), cause not found (OT-0137); coplanar draws keep the first draw's mark in the engine and the last in the exe (OT-0085, needs a depth prepass).
- **Start from:** OT-0137 candidates named in the row: the albedo bias factor 2 dropped (x0.5) or the AO apply 0x51A570 contrast 0.55 (x0.45); the view's render parameters 0x607270 / 0x6A6940, post chain 0x4B8F70; which TV target shows where the minimap view draws nothing is untraced. OT-0085: depth prepass 0x4CA930 (stencil 0x01), then LESSEQUAL with no depth writes. OT-0091: CAM_View3Dto2D 0x649DF0 -> 0x48C7A0. A retail PC capture of the minimap would settle OT-0137 (see C-07).

#### A-17. Shader audit scope and per-texture sampler states

- **Rows:** OT-0115, OT-0156 (S 0, M 1, L 1)
- **Where:** Host/Render/Metal + engine/shaders, Device.mm
- **Visible or audible?** OT-0115: the diffuse's address modes are used since 2026-11-12, the filter bits and other slots are not; OT-0156: the 1,838 PC cache shader entries were not disassembled instruction by instruction (cache entries prove compilation, not use).
- **Start from:** sampler +0x4E (U) / +0x4F (V), 0x54D430; a census of 25,324 textures found all wrap except 7; `docs/formats/shader-audit.md`.

#### A-18. Sound: obstruction path timing, the zones' global fade, the interrupted-voice gate, the multi-player flattening, stop timing

- **Rows:** OT-0182, OT-0178, OT-0180, OT-0198, OT-0223, OT-0224 (S 5, M 1, L 0)
- **Where:** LyN/Sound/SLib (propagation.cpp, system.cpp, smp.cpp), Rabbids/Audio/Sound
- **Visible or audible?** audible and subtle. OT-0178 is the largest: `SoundManager::update` (0x102A51A0) does not fade global parameter 0 (+0x254) by whether the listeners are inside ID-5 sound zones (count the shipped zones before sizing it); OT-0223/0224 move a stop or a missing child by one update.
- **Start from:** OT-0182: the two path requests 0x5CF760 read on the next update unless pending (status 2); OT-0180: the gate 0x5C2940; OT-0198: the instance loop flag +0xC; OT-0223: children created at 0x5DAED0 -> 0x5DB5A0; OT-0224: request 0x5D5560(2) and the stop 0x5D5500 (re-baseline the sound goldens in one commit). Sound-audit rows SA-010, SA-014, SA-027 relate (no shipped data reaches SA-014 and SA-027 per the audit).

#### A-19. Action kit and skeleton: init order, KitMerge end, blend/mix visitors, skinned hand-over, which objects compute

- **Rows:** OT-0173, OT-0206, OT-0179, OT-0194, OT-0202, OT-0203, OT-0204, OT-0205, OT-0199, OT-0201, OT-0175, OT-0211 (S 9, M 3, L 0)
- **Where:** LyN/Actions (modifier.cpp, tree/*), LyN/Skeleton
- **Visible or audible?** possibly visible in first frames of poses: the trace-led attempt at OT-0205 (KitMerge end 0x8062D0) was reverted because it lowered the first-person camera by 0.21 m for 150 frames during the backpack kneel; OT-0201 computes skeletons of unseen objects (the exe only visible ones).
- **Start from:** component init 0x75B7C0 (vt+0x24) against the AI modifier's reset 0x7032B0 (vt+0x1C) around 0x601E90 / 0x632250 (OT-0173 round-3 trace); 0x857EC0 / 0xB7DBF0 (replaced slots); 0x7813C0 / 0x7806F0 / 0x77E0E0 (blend and mix weights); visitor 0xC9DC70; 0x71B220 / 0x71B1C0 hand-over; render pass 0x63B910 -> 0x63B9C0 -> 0x63D8B0; check with `zd --bone-reads` (gore.md 7.2) and the idle/walk goldens. Do OT-0205 last: it must explain the camera drop first.

#### A-20. EVE: class-13 optional binding records, type-21/22 trigger stock, the one-cue track, the running-sound branch

- **Rows:** OT-0187, OT-0188, OT-0189, OT-0208, OT-0231 (S 4, M 1, L 0)
- **Where:** LyN/Events (EventModifier.cpp, track_list.cpp, tracks/trigger.cpp)
- **Visible or audible?** none known (all 250 shipped files parse; OT-0231 needs a behavioural check against 0x770B90 with DAT_00D93A68 == 0).
- **Start from:** find the class-13 serializer next to 0x6FE970 / 0x6FFBF0; 0x463890 listeners and the 0x8C-byte stock; apply 0x770770; 0x770B90.

#### A-21. Host side: loader tables, manager reset order, boot quad, console cheats (removed), kit worlds

- **Rows:** OT-0170, OT-0190, OT-0191, OT-0192, OT-0207 (S 3, M 1, L 1)
- **Where:** Host/Tools (player_session, player_session_level), host/devconsole (removed 2026-11-14), Rabbids/Inspection and Rabbids/TestSupport (was Library/Tools/Tools.cpp), boot_sequence
- **Visible or audible?** none in play (tools and load ordering); OT-0207 is the console's `god` / `notarget`: `god` is the DLL's m_CheatMode_God (Universe +0x106B, 0x101242B0), `notarget` has no DLL counterpart.
- **Start from:** 0x610FD0 / 0x601880 / 0x102E0D30 (manager reset and camera unregistration at the commit); 0x480D90 / 0x48DB00 (the launch screen quad; 0x48E770 already traced for STR); the kit worlds' remaining objects (OT-0170: the jingle's sequencer `SND_Seq_ActivateUpgradeWeapon` was not seen to evaluate its tests headless).

#### A-22. FIRe: ActionScript semantics, timelines, text, gradients, natives without exe code

- **Rows:** OT-0239, OT-0242, OT-0244, OT-0245, OT-0250, OT-0314, OT-1206, OT-0315, OT-0316, OT-0317, OT-0319, OT-0293 (S 7, M 4, L 1)
- **Where:** LyN/FIRe (+ as/, display_list/, tess/), LyN/Strings
- **Visible or audible?** HUD text and gradient details; most halves already closed by census in round 4 (setMask, HTML subset, list order, .fir constants: see the rows' PARTLY notes). What stays: the x87-precision parseFloat (OT-0314: FIRe sets 64-bit precision itself, 0xABFC30 / 0xACD3C0), the `_width` bounds function 0xB0C8C0 / 0xB0A790 (OT-1206), the HUD draw target 0x4C1050 (OT-0316), the .ffd font loader (OT-0317, OT-0319 font +0x4E), the dispatcher 0xB201F0 end to end (OT-0244), natives the movies call (OT-0315), the STR count 0x4AAF70 world gate +0x4178 (OT-0293).
- **Start from:** each row's PARTLY/OPEN note names the traced half; the shipped movies' reach censuses are in fire.md 8.10.

#### A-23. Player, pad and camera: look assist, run roll, input order, outfit swap, cinematic cameras

- **Status (2026-11-14):** OT-0274 closed (the third-person puppet is made by `SetupPuppets` when a view wants it; T100 retired) and the pad look's leftovers done (serializer masks, the snap vector and view projections checked under Unicorn, `aim_snap`): [open-traces/a-player-ui.md](open-traces/a-player-ui.md), Round 7. OT-0261, OT-0309, OT-0237, OT-0254, OT-0290 and OT-0304 are as before.

- **Rows:** OT-0261, OT-0309, OT-0237, OT-0254, OT-0274, OT-0290, OT-0304 (S 1, M 5, L 1)
- **Where:** Rabbids/Player (PlayableActorSenses.cpp, HumanPuppetFPSArms.cpp, player_manager*), Rabbids/Camera
- **Visible or audible?** OT-0261 / OT-0309 is the pad's look: `lookInput` is a different (blend-rate) model from 0x100EFA70 (springs, ramp timers, 90-degree timers, aim assist via the aiming-help manager 0x102B4280 and `rabbids::AimingHelper` 0x102B2050 on the zombie bodies, and the keyboard's strafe tracking); the PC options page has a `noAimingAssist` switch (+0x10D3), so the retail PC game has an assist. Visible on a gamepad. About 900 decompiled lines; the calibration-curve half is B (all 0).
- **Start from:** 0x100EFA70 as a whole, with the offsets and data in firearms.md 7.4; OT-0237: the run roll sets Spine2 through SKL_OwnerRotationSet 0x10078E90 and reads CamProp1 after it; OT-0254: outfit by the save's shape 0x1026D7E0 / 0x1026E7C0 / 0x1027B0D0, rain channels; OT-0274: tried and reverted (the survivor third-person puppet's creation order and its generator draws 0x102BD180); OT-0290: one-frame input order (a full-suite round); OT-0304: the four cinematic-camera callers besides the two mirrored setters (0x102E07D0 / 0x102E0890).

#### A-24. BunnyActor's remaining branches: pushed list, special timers, damage-type lists (the 167 unnamed field offsets)

- **Rows:** OT-0325, OT-0350 (S 0, M 2, L 0)
- **Where:** Rabbids/Bunnies
- **Visible or audible?** possible gameplay difference in zombies' reaction timers and damage handling; unknown until the diff is done.
- **Start from:** a displacement scan of 0x10093000-0x100AF000 lists 167 field offsets in +0x360..+0xF40 that no actor source names (writers: 0x100933C0, 0x10093820, 0x10093C00, 0x100994A0, 0x1009B940, 0x1009A930; readers: 0x1009FDF0, 0x10097A20, 0x1009EA40, 0x1009EC70, 0x100A0B90, 0x100AEF50). The work is the function-by-function diff of those readers against BunnyActor.
- **Done 2026-11-13 (lane L8)** [V]: [gameplay/zombie_actor_fields.md](gameplay/zombie_actor_fields.md) accounts for every offset of `0x468..0xEF8` (the 167 were mostly other classes' offsets, the behaviour table's rows, the embedded callbacks' members and the second words of 8-byte fields; the six listed readers are: `0x1009FDF0` the attack base's default hit, of behaviour `0x1F`, which nothing makes; `0x10097A20` the player's jammer-flicker curve test inside the actor's vt+`0x50` tail, already mirrored; `0x1009EA40`, `0x1009EC70` and `0x100AEF50` the `BunnyActorShield` class's update and attack, of which the data has no object; `0x100A0B90` the chase's update, already mirrored). Mirrored: the reset's every clear, `m_ScriptPhases` from the data (the infected former survivor keeps it), the take's hanged-body generics and `m_Offset`, the start's loot modifier, and vt+`0xBC`'s deactivation (a dead zombie is destroyed when its object stops applying; `zombie_type_stuck` and `horde_m03` change). Left: the unreachable paths, each with its proof. Follow-up 2026-11-13: the former survivor's name tag (A-25's OT-0351 / OT-0354) is mirrored (the HUD's tag list and events, the actor's positioning and removal; no shipped HUD movie has a listener or the clip, so nothing is drawn: zombie_actor_fields.md 6.7), `+0x18`'s gate is proved null (6.8; OT-0668), the sector activity behind the two output changes is verified (6.9), and `--loot-callbacks`, `--gamertag` and `--object-activity` with `check_zombie_actor_fields.py` / `check_infected_survivor.py` check the rest. Check: `tools/check_zombie_actor_fields.py`.

#### A-25. Zombie details: sound transitions, former survivor's HUD tag, grab counter input, voice-kit rank

- **Rows:** OT-0326, OT-0351, OT-0354, OT-0352, OT-0353 (S 5, M 0, L 0)
- **Where:** Rabbids/Bunnies, behaviours/bunny
- **Visible or audible?** small (the gamertag tag of a former survivor, +0xE7A, 0x10094640 tail, FIRe event gamerTagAdderEvent: **done 2026-11-13**, invisible in the shipped data): the voice-kit component rank used by each zombie sound item, the parameter-10 sound transitions and m_Type / bZombie reads (0x10085A50).
- **Start from:** OT-0351 / OT-0354 are one item (the same row twice); OT-0352: +0x2D1C..+0x2D24 are written only by 0x101989F0 (a smoothed high-pass of io::Interface vt+0x7C when a pad is attached) and read by 0x100A20A0, 0x100D2D..; OT-0353: every call in the gamecode passes rank 0, the exe's callers are the Entity wrappers 0x1025C000 / 0x1025C020 / 0x1025C040 (vtable slots).

#### A-26. Weapons, puppets and projectiles: viewport masks, machine build call site, weapon puppet step, crosshair stick, projectile sound kits, crosshair for a hostile target

- **Rows:** OT-0327, OT-0329, OT-0330, OT-0332, OT-0335, OT-0356 (S 6, M 0, L 0)
- **Where:** Rabbids/Weapons, puppet, projectiles
- **Visible or audible?** order or presentation only; OT-0356 (the crosshair frames for a hostile target, weapon vt+0x140 -> 0x10052C60, the HUD crosshair's vt+0x1C call) is the one that could be seen.
- **Start from:** weapon vt+0xA0 (masks), vt+0xC machine build 0x100514A0, puppet movement step 0x102751C0 (vt+0x70, 0x10274320, vt+0x74), crosshair stick vs the input map device (+0x6C vt+0x18), projectile vt+0x64 / 0x74 / 0x84 and the machine's vt+0x54.

#### A-27. Zombie timing gate, water-ray order and the virucide extraction approach

- **Rows:** OT-0340, OT-0341, OT-0342 (S 3, M 0, L 0)
- **Where:** Rabbids/Entity, bunny, behaviours/player (PlayerInteraction.cpp)
- **Visible or audible?** OT-0340 moves only the tools' pre-session window (the main session decides; needs re-stored zombie baselines); OT-0341 decides a footstep-signal / water-ray order; OT-0342: the extraction's direct teleport does not use the host's shared reach sweeps (see C-02 for the retail check).
- **Start from:** game flow flags_ bit 0 set / bit 4 clear (0x10288E70); Callback_AfterPhysics_Update 0x10085A20 -> 0x100867A0 -> 0x102754D0 against AfterPhysics_CB; behaviour 0x56: 0x100F7460 / 0x100FE650 / 0x100F94D0 (the walk-in of 0x101049C0 is done since OT-0402).

#### A-28. Flow and lifecycle items found by round 5: Section_LD, the hanged ragdoll's double 0x3D, the C4 ghost's leak

- **Rows:** OT-1207, OT-1209, OT-1210 (S 2, M 1, L 0)
- **Status (2026-11-14):** OT-1207's leftovers done: what applies the 14 sections that wait is traced ([gameplay/flow/scripts.md](gameplay/flow/scripts.md), Section_LD) and `Test_Section_LD_PathChosen` is registered; `section_ld` lets the scripts apply the Circus's, the Nurse's and the Speciaux section.
- **Status (2026-11-13):** OT-1207 done (`Section_LD` registered and mirrored, `Rabbids/Gameplay/Traversal/`, `section_ld`) and OT-1209 closed as faithful (the exe's own signal arithmetic, known-bugs 250, T336 retired): [open-traces/a-flow-gpe.md](open-traces/a-flow-gpe.md), Round 6. OT-1210 is open.
- **Where:** Rabbids/Flow or gpe (new `Section_LD` class), Rabbids/Puppet + LyN/Actions, wor + gpe/c4_wall
- **Visible or audible?** OT-1207 is the biggest gameplay piece: `rabbids::Section_LD` (hash 0xC363BD6E, size 0x150) is unregistered but its start is not inert, 62 objects in 193 level states (the Revisit worlds: MBrkLnCh_Revisit_DAYNIGHT_LD 12, MBrkLnRF_Revisit_DAY_LD 11, MThaToBe_Revisit_DAYNIGHT_LD 10, MBrkLnSM_Revisit 7, Front_Revisit_LD 6, MBukPaPa_Revisit_DAYNIGHT_LD 4, BrkLnGS_A_Revisit_NIGHT_LD 3, BrkLnNur_Revisit_LD 2; and the story worlds MBrkLnRF_M08_RavensFlat_LD 3, MBrkLnCh_M13_SaveTheGirl_LD 2, MThaTo_M10_CallForEvac_LD 2); OT-1209 changes nothing visible (the mode set is the same); OT-1210 leaks one object (4 KB heap, 0.14 to 0.38 MiB GPU) per load of the Supermarket.
- **Start from:** OT-1207: registration 0x10247710, vtable 0x10344618, start 0x10247250 -> 0x10246DE0 (picks one path: Choice 1 `MTH_IntRandSeed` among the paths whose id list holds the AI director's dataset id, Choice 3 `Path_Forced_Id`), 0x10246F10 (apply or unapply its objects, run trigger lists 0x102FE8D0, draw random objects with the gamecode's 17-bit generator), update 0x10247260. OT-1209: `ZOMBI --headless --ragdoll-slots --every 1` on the supermarket (`tools/check_hanged_scare.py`), `NodeAnim::signalsCross` 0x776E50, `startDirect` 0x10253F60 / 0x10263860. OT-1210: C4_Wall::stateApply 0x10183C90, destructor 0x10183B60; `perf_bench --scene load_loop`.

### 2.1 Sweep-found markers with no open-trace row (N-A)

Found by reading every code comment and `LOG_WARN` that says not mirrored, not traced or not implemented (515 lines in `engine/src` and `tools`: 147 name an address that an open-trace or deviations row also names, the rest are leaf comments under an existing T-row) and the docs written after 2026-11-11. None of these has an `OT-` row. Reachability is **not** censused for them: the first step of each is the trace of the cited address, and a trace that finds no data reaching it moves the item to B. Give each the next free OT number when it is worked (the file's rule 7).

| Ref | Where | Missing piece | Size, area, effect |
|---|---|---|---|
| N-A-01 | ActorDamage.cpp:179, actor.h:338 | slib::ai vt+0x140 with the puppet's object after Callback_Paf (Actor vt+0xB8 0x102553C0 -> 0x100106E0; vt+0xBC 0x10255420) is not mirrored | S; Rabbids/Entity; possibly audible (the sound environment's emitter registration) |
| N-A-02 | ActorDamage.cpp:333, actor.h:316 | the Actor update's effects' timers (0x10255AC0) are not mirrored | S; Rabbids/Entity |
| N-A-03 | BunnyActor.cpp:424, BunnyActor.h:507 | the puppet's CharacterVFX at a zombie's death (0x10266250) and a screamer's aura and burst let go (0x10269D90, 0x10269D20), the hanged one's rope (0x10098600) are not mirrored | S; Rabbids/Bunnies, vfx; visible if the effects are authored |
| N-A-04 | DRCManager.h:295 | the macro map's 0x102ACCF0 is not mirrored (macro_map.md names it) | S; Rabbids/Managers, drc |
| N-A-05 | BunnyController.cpp:224 | the transitions' actions of the four other grab states besides the grab-bite (0x100B0510) and their behaviours are not mirrored | S; census of which grab states the data reaches first |
| N-A-06 | PlayerArms.cpp:294 | StartDirect of 0x32 (the aim) from 0x100EB600 after a raise is not mirrored | S; Rabbids/Behaviours/Player; visible if a weapon raise ends in the aim |
| N-A-07 | Weapon_Entity.h:430, :373 | the weapon puppet's water test (0x10273F90 into +0x6A8), the upgrades' visuals, the game flow's sequence and the holster state's exit (0x10053D30) are not mirrored | S to M; Rabbids/Weapons |
| N-A-08 | ProjectileKinds.cpp:44 | an SFX_ParticuleAutoDestroy trail (0x1011FDF0) class is not mirrored | S; Rabbids/Weapons/Projectiles, vfx; trail visible if a projectile uses it |
| N-A-09 | puppet.h:603, Projectile_SentFromHand.cpp:72, PlayableActor.h:102, :138 | the writer of Puppet +0x1F0 (0x10272BF0), the thrown projectile's destructor 0x10049880, the rest of PlayableActor's init after 0x100E00A0 and the writer of +0xCDC (0x100E2810) are untraced | S each; gamecode |
| N-A-10 | steering.h:57, :86 | the speed variations' re-rolls (0x102824B0) drive nothing here (only the table cursor moves) and climbing's GoTo (0x10281FF0) is not mirrored | S to M; Rabbids/Puppet; zombie climbing and speed variation |
| N-A-11 | HumanPuppetFPS.cpp:270 | OBJ_ZoomSet(object, +0x3C) before the sight steering (0x1007AEC0) is not mirrored | S; Rabbids/Player |
| N-A-12 | GameObject.cpp:274, objects.cpp:1353, GameObject.h:200 | a hierarchy child's kept local position (+0xC, 0x62F7F0 / 0x62F540) and what flag 0x300 does in the exe are untraced | S; LyN/Objects |
| N-A-13 | NodeAction.h:49 | the action number that follows a tree variable (+0xB0, 0x77BD30) is not mirrored (nothing the engine runs sets it) | S, probably B after a data check; LyN/Actions |
| N-A-14 | slib/play_modes.cpp:510, snl/link.cpp:65 | a stop that lets the queued files play out (mode flag 0x100, no shipped chain has it) and the registry's insert 0xB7E6E0 are untraced | S; mostly B (no shipped chain) |
| N-A-15 | Rays.cpp, Rays.cpp, Rays.cpp, Rays.cpp, Sweeps.h:41, Sweeps.h:69, WorldQuery.h:171, ContactQueries.cpp:39 | the library queries' flag 0x2 (hits from inside, the exit and the reverse cast 0x8C3250 / 0x8C3BF0) and the tree's segment test are not transcribed; OT-0050 is the one consumer named | M; LyN/MotionLibrary/Queries; part of A-02 |
| N-A-16 | T333 (3), T327 (1), T334 (3) | the object pass's sector gate on the scene's sound fields and zones (all fields applied at load and left running), EventTransport's tracks whose bound object did not resolve (0x770770, 0x6FFBF0) and the instance events of a probe's death (0x5E69D0) are not mirrored | S each; LyN/Sound, LyN/Events; audible only in rare cases |
| N-A-17 | known-bugs.md #102 | what the HUD movie does with `DisplayLogLootEvent("2")` (the loot log never sends it) is untraced | S; Rabbids/UserInterface/Hud + FIRe script |
| N-A-18 | LyN/Skeleton/Skeleton.cpp:82, tools/zombi/skeleton.py:123 | `.skn` morph targets (b_HasMorph, 0x636950) are not read and the file throws: no census over all shipped .skn exists (the player's skeleton has none) | S: census first; 0 means B |
| N-A-19 | T324 (1), T331 (3) | the Doppler (0x5F44E0) and cone (0x5F5AD0) inserts run for positioned instances only (the exe reads the instance position whatever it is), and SND_Play's other flags (a loop, the instance kept after its end) are not mirrored: the game's calls pass only the two that matter [I] | S each; LyN/Sound/SLib; audible only if a shipped call or set reaches them (count first) |

**Dispositions, 2026-11-16** ([after-finishing/untraced-audit.md](after-finishing/untraced-audit.md)): N-A-02, 03, 05, 06, 07, 09, 11, 12, 13, 14 and 18 are still real and now have rows (OT-1223 to OT-1227, OT-1229 to OT-1233); N-A-15, 16, 17 and 19 are tracked by OT-0050, T327 / T333 / T334, known-bugs #102 and T324 / T331; N-A-01 is harmless (the exe's slot is a bare `ret`); N-A-04, 08 and 10 were done since (their comments are outdated); the `N-B` items are OT-1234 to OT-1239 and `N-C-01` is OT-1241.

---

## 3. Bucket B: unreachable with the shipped data

The proof for every B row is a census or a documented absence in the shipped data; each group states the census it rests on (`docs/formats/census.md`, `tools/data_census.py`, `zd_sound --scan-*`, `zd_physics --motion-census`). The prior list's policy stands: transcribe a B item only when it is small, a leaf of the original's code and a self-check can prove it without data (the rows marked below); otherwise leave the documented stub and name the census so it is not raised again.

| Group | Item | Rows |
|---|---|---:|
| B-01 | World, objects, scripts (SCR/STR runtime), render ranks | 33 |
| B-02 | MOTION library, DYN, COB, ZDE (shapes, joints, flags, rays no shipped data uses) | 33 |
| B-03 | Navigation (Pilot, NAV, NET) and the .nav / geo format fields | 11 |
| B-04 | k3d, VFX and data-format fields (materials, effects, particles, geo flags) | 21 |
| B-05 | Metal renderer paths the shipped settings never select | 37 |
| B-06 | Animation: ACT, Edge, ANI, EVE, SKL, TBL | 19 |
| B-07 | Sound: SLib modes, inserts, music transitions, fields | 26 |
| B-08 | FIRe, STR, text and Bink (movies and strings no shipped data reaches) | 24 |
| B-09 | Zombies, entities, weapons, projectiles: classes and branches nothing in the data spawns | 46 |
| B-10 | Script methods and triggers nobody calls | 20 |
| B-11 | GPE: doors, ladders, movers, checkpoints, destructibles | 16 |
| B-12 | Game flow, managers, music, dialogue: multiplayer, RTS, online and dead-end paths | 28 |
| B-13 | DRC (GamePad applications), HUD, scanner loot, mission recap, macro map | 20 |
| B-14 | Player: debug flags, versus flags, kick-out and vomit with no writer, second camera | 14 |
| B-15 | Character VFX, SFX material setup and the sound helper | 7 |
| B-16 | Tools-only and developer features | 1 |

#### B-01. World, objects, scripts (SCR/STR runtime), render ranks

- **Rows:** OT-0418, OT-0419, OT-0421, OT-0422, OT-0423, OT-0428, OT-0446, OT-0448, OT-0449, OT-0450, OT-0451, OT-0452, OT-0453, OT-0454, OT-0455, OT-0456, OT-0458, OT-0459, OT-0461, OT-0462, OT-0465, OT-0466, OT-0469, OT-0470, OT-0482, OT-0485, OT-0486, OT-0487, OT-0584, OT-0021, OT-0022, OT-0042, OT-0060
- **Proof:** census.md 1 (169 methods named by the data, 6,600 calls: 0 base-class walks, 0 trigger on a derived class, the unbound list empty), census.md 5 (the 149 shipped library procedures hold no wait or aliasing case), census.md 7.2 (volumes: occluder 11, effect 2, FIRe 1 of 39,268 sector-mask objects), 0 `.swp` of 213,235 resources (OT-0465, OT-0482), 159 SCR opcodes with no SF_* / PHOTO_* (OT-0458), the 23 shipped instance graphs hold no rule with group != 0xFFFF (OT-0456), `data_census groups` (804 objects, OT-0037 / OT-0042), shipped keys all resolve.
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0419, OT-0422, OT-0428, OT-0446, OT-0448, OT-0449, OT-0452, OT-0453, OT-0454, OT-0456, OT-0458, OT-0465, OT-0466, OT-0486

#### B-02. MOTION library, DYN, COB, ZDE (shapes, joints, flags, rays no shipped data uses)

- **Rows:** OT-0429, OT-0430, OT-0431, OT-0432, OT-0434, OT-0435, OT-0436, OT-0437, OT-0438, OT-0439, OT-0440, OT-0441, OT-0442, OT-0443, OT-0444, OT-0445, OT-0460, OT-0463, OT-0464, OT-0467, OT-0468, OT-0471, OT-0472, OT-0476, OT-0477, OT-0478, OT-0479, OT-0481, OT-0483, OT-0484, OT-0051, OT-0052, OT-0054
- **Proof:** no shipped `.mtn` has library type 7 (heightfield), a 6-DOF joint, body flag 0x1000 (0 of the shipped bodies, `zd_physics --motion-census`), callback constraints or an actions tree (T54, motion_library.md); `data_census dynamics` (11 `.dyn` files, 16 shapes, all spheres; no flag 2, no off-axis shape); the DLL makes 0 calls of `RAY_Async*` or the reaper casts (physics.md A.5); material 18 (damage) is on no collision geometry (OT-0467, OT-0468, OT-0670); no COB object has control 0x20000000 (OT-0460); no zone lacks an object (OT-0464). OT-0444 needs the census named in 3.2.
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0431, OT-0435, OT-0436, OT-0440, OT-0442, OT-0463, OT-0478

#### B-03. Navigation (Pilot, NAV, NET) and the .nav / geo format fields

- **Rows:** OT-0424, OT-0425, OT-0426, OT-0427, OT-0447, OT-0457, OT-0473, OT-0474, OT-0475, OT-0575, OT-0576
- **Proof:** nav.md 6.3 (the only tie), 6.4, 205 (audit NAV-06: no shipped file reaches a different result), the data's links are on one mesh each (OT-0575), the DLL never requests the path cost filter 0xBD3620 (known-bugs #44), nothing shipped asks the three NETs for a route (campaign.md 4; OT-0447), all navmesh owners are static and unparented (OT-0457).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0424, OT-0447, OT-0575

#### B-04. k3d, VFX and data-format fields (materials, effects, particles, geo flags)

- **Rows:** OT-0480, OT-0583, OT-0492, OT-0494, OT-0497, OT-0499, OT-0503, OT-0513, OT-0515, OT-0523, OT-0527, OT-0530, OT-0531, OT-0533, OT-0534, OT-0536, OT-0545, OT-0546, OT-0548, OT-0549, OT-0550
- **Proof:** census.md 7.2 and 3; vfx.md:172 ('unused by the data': speed types 8-0xC, adopting a parent, trails, rotation slots 9-15, constraint types 8/10/13); render_order.md:107-108 (no store of draw-mask bits 0x800 / 0x1000 in the exe), all shipped `.vii` have no sorting plane (OT-0545); SinusScale and PixelLitTransparency are in no drawn shipped part (OT-0527, OT-0546); the render-parameter block of view 0 only (OT-0503).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0513, OT-0536

#### B-05. Metal renderer paths the shipped settings never select

- **Rows:** OT-0488, OT-0489, OT-0490, OT-0493, OT-0495, OT-0498, OT-0505, OT-0506, OT-0507, OT-0508, OT-0509, OT-0510, OT-0511 (closed 2026-11-14 with OT-0131), OT-0512, OT-0514, OT-0516, OT-0517, OT-0518, OT-0519, OT-0520, OT-0521, OT-0522, OT-0524, OT-0525, OT-0526, OT-0528, OT-0529, OT-0535, OT-0537, OT-0538, OT-0539, OT-0540, OT-0541, OT-0542, OT-0543, OT-0544, OT-0547
- **Proof:** forward `USE_SUN` / `USE_SUN_SHADOW` is deferred only (only SUN_Thunder renders, and it is not in the forward list; OT-0507, OT-0508, OT-0520, OT-0521, OT-0547 are one item); post slots 9, 10, 12, 13 are 0 of 479 `.rdp` (OT-0540); zoom blur extended and shake are used by no setting (known-bugs #9; OT-0537, OT-0538); all 420 live shadowed spots have flag 0x800000 (OT-0526); no shipped planar mapper 0 has a normal map (OT-0528); no run-time object's material has the extra lists (OT-0488); box lights (type 5) have no live census (OT-0519, OT-0525). Unproven census: OT-0490, OT-0495, OT-0537, OT-0544 (see B?).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0490, OT-0493, OT-0495, OT-0508, OT-0510, OT-0516, OT-0519, OT-0541, OT-0542

#### B-06. Animation: ACT, Edge, ANI, EVE, SKL, TBL

- **Rows:** OT-0553, OT-0554, OT-0555, OT-0556, OT-0560, OT-0561, OT-0562, OT-0563, OT-0564, OT-0569, OT-0577, OT-0578, OT-0579, OT-0580, OT-0581, OT-0582, OT-0593, OT-0594, OT-0596
- **Proof:** census.md 3: 18 shipped `.ani` with no event list and no flag 0x20000 (OT-0560, OT-0561); 0 nodes of types 7, 9, 10, 8 in the 1,695 `.act` (OT-0579); 212 mixes all mode 0, flags 0, lead -1 (OT-0581); Edge bit-packed channels 0, user channels 0 (OT-0580); all 48 shipped EVE parameter tracks are float (OT-0564); all 250 `.tre` files parse (OT-0594); the only version-32 `.trl` has no used tracks (OT-0578).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0553, OT-0560, OT-0564, OT-0579, OT-0580, OT-0581, OT-0582

#### B-07. Sound: SLib modes, inserts, music transitions, fields

- **Rows:** OT-0557, OT-0558, OT-0559, OT-0565, OT-0566, OT-0567, OT-0568, OT-0570, OT-0571, OT-0572, OT-0573, OT-0574, OT-0585, OT-0587, OT-0588, OT-0589, OT-0590, OT-0591, OT-0592, OT-0193, OT-0219, OT-0228, OT-0220, OT-0226, OT-0217, OT-0227
- **Proof:** `zd_sound --scan-modes`: shipped sets use modes 0..7 only (OT-0570, OT-0571); `zd_sound --scan-census`: types 7, 25, 28 inserts are in no set (OT-0217), the masked pan forms are in none (OT-0227), 2 kits have limit kind 2 (OT-0193, mirrored since OT-0200), all 5 random multi-players ignore the no-repeat depth (OT-0228); none of `ZombiU_Musics.sld`'s 42 transitions has `u_ModeStop`, an aux punch curve or mode 1 (OT-0565-0568, OT-0587, OT-0588, OT-0591); the binds' flags are 0 or 2 in all 14,700 (OT-0590); `zd_sound --scan-aux` (OT-0226 rest). Unproven: OT-0552 (play flags) and OT-0592 (follow-list census). OT-0589 and the bed positions of OT-0574 are dormant in the data.
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0557, OT-0565, OT-0568, OT-0570, OT-0571, OT-0587, OT-0590

#### B-08. FIRe, STR, text and Bink (movies and strings no shipped data reaches)

- **Rows:** OT-0601, OT-0602, OT-0603, OT-0604, OT-0605, OT-0606, OT-0608, OT-0619, OT-0620, OT-0621, OT-0632, OT-0637, OT-0638, OT-0640, OT-0641, OT-0642, OT-1205, OT-0643, OT-0644, OT-0645, OT-0646, OT-0647, OT-0313, OT-0595
- **Proof:** fire.md 2.1, 2.3, 8.10: none of the nine movies sets flag 0x80 (the AA fringe, OT-0313, OT-0601), calls Try / Throw / With / Call / GetURL or the drawing API (103 runtimes, OT-0642, OT-0644), uses atlas tags 244/247/248/252/253 (OT-0646) or blend modes other than normal and multiply (OT-0647); the shipped movies call one fscommand2 (`Send`, 7 sites, OT-0638); the six STR_Set3D words occur only in unreached rules (OT-0621; T109); `0xAC2040` gives every movie flags 0x511 so the Startup event is never sent (OT-1205); Bink tracks 1-3 are absent from every shipped file (OT-0595).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0603, OT-0621, OT-0632, OT-0638

#### B-09. Zombies, entities, weapons, projectiles: classes and branches nothing in the data spawns

- **Rows:** OT-0648, OT-0649, OT-0650, OT-0651, OT-0652, OT-0653, OT-0654, OT-0655, OT-0656, OT-0657, OT-0658, OT-0659, OT-0660, OT-0661, OT-0662, OT-0663, OT-0664, OT-0665, OT-0666, OT-0667, OT-0668, OT-0669, OT-0670, OT-0671, OT-0672, OT-0673, OT-0674, OT-0675, OT-0676, OT-0677, OT-0678, OT-0679, OT-0680, OT-0681, OT-0682, OT-0683, OT-0684, OT-0685, OT-0686, OT-0687, OT-0688, OT-0689, OT-0323, OT-0324, OT-0328, OT-0355
- **Proof:** zombies.md 11 and 'Left open': no spawner has `m_Tank`, no spitter dying zone, no electrified paf (0x400) in any `m_EffectsType`, no Collector / GruntV2 / AI_WolfTrap instance (OT-0679, OT-0686), no Wii U head scale (game flags 6 and 12 never set); `data_census steering`: STEERING_SPEED_MAX_RUN_CURVE is 0 in every puppet (OT-0355); the 68 scripted phases' wait anims hold no 0x4000008 (OT-0654, OT-0661); material 18 on no geometry (OT-0670); no shipped action lacks SnapBox1 (OT-0651); fall-kill planes audited absent (OT-0678). Unproven: OT-0652, OT-0655, OT-0661's stance-29 entry, OT-0662 (see B?).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0653, OT-0655, OT-0668, OT-0670, OT-0680, OT-0681, OT-0688, OT-0689

#### B-10. Script methods and triggers nobody calls

- **Rows:** OT-0694, OT-0695, OT-0704, OT-0705, OT-0718, OT-0720, OT-0721, OT-0722, OT-0723, OT-0724, OT-0725, OT-0726, OT-0727, OT-0729, OT-0730, OT-0731, OT-0741, OT-0742, OT-0743, OT-0374
- **Proof:** census.md 1 (169 methods, 6,600 calls: none targets these); `tools/check_pad_methods.py` (OT-0731); `git grep ExitDoorPicking` finds only docs (OT-0724); no shipped object names Exec_ActivatorEventDRCUnlockDoorPlaceholder (OT-0729, OT-0730); all six SendPaf calls are mode 2 (OT-0721); all 200 shipped ActivatorEvents have fade way 0 (OT-0743); the play flags' extra bits are an uninitialised stack word (OT-0374).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0695, OT-0704, OT-0721, OT-0724, OT-0727, OT-0729, OT-0742

#### B-11. GPE: doors, ladders, movers, checkpoints, destructibles

- **Rows:** OT-0690, OT-0691, OT-0696, OT-0697, OT-0701, OT-0707, OT-0714, OT-0716, OT-0717, OT-0719, OT-0733, OT-0735, OT-0737, OT-0738, OT-0739, OT-0412
- **Proof:** mover.md ([V, tools/data_census.py]: nothing calls Test_IsMoving, Test_IsAtHalfCycle, Exec_HideObjectMover; 104 shipped instances all default direction; no endless reach); no shipped GPE_Destructible_Gen uses the push-only kick prompt or a dust with a GRP modifier (OT-0716, OT-0717, OT-0735); no trigger names Door CallbackPaf (OT-0412, OT-0697); versus-only entity-list removal (OT-0714); census of the instance triggers (6,493 objects) aimed at the commode doors (OT-0406, in the closed log).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0690, OT-0691, OT-0697, OT-0707, OT-0717, OT-0719, OT-0733, OT-0735, OT-0737

#### B-12. Game flow, managers, music, dialogue: multiplayer, RTS, online and dead-end paths

- **Rows:** OT-0504, OT-0625, OT-0633, OT-0692, OT-0693, OT-0698, OT-0699, OT-0700, OT-0702, OT-0703, OT-0706, OT-0708, OT-0709, OT-0710, OT-0711, OT-0712, OT-0713, OT-0715, OT-0728, OT-0732, OT-0736, OT-0740, OT-0744, OT-0365, OT-0367, OT-0411, OT-0420, OT-0551
- **Proof:** census.md 2.1 / 2.3 (multiplayer, versus and RTS classes are never instantiated; APPPaintSpray 28 and APPOnline 31 are reached only by the unreachable player behaviours 0x54 / 0x5E); the 74 MapOverwriter modifiers (`m_LifePool` set in 1, `m_MapType` in 3, `m_EnemyManager_IsUsed` in 5 of which 4 are dev maps: OT-0367, OT-0411); the cadavers list is cut to 8 each pass (OT-0365); the sniper app's group 0 cannot hold the Start path (OT-0706); 29 shipped music-player methods the gamecode does not register fail where the exe has a method (OT-0712: [I], unproven which).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0693, OT-0700, OT-0702, OT-0710, OT-0711, OT-0713, OT-0728, OT-0732, OT-0736, OT-0551

#### B-13. DRC (GamePad applications), HUD, scanner loot, mission recap, macro map

- **Rows:** OT-0607, OT-0610, OT-0616, OT-0617, OT-0618, OT-0623, OT-0624, OT-0626, OT-0627, OT-0628, OT-0629, OT-0630, OT-0635, OT-0639, OT-0037, OT-0288, OT-0301, OT-0269, OT-0270, OT-0311
- **Proof:** census (`check_player_ui.py`, case `player_ui_census`): the 14 type-0x4B pickables all have m_messageLdType 2 (OT-0270); the loot sequence belongs to the one scanner pickable of type 0xB that needs the Ubisoft rendezvous service (OT-0269, OT-0610); power-up prefabs 209/210 appear only in the kit and no loot list names them (OT-0311); the minimap's delayed floor reveal is never entered in the PC DLL (OT-0288 = OT-0301); no PC code appends to the gland list (OT-0635); OT-0626 / OT-0628 / OT-0629 are out-of-bounds writes no legitimate save or data reaches.

#### B-14. Player: debug flags, versus flags, kick-out and vomit with no writer, second camera

- **Rows:** OT-0597, OT-0598, OT-0599, OT-0600, OT-0609, OT-0611, OT-0612, OT-0614, OT-0615, OT-0622, OT-0631, OT-0634, OT-0636, OT-0238
- **Proof:** DLL scans 2026-11-10 (the flag writers are absent: stamina flags +0x1074 and bit 6, front kick +0xE20, vomit +0x32C, aim-assist gate +0x33A8 bit 14); the move/rotation/view CalibrationCurve is 0 in all 9 fields of PC_Actor.obj (OT-0238; `player_ui_census`); `Exec_StartRumble` is called by no shipped script (OT-0614); no shipped application uses circle or quad touch zones is stated but not censused (OT-0622, see B?).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0597, OT-0614, OT-0634

#### B-15. Character VFX, SFX material setup and the sound helper

- **Rows:** OT-0491, OT-0496, OT-0500, OT-0501, OT-0502, OT-0532, OT-0552
- **Proof:** gore.md 7.3 (`MATANIM_AddHole` is empty on PC); no state produces the electrified flag (T65; nothing in the data sends paf 0x400); `GFX_LightAnim`'s colour curve has no shipped user (OT-0502); no reader of the `m_MatAnimId_*` fields (OT-0532); single-player has one viewport so play-once equals the game's (OT-0552, play flags unproven).
- **Transcribe-and-self-check candidates (the open traces' proposal):** OT-0502

#### B-16. Tools-only and developer features

- **Rows:** OT-0586
- **Proof:** `m_CheatMode_Invisible` is read only by the debug menu and has no DLL counterpart for `notarget` (census.md 6, TLS-01).

Rows that sit in two files (the open-trace logs keep a closed copy): OT-0220 and OT-0226 are the 'rest' rows after the sound audit; OT-0054 'rest' is the MOTION body flag 0x1000 (0 of the shipped bodies); OT-0288 and OT-0301 are one item.

### 3.1 Proposals at a glance

Of the 349 B rows in b.md, 91 carry the open traces' proposal 'transcribe-and-self-check' (listed per group above); the rest are 'leave documented'. They are small, need no data and move no baseline, so they are the quiet filler tasks: a round with a spare agent-hour can take them one at a time. The census-first rows come before them (3.2).

### 3.2 B rows whose proof is not yet a census (the 'B?' list)

These 16 rows say 'not censused', 'unverified' or 'census needed' in their own evidence. One census each; a hit moves the row to A. They are the cheapest way to find an A item hiding in B.

| Row | What | The census to run |
|---|---|---|
| OT-0422 | OBJ_PosInitGet on scaled objects | count shipped objects with a non-unit scale that call OBJ_PosInitGet (`data_census`) |
| OT-0444 | a floating, repulsive or door zone overlapping a static mesh | census of the zones' overlap pairs against LD mesh bodies (`zone_pairs`, T60 (1)); if one exists, OT-0047's mesh overlap becomes its dependency |
| OT-0460 | destruction of a COB object against shipped runs | count COB objects destroyed in the data's scripts; Round 5 mirrored the destroy |
| OT-0490 | material index 0xFFFF in `.geo` | census of 0xFFFF material indices over the shipped `.geo` (`zd_dump`); 0 keeps it B, any hit moves it to A |
| OT-0495 | material-anim SplashRabbids layers with refraction/sky/smog or Projector-in-G-buffer | list the layers of the characters' and weapons' material anims; the row says none, not censused |
| OT-0537 | zoom blur extended | known-bugs #9 says none in practice; confirm over the 479 `.rdp` |
| OT-0544 | forward mode (view +0x3E0 = 1) | find any shipped caller that sets it; unverified |
| OT-0552 | sound helper play flags | census of the helper's calls' flags (non-trivial flag use) |
| OT-0592 | localizer follow modes | census of slib::ai +0x9C follow lists in the data |
| OT-0620 | STR 3D / viewport 1-2 / wrap | T109 states no reached campaign call; census of the SCR graph for STR_Set3D and viewport arguments |
| OT-0622 | circle and quad touch zones | census of the shipped GamePad applications' zone shapes |
| OT-0652 | Struggle's +0x2D20 motion input | Wii U gyro input; confirm no PC source reads it (the A-25 row OT-0352 has the writer trace) |
| OT-0655 | link actions of non-zombie actors | census of NAV link crossers by class |
| OT-0661 | spawner stance-29 scripted-phase entry | trace the entry; the row says unverified |
| OT-0662 | unresolved teleport-point keys | re-measure that every shipped key resolves |
| OT-0693 | script-added inhibition zones | census of calls adding inhibition zones in the SCR graph |

### 3.3 `LOG_WARN` stubs that stand in for original behaviour

`engine/src` has 198 `LOG_WARN` calls; those below name a missing piece of the original (the rest are load failures, tool diagnostics or host limits). Each is mapped to its bucket.

| Site | The warning | Bucket and rows |
|---|---|---|
| `Rabbids/Bunnies/BunnyController/BunnyControllerStates.cpp:565` | zombie: a scripted phase's punch (0x4000008) isn't mirrored | B: OT-0654, OT-0661 (no phase in the data waits 0x4000008) |
| `Rabbids/Bunnies/BunnyController/BunnyControllerStates.cpp:1387` | zombie: brain state 0x%X isn't mirrored (0x16 and 0x17, the wolf trap's states) | B: OT-0686, OT-0685 (no AI_WolfTrap instance in the data; eat-the-dead is cut content) |
| `Rabbids/Puppet/Steering.cpp:144` | STEERING_SPEED_MAX_RUN_CURVE isn't implemented | B: OT-0355 (0 in every puppet) |
| `Rabbids/Player/PlayableActor/PlayableActor.cpp:66` | the move CalibrationCurve (FUN_100E3290) isn't implemented | B: OT-0238 (all 0); the rest of the pad look is A-23 |
| `LyN/Pilot/EdgeLinkBuilder.cpp:291, Pathfinder.cpp:311` | segment navlink edge mode 1/2, hinge frame 0x41B160 isn't transcribed | B: OT-0474, OT-0576 (0x401EE0 sets mode 0) |
| `LyN/Actions/Tree/NodeBlend.cpp:185, Tree.cpp:51` | ACT mix mode by the lead 0x77F600 / node types layer, speed mix aren't implemented | B: OT-0579, OT-0581 (0 nodes of those types in 1,695 .act) |
| `LyN/EdgeAnimation/AnimationTrackList.cpp:111, EdgeAnimation.cpp:89` | edgeAnim: a path isn't implemented / bit-packed channels throw | B: OT-0580 (census: 0) |
| `LyN/Sound/SnlModifier.cpp:182` | music: transition mode stop %u isn't mirrored: changed at once | B: OT-0565, OT-0567, OT-0587, OT-0591 (none of 42 transitions) |
| `LyN/Dynamics/Dyn.cpp:117, 673, 816` | DYN flag 2, box/ellipsoid shapes, off-axis contact turn aren't implemented | B: OT-0051, OT-0052, OT-0471, OT-0477, OT-0478 (11 .dyn files, all sphere) |
| `LyN/K3D/LightModifier.cpp:53` | light modifier parameter isn't implemented | B: OT-0502 (no shipped user) |
| `LyN/K3D/MaterialAnimation/MaterialAnimation.cpp:351` | matanim: GetFloat / SetFloat of the UV mapper's parameters isn't mirrored | A: OT-0087 (A-15) |
| `Host/Render/Metal/VisualItems.mm:487` | a run-time item's layer isn't drawn yet | B: OT-0495 (unproven census); OT-0144 closed 2026-11-13 (its classes are decoded; the comment is about refracting SplashRabbids, smog and sky layers) |
| `LyN/K3D/Visibility.cpp:384, 278` | sector hierarchy / volume type not supported | B with proof, no OT row: world.md:56 (every shipped sector is a box, level 0, hierarchy 0); N-B-02 |
| `LyN/Skeleton/Skeleton.cpp:82` | .skn morph targets aren't read | no OT row and no census over all shipped .skn: N-A-18 |
| `LyN/FIRe/Draw.cpp:166, Movie.cpp:318, MovieClipBuiltins.cpp:74` | fire: a draw / tag / character isn't drawn, read or placed | B: OT-0602, OT-0646, OT-0647 (the nine movies' census) |

### 3.4 Sweep-found B items (no open-trace row)

| Ref | Where | Missing piece | Proof |
|---|---|---|---|
| N-B-01 | debug_features.md 9 (items 1-10), devconsole_vs_game_tools.md 5 (removed), wiiu_debug.md:129 | the retail game's developer features not built: the pause menu's state 0xD, the Curves / Statistics pages (0x1028B6B0..0x1028CCC0), the Ai Director page's values, the Fly selector, Unlock all / Start AutoTest, CAM_DebugEntityCamera, the exe's /nouniverse /skipmips /LimitFrame /forceaitarget /cfg-* /shaderlog /showTPInputs, `m_DebugMode_FeedbackDisplay`'s three displays, the Wii U-only texts | B: developer-only, behind ZD_DEBUG; no retail play reaches them (nothing posts event 0xE in the DLL) |
| N-B-02 | visibility.cpp:287, :278 | sector hierarchy != 0 and non-box volume types are not supported (LOG_WARN) | B: world.md:56 (every shipped sector is a box, level 0, hierarchy 0, height 10) |
| N-B-03 | EnemyManager.cpp:484, GameManager.h:206, BunnyActor.h:201, Shape_Manager.h:72 | the enemy manager start's two sound instances (+0x27C / +0x280), the game manager's lists +0x518 / +0x540 / +0x548, the PlayerZombieSpawner's 0x10098870 and the head-index list 0x102BD040 | B: SA-017 (no data reaches the sound instances), 'nothing here reads them', 'never set', 'never here' |
| N-B-04 | GameFlowSession.cpp:323, MainMenu.cpp:142, :213, :371, MainMenu.cpp:980, MainMenuSlots.cpp:127 | multiplayer / online screens 8 and 9 (0x101AA9A0, 0x101AA790), the signed-out user's removal 0x101B0540, the player's name 0x10009CF0, the GamePad copy of player 7 (0x10006F40), the multiplayer's loading texts 0x101A69E0, the zombie-friend manager 0x102CCE90 | B: online or GamePad-only paths (census.md 2.1) |
| N-B-05 | sound audit SA-010, SA-014, SA-027 | multiple active micros and output layouts beyond stereo (SA-010 open), the zones' global-parameter-0 fade (SA-014 = OT-0178: this one is A, the audit says unchanged) and surround / door-angle binds (SA-027: 'no shipped data reaches them') | B for SA-010 / SA-027; SA-014 is A-18 (OT-0178): the audit and the open-trace disagree on whether the data reaches it, count the zones |
| N-B-06 | T322 (3) | sound kit localizer modes 5 and 6 (a position per channel, DAT_00D9CCAC, 0x6E12C0, 0x6E14C0: parsed, not applied) and mode 7's table (the loader reads none) | B: 'no shipped kit has them' (T322 (3); 27 shipped kits use localizers, modes 3, 4 and 7 mirrored) |

---

## 4. Bucket C: needs a retail check by the user

**Update 2026-11-14:** [retail-checklist.md](retail-checklist.md) replaces this section as the thing to work through (13 sittings by place and save, with the steps, the outcomes and how to report; it also holds OT-1208 and OT-1212 to OT-1217, the known bugs #248, #249 and #257, T348 and the door-persistence check, and records what you confirmed on 2026-11-12 to 2026-11-14 as done). The three retired rows below are deleted from `c.md` and its counts are recounted (208 rows).

The 207 rows of [open-traces/c.md](open-traces/c.md), with the three already retired removed (OT-0860, OT-0842, OT-1198), merged into 14 sittings. The row text holds the exact steps; each sitting here says where to be, what to do, what to look for and what each outcome means. Tick a sitting, then for each row: *same* closes it (delete the C row and the doc text that asked for it), *differs* turns it into an A row with your observation (name the cluster below), *cannot tell* leaves it. The sound sitting is also scripted in [sound_audit/retail-checks.md](sound_audit/retail-checks.md) (R01 to R29). Order for one day: C-07, C-06 and C-01 (30 minutes each, no special save), then the level sittings in the order of your save (C-03, C-04, C-05, C-10, C-09, C-12, C-11, C-13).

| Sitting | Where | Rows |
|---|---|---:|
| C-01 | Window, display and menus (any save, 30 min) | 16 |
| C-02 | Input, pad and camera feel (a saved game with weapons; 25 min) | 13 |
| C-03 | Safe House subway zombies (M01; 20 min) | 13 |
| C-04 | Bodies, ragdolls and thrown things (Safe House and any level; 20 min) | 15 |
| C-05 | Audio listening list (use docs/sound_audit/retail-checks.md R01-R29 as the script; 45 min) | 18 |
| C-06 | Weapons, inventory and the start of the game (new game; 30 min) | 21 |
| C-07 | Scanner, virucide glow and the minimap (M06 lab, supermarket; 20 min) | 10 |
| C-08 | Hanged corpse, John Doe, survivors, saves and animals (M02 supermarket and a few shelters; 40 min) | 19 |
| C-09 | Front Gates, the Bunker and the Swamp (rain, thunder, tunnels; 40 min) | 27 |
| C-10 | Brick Lane, the supermarket and the Gas Station (early levels; 20 min) | 12 |
| C-11 | Circus, Nightmare, Nursery and the Church (35 min) | 10 |
| C-12 | Palace, Tower, Ravens Flat and the lifts (35 min) | 10 |
| C-13 | Ending, credits and the campaign route (late save; 60 min) | 10 |
| C-14 | Rendering look and a few engine-wide comparisons (any level; 20 min) | 10 |

#### C-01. Window, display and menus (any save, 30 min)

- [ ] **Rows:** OT-0764, OT-0766, OT-0808, OT-0814, OT-0798, OT-0799, OT-0800, OT-0827, OT-0805, OT-0829, OT-0893, OT-0894, OT-0915, OT-0892, OT-0828, OT-0795
- **Do:** Run the retail PC build windowed at 1440x900 and 2560x1080 (and fullscreen on 16:10 / 21:9 if you can), and 16:9. At the boot logos and the launch screen look at fit, flip and letterbox. In the title and pause menus press W, S, A, D, Space, Q, E, Tab, Enter and Esc with the backpack open. Pause in a loud place and listen to the world fade. Note stick and trigger values on the same pad.
- **Look for:** bars (18,18,18) at 16:9 with the pause menu inside it; the cursor on the row it highlights in a letterboxed window; which keys drive the front-end menus beyond Return, Esc, arrows, Delete; whether Esc with the backpack open closes it without pausing; the logos' frame timing and audio; the pause fade (engine: -1.2 dB at 0.1 s, -10 dB at 0.4 s, -17 dB at 0.5 s, silent at 0.65 s).
- **Outcome:** Same: delete the rows and the T313 / T114 / T122 retail wording. Different: each difference is a small A item (the viewport rule 0x48D2D0, the menu controller's set-2 keyboard bindings, the boot quad 0x480D90 / 0x48DB00, the pause fade table).

#### C-02. Input, pad and camera feel (a saved game with weapons; 25 min)

- [ ] **Rows:** OT-0832, OT-0835, OT-0836, OT-0851, OT-0857, OT-0885, OT-1201, OT-0297, OT-0849, OT-0847, OT-0837, OT-0307, OT-0862
- **Do:** With the bat or nothing in hand hold the left mouse for a second, then tap it in front of a zombie (the shove). Hold the right mouse (aim) and add Left Shift, then release it. Look through the sniper scope with the pad and note the rotation per frame at zoom 2 and 4. Check the field of view at a known display setting, vault landing at the Safe House sofa, mouse sensitivity, camera shake on explosions in first person, the camera height during the backpack kneel, the torch's shadow of a raised weapon and the scripted torch modes. Walk up to the virucide extraction (behaviour 0x56) and watch the approach.
- **Look for:** when the shove starts (the trigger's short press, one frame late); whether the aim survives running; first-person height during the kneel; pad rotation per frame; whether FIRe player 5 draws anything; whether the weapon casts into the torch's beam.
- **Outcome:** Same: delete the rows. Different: OT-0297 / OT-1201 become A rows in Rabbids/Player; the sniper and kneel notes feed A-19 (OT-0205) and A-23 (OT-0261 / OT-0309); the extraction approach feeds A-27 (OT-0342).

#### C-03. Safe House subway zombies (M01; 20 min)

- [ ] **Rows:** OT-0872, OT-0873, OT-0874, OT-0875, OT-0876, OT-0879, OT-0880, OT-0882, OT-0404, OT-0898, OT-0936, OT-0745, OT-0863
- **Do:** Let a subway roamer see you, then walk (not run) round a pillar and into the south corridor; run past a zombie's back at 6 to 8 m, then walk past; lead one to the vent north of the hall (crawl), shoot a shin off; let two reach you together; walk past a zombie chasing across its path; die in the subway and watch the idle zombie; look at a zombie through the blinking InfoPanel; climb a ladder with a zombie behind you and note where you leave the ladder; at the M16 escape note where the scripted horde appears.
- **Look for:** the zombie keeps coming about 1 s, walks to where you were, stands 5 to 10 s, wanders within 2 m (4 m smell radius); running turns it at 8 m, walking does not; the vent crawl takes about 10 s; one attacker at a time; head turn ahead of the body up to about 70 degrees; the dead player's zombie waits at the zone's object in an AI_NoRespawn zone; sight line through the panel; only evolved or super zombies climbing a ladder, and only upward.
- **Outcome:** Same: delete the zombies.md 5.x retail lines and rows. Different: A rows in Rabbids/Bunnies (A-24 is where an unexplained timer would show up) and OT-0404 / OT-0936 decide whether a spawner or a never-run sequence is missing.

#### C-04. Bodies, ragdolls and thrown things (Safe House and any level; 20 min)

- [ ] **Rows:** OT-0750, OT-0753, OT-0901, OT-0904, OT-0752, OT-0903, OT-0902, OT-1196, OT-1197, OT-0746, OT-0751, OT-0757, OT-0848, OT-0868, OT-0899
- **Do:** Walk into a lying dead body (hub stairs), push the detergent drum and the cone, knock down a zombie with the fourth quick bat hit, watch the subway start (hung man, ragdolls settling), kill six or more zombies at once, throw a grenade or flare at a standing zombie and at a wall, plant a mine about 1.4 m from the Safe House bed and sleep, stand on GPE_Secret_Door when it moves, note any landing sound at the shelf (11 mm gap).
- **Look for:** the body shoved about 3 m ahead; limp bodies that stay still while looked at then slide; later zombies falling with animation only (cap RagdollMaxCount 5); the hung man's stretched neck for the first 3 s (known-bugs #106); the first bounce of a grenade; the mine detonating 0.4 s after the bed swaps the player.
- **Outcome:** Same: delete the motion.md 12 retail lines. Different: A rows in engine/physics (A-01 / A-02) or gamecode (A-27); the ragdoll cap and the slot duration (OT-1196, OT-1197) become table values.

#### C-05. Audio listening list (use docs/sound_audit/retail-checks.md R01-R29 as the script; 45 min)

- [ ] **Rows:** OT-0809, OT-0815, OT-0816, OT-0817, OT-0818, OT-0819, OT-0820, OT-0822, OT-0866, OT-0821, OT-0823, OT-0796, OT-0803, OT-0824, OT-0861, OT-1199, OT-0910, OT-0897
- **Do:** Dialogue ducking under a Prepper call; a burst of 5 to 10 shots with ambience; a positioned mono sound ahead, left, right and behind at equal radius; a doorway between two sound fields; Safe House rooms (Warehouse / Indoor reverb, shutter slide); Brick Lane street echo and a stun grenade; the Tower beach shore and bridge; the nursery fan and thunder; sprint until stamina is gone and listen to the recovery breath; the catacombs crawler; Tim's and Sarah's screams in the Circus; a continue banner voice.
- **Look for:** what each R-row lists (ducking depth, reverb tails ending on leaving a room, pan law, obstruction by a closed door against an open doorway, the pause fade, cross-fade between sound fields, stingers).
- **Outcome:** Same: close the sound audit's retail row and the OT row. Different: each audible difference is an A-18 sub-item with the capture's numbers (SA-024's reverb needs the XAudio2 FX parameters from a capture).

#### C-06. Weapons, inventory and the start of the game (new game; 30 min)

- [ ] **Rows:** OT-0839, OT-0841, OT-0864, OT-0865, OT-0867, OT-0869, OT-0886, OT-0922, OT-0937, OT-0846, OT-0844, OT-0833, OT-0834, OT-0859, OT-1195, OT-0831, OT-1200, OT-0777, OT-0760, OT-0767, OT-0768
- **Do:** New game: no gun until the bat; the pistol from John Doe's bag (8 rounds, 9 spare, first-aid kit); a reborn survivor (bat out, pistol 6 rounds). Walk 20 m with W only and time it (the DYN flag 8 trace says about 3.3 m/s, the settings say 3.0), then sprint. Aim and recoil (FOV narrows 60 to about 52 degrees over 0.375 s), crosshair marks (21 to 37 px), reload, flash. Finish a flat corpse, shove a sleeper, nail a plank and save, loot a body from both sides, scan-hack at the card reader, workbench sounds, CCTV popup list; trails of the pistol and shotgun; the Safe House SAS 3 torch volumes; a door's shadow through a spot light; footsteps in the Front Swamp SAS1 room.
- **Look for:** walking speed (3.0 or 3.31 m/s), whether pistol and shotgun muzzle trails show at all, the crosshair, the prompt flicker; the plank slot saved or not.
- **Outcome:** Same: delete OT-1195's walking-speed note (the DYN flag 8 trace is right). Different: 3.0 m/s means `OBJ_PosSetCut` must not set flag 8 for the player (an A row, with the trace in a-physics-world.md Round 3); missing trails make OT-0768 / OT-0767 an A row in k3d/trail.

#### C-07. Scanner, virucide glow and the minimap (M06 lab, supermarket; 20 min)

- [ ] **Rows:** OT-0845, OT-0853, OT-0854, OT-0938, OT-0838, OT-0830, OT-0852, OT-0856, OT-0843, OT-0895
- **Do:** M06 Brick Lane lab: scan carriers with the auto-injector empty (all four lab zombies are carriers), close the scanner, and look at the dead bodies; the supermarket after the M06 dose (5% carrier chance). Nursery BOUH: scanner presentation and the first-person action 353. Gas Station: the placed RadarJammer's jam overlay; turn fast and watch icon lag. M10's beach: barrels and tanks. Take one screenshot of the minimap at a known place with the same display settings as ours.
- **Look for:** do dead carriers stay bright green after closing the scanner (known-bugs #216; deviation #12 and `ZD_PC_SCANNER_CORPSES=1`); the minimap plan brightness (retail floors (8,30,48), outlines (17,55,58) from earlier reads).
- **Outcome:** Green stays: set the default of deviation #12 to the DLL's behaviour (five rows OT-0845 / 0853 / 0854 / 0938 / 0838 are the same item). Never green: the exe hides it somewhere we have not found, and OT-0830 becomes an A trace. The minimap capture is what unblocks OT-0137 (A-16).

#### C-08. Hanged corpse, John Doe, survivors, saves and animals (M02 supermarket and a few shelters; 40 min)

- [ ] **Rows:** OT-0887, OT-0909, OT-0923, OT-0924, OT-0932, OT-0921, OT-0913, OT-0914, OT-0916, OT-0850, OT-0912, OT-0896, OT-0801, OT-0891, OT-0927, OT-0929, OT-0905, OT-0779, OT-0802
- **Do:** Cut the hanged zombie down at the supermarket and loot at once (the live stall); go to the Nursery and back and see whether John Doe returns; the first six lives' outfits, names and voices; sleep or continue at the Front Gates, bunker and Gas Station shelters (Prepper wake-up line, known-bug #204); quit just after an airlock; kill one saved and one unsaved spawner and return; after Continue watch the banner timing; copy a real retail save into the engine's save folder; shoot a perched and a flying crow, kick and bat a rat; restart and load the Palace checkpoint (are the guards the same).
- **Look for:** stall with behaviour 0x34 and no loot screen; John Doe's presence; wake-up lines; whether a retail save loads here (STMF info version 2).
- **Outcome:** Same: delete the rows and the loot.md / campaign.md live-report text. Differ: each is an A row with the observation; the retail save read is a one-off pass/fail (OT-0801 = OT-0896).

#### C-09. Front Gates, the Bunker and the Swamp (rain, thunder, tunnels; 40 min)

- [ ] **Rows:** OT-0747, OT-0758, OT-0763, OT-0765, OT-0772, OT-0774, OT-0776, OT-0784, OT-0787, OT-0794, OT-0804, OT-0806, OT-0813, OT-0855, OT-0925, OT-0870, OT-0759, OT-0890, OT-0928, OT-0917, OT-0881, OT-0877, OT-0878, OT-0883, OT-0884, OT-0889, OT-0926
- **Do:** Front Gates in the thunderstorm: flash against sound at the zone's entry and exit, the sun shadow mask, the background tree line, the fog around the burning Chinook's barrel, the sky through a smog volume (Swamp tunnels), a crypt below the grate (LGT_natural_beam before and after the switch), the Bunker lift's sound and the one-leaf symptom, wet arms and water flicker below the manhole (exact positions in the rows), a corpse into water (splash sound at the water zone's object), the napalm yard with the panacea, zombies' interest points and the Super zombie standing still, the Bucks bunker's four spawners for a family the kit lacks, skin tones.
- **Look for:** the rows' own lists; most are one look each.
- **Outcome:** Same: delete. Differ: A-12 / A-13 (shadow mask, forward fog), A-09 (fire and smoke order), A-18 (lift sound), A-24.

#### C-10. Brick Lane, the supermarket and the Gas Station (early levels; 20 min)

- [ ] **Rows:** OT-0754, OT-0770, OT-0773, OT-0781, OT-0785, OT-0790, OT-0791, OT-0810, OT-0811, OT-0812, OT-0900, OT-0918
- **Do:** Market burning barrel (mist, glass against the clouds); the supermarket basement bottles hanging in the air; the gas station brick house from the street; the Palace wall gap beside SCT_15_BigRoom; smog volumes' thickness and whether smog covers the sky; the AO switch on BrkLnGS_Topo_A_LA and the MBrkLnCh blocks; the nursery's zombie navigation; a short-haired zombie's hairline and the explosive zombie's hair in the Palace; the Palace scaffold sleeper; the M08 validation route.
- **Look for:** each row lists its own visible symptom; all are original-bug comparisons (known-bugs #104, #20, #28).
- **Outcome:** Same: the engine reproduces an original bug, close the rows. Differ: A-13 (smog), A-15 (materials) or a physics A row.

#### C-11. Circus, Nightmare, Nursery and the Church (35 min)

- [ ] **Rows:** OT-0780, OT-0782, OT-0783, OT-0871, OT-0919, OT-0930, OT-0931, OT-0934, OT-0939, OT-0940
- **Do:** Circus arena after the waves: stand at about (107, 11) facing the three lamps over the cage (flares), die in the arena and replay, arms in the cage, the crowd props' flight direction, the drawer sonar and movers; Nursery BOUH scanner and any horde that stays inactive; special zombies (armoured, screamer, explosive: voice effects, knock-down, helmet); the M11 garden's explosive zombie.
- **Look for:** whether flares show through walls (the exe counts an unfinished occlusion query as visible); whether crowd props fly along world y; the scanner FPS drop.
- **Outcome:** Same: delete. Differ: A-14 / A-09 (flares, water flicker), or a known-bug (#220, #222) is confirmed against retail.

#### C-12. Palace, Tower, Ravens Flat and the lifts (35 min)

- [ ] **Rows:** OT-0749, OT-0755, OT-0756, OT-0762, OT-0786, OT-0789, OT-0793, OT-0840, OT-0888, OT-0807
- **Do:** Ravens Flat lift both ways (do you sink or hover; do the shaft zombies AscShaft_A1_4 / _5 ride the roof of the car), the Tower dock climb and the sniper laser line, the fire room from outside with the cloud dome, the first-person arms in dark areas, Palace paired-grab spacing, the digicode door's sound-field order (known-bug #37), a transparent shader reachability scan.
- **Look for:** the physics.md 8 retail checks; the laser line's look and width.
- **Outcome:** Same: close. Differ: A-19 / A-01 / A-12 rows.

#### C-13. Ending, credits and the campaign route (late save; 60 min)

- [ ] **Rows:** OT-0825, OT-0826, OT-0858, OT-0906, OT-0907, OT-0908, OT-0911, OT-0920, OT-0933, OT-0935
- **Do:** Play from M16's Prepper film to the main menu in both endings (with and without item 522), watch the credits and the Bink consumers; Tower extraction audio and the helicopter at NET_Helico_08; the M17 helicopter on its roof (-193,-60,1.7) before its event; die with a grab and open the Survival slot; the Circus button presentation.
- **Look for:** video.md 155-156 and 211-212, campaign.md 101, 119-121, 182-202, death.md 15-26, plan.md 37-48.
- **Outcome:** Same: close the rows. Differ: B-level cinematics A rows in video/eve (A-20).

#### C-14. Rendering look and a few engine-wide comparisons (any level; 20 min)

- [ ] **Rows:** OT-0769, OT-0771, OT-0775, OT-0778, OT-0788, OT-0792, OT-0761, OT-0748, OT-1208, OT-0797
- **Do:** A small prop at 70 m and a strike's far cascade; first-person arms where the cloud's SH is weak; gore on the head and limbs; particles under translucent surfaces and fire under the sky; a draw whose .vii lacks mask bit 0x4000 (AsymetricExclusionZone); a head at a doorway; the live Snipe_Update line; the M10 Prepper DRC dialogue timing; two fresh new games' loot deal; the loading screen camera during the rebirth actor gap.
- **Look for:** the rows' list.
- **Outcome:** Same: close. Differ: A-12 / A-09 / A-10 rows.

Same check, several rows: the virucide glow is OT-0845, OT-0853, OT-0854, OT-0938, OT-0838 (and OT-0830 asks why retail never shows it); wet arms OT-0855 = OT-0925; the hanged corpse stall OT-0887 = OT-0923 (with OT-0924, OT-0932, OT-0909); the helicopter OT-0907 = OT-0933 = OT-0920; the retail save read OT-0801 = OT-0896; the menu keys OT-0893 = OT-0894; the Safe House sound checks OT-0816 / OT-0817 / OT-0796 are one pan and obstruction session; the lift OT-0749 = OT-0755 = OT-0756; the pistol trails OT-0767 = OT-0768; thunder OT-0747 = OT-0758; letterbox OT-0808 = OT-0814 = OT-0766.

Not a retail check, though listed there: OT-0404 (whether the Safe House's scripts or streaming suppress any of the 21 `SafeHouse_Common` spawners at first arrival) was moved from A and is decided by the data census in `a-flow-gpe.md` (round 4's census holds): it can be answered from the engine's `zombie_spawn` state without retail. OT-0789 (shader reachability) and OT-0754 (nursery nav owner) are census questions with a retail fallback.

- **N-C-01** (sound audit SA-024): the exe's reverb is XAudio2's own (a 0x34-byte FX parameter block); the engine's mixer stands in. C: needs a retail capture of the reverb at a known room (C-05)

---

## 5. Bucket D: stale, duplicate or already done

### 5.1 Rows still listed in the A tables but done, closed or moved

The A tables kept 52 rows whose Verification column says DONE, CLOSED or STALE (or, for OT-0337 and OT-0338, whose twin OT-0402 is done). Verified by checking that every file and symbol the status text cites exists in `engine/src` or `tools` (24 rows cite code, all found; the others close by a traced absence or a census, quoted in the row). Delete the rows and fix the T-row text they came from.

**Done 2026-11-14:** the 52 rows are deleted (48 from `a-player-ui.md`, 2 from `a-enemies-combat.md`, 2 from `a-sound-misc.md`), after reading each row's status; the closure-log stubs OT-0337 and OT-0338 in `a-flow-gpe.md` stay as the log and now say the row is gone. The headings of the six A files and the counts in [open-traces.md](open-traces.md) are recounted from the rows (A 200: S 109, M 68, L 23). The table below stays as the record.

| Row | Status | Closed by (the row's own words, shortened) |
|---|---|---|
| OT-0233 | CLOSED | (Round 4): the caller is the player manager's 0x102DC6D0(slot, matrix) (the game flow's start 0x1019D320 through it): with the slot's actor and no ne |
| OT-0234 | DONE | the Torch edge is held and changed: 0x100E36F0's end tests the action's vt+0x1C (held), its set's bit 31 (+0x8 + set*8, the controller's set +0x250 |
| OT-0235 | DONE | (Round 4, 2026-11-12): vt+0xB4 (0x100E11A0) is the Entity's BeforeDestroy_CB's teardown (0x1025B930, hooked by the Entity's reset 0x1025CE00, which t |
| OT-0236 | DONE | (Round 4): `PlayableActor::reset` (`PlayableActorPuppets.cpp`) mirrors 0x100E7C70 in the DLL's order (every field mapped on the members; vt+0x218 |
| OT-0241 | DONE | (Round 4): traced `0xAEABB0` -> `0xADE670` (a placement on an occupied depth is dropped; the check is that the node's definition has its owning movie |
| OT-0243 | DONE | the first-person puppet's vt+0x10 IS the base Puppet reset: the FPS vtable (0x10322B00..) names 0x10276570 in slot +0x10 (data xref 0x10322B08), as |
| OT-0246 | CLOSED | (Round 4): census over 39 game runs and the nine movies idle: the scripts enumerate objects 201 times, all plain objects (never `_global`, a class, a |
| OT-0247 | DONE | (Round 4): traced `0xADE670`: a sprite, edit text or button placed by a timeline without a name is named "instance" + the display list's counter (`+0 |
| OT-0248 | CLOSED | (Round 4): FIRe's property getter and setter (`0xAF79F0`, `0xAFDFB0`) return unhandled when the script object's node (`+0x78`) is null, leaving the n |
| OT-0249 | DONE | (Round 4): the exe's `MovieClip.setMask` (`0xB2E8F0` case 0xB) and its draw (`0xB0B440`, `0xB0BE10` -> `0xB08D40`, `0xB0CDF0`) are mirrored (`Display |
| OT-0251 | DONE | (Round 4): traced `0xAD4E50`: the text goes through the field's own setter `0xB1B770` with the field's HTML flag (`+0x314` bit 9), which is what `Tex |
| OT-0252 | CLOSED | (Round 4): `0xAB7530` is the CRC32 (the standard table at `0xCFC5A8`, seed 0, `0xAB5610`) of the name; the 378 names the movies and the gamecode regi |
| OT-0253 | DONE | (2026-11-12, A4 rows agent 2): what the DLL reads that the PC reaches is mirrored: the aim starts only once the camera's blend (`+0x38`) is over (`0x |
| OT-0255 | CLOSED | traced, nothing to read: 0x100DB340's fall damage is `FUN_100E77D0(reference Z - Z)` (the fall curve) sent as a paf of type 0x400000; the ground mat |
| OT-0256 | DONE | (Round 4): 0x100DB340 runs the weapon aim (0x100E6DF0), the noise (0x100DC590), the anxious voice's stop-or-keep, then the running zoom (vt+0x204): ` |
| OT-0257 | CLOSED | 0x100F38C0 is 1 unless bit 14 (0x4000) of the controller's +0x33A8 is set; that bit is only ever tested (0x10198674, 0x1019879D) and no instruction |
| OT-0258 | DONE | (2026-11-12): `0x102DD2B0` decompiled whole and mirrored in `PlayerManager::init`: the floors, objectives, dangers, doors and sonar lists are empt |
| OT-0259 | CLOSED | 0x100E13A0 is PlayableActor's vt+0x16C (vtable slot 0x1032941C). The DLL has four virtual calls of that slot number: three on puppets (0x100F93D0, 0 |
| OT-0262 | CLOSED | (2026-11-12): traced, nothing PC-visible is missing: the manager calls vt+`0xA4` alone (`0x102AEA00`, mirrored) and no caller of vt+`0x6C` / `+0x84` |
| OT-0263 | DONE | (2026-11-12): the sets' masks (`0x101997A0`: set 0 all 64 bits, set 1 `0x7FFF3FFF`, set 2 `0x1FF`, set 3 none; written by nothing else) and `0x1000A7 |
| OT-0266 | CLOSED | (stale text, 2026-11-12): the screens' own cameras (`0x102DF9E0`, `0x102E07D0`, `0x102E0890`) and the game manager's `0x10288CB0` / `0x10288C60` (`zd |
| OT-0267 | DONE | (Round 4): 0x101DF630 is the scanner pickable's marker in the player's view: a scanned (detected or analysed) thing marked with a small glyph (STR te |
| OT-0268 | DONE | `MiniMap_Objective::hiddenByLostItems` (0x101BCE00 = the save manager's lost-items count +0xBF8 != 0, with an active mission holding the generic obj |
| OT-0271 | DONE | (2026-11-12): the mode-3 parts that reach the PC are mirrored: 0x101D83E0(0, 1) sends HUD.feu's `setScannerLightEvent(0, 1, "")` (the blue light butt |
| OT-0272 | DONE | (2026-11-12): vt+`0x13C` is the tree variable setter of behaviour `0x47`'s update (`0x10102830`): with the loop (351) playing and the scanner's sight |
| OT-0273 | DONE | 0x101F4690 mirrored in `AppInventory::lootEnd`: with +0x9C6 (lootZonesMade_) the zones of the m_NbSlot loot entries' bag items are freed (0x10125D20 |
| OT-0275 | CLOSED | (2026-11-12): `0x102DD1E0` is the manager's start (`vt+0x18`), run at the first apply after a load and again after each `WOR_Reinit` (`Modifier::zd_R |
| OT-0276 | CLOSED | (2026-11-12): only rectangle zones exist: `0x10196AF0` is the one function that makes a zone, with shape 0, and nothing else writes a zone's shape (t |
| OT-0277 | CLOSED | (2026-11-12): `0x1019EFF0` is the game flow's in-game update (the universe's model), whose mouse feed (`0x10199460`) runs in the universe's apply, th |
| OT-0278 | CLOSED | (2026-11-12): vt+`0x90`'s second argument is 0 at its only caller (`0x102DD4E0` → vt+`0x9C(dt, 0)` → `0x10197FE0` → vt+`0x90`: the click distance is |
| OT-0280 | CLOSED | the object at AppInventory +0x12C (made by the constructor 0x101F2C60 -> 0x102012C0, vtable 0x1033CEC4, 0x44 bytes) has its byte +0xC set to 0 in th |
| OT-0282 | CLOSED | +0x9BC / +0x9C0 are written (0x101FF357..0x101FF5AA, reset 0x101F9F3D) and never read anywhere in the inventory application's code; +0x9B8 is the on |
| OT-0284 | DONE | 0x1020FDE0 plays item 0x18 only when the player's camera (0x100DF330(4)) exists: `APPWeaponLevel::noticeSend` now tests it. Not observable (the came |
| OT-0285 | CLOSED | +0x17C of the quest items' application has one access in the DLL, the readiness' write of 0 (0x10210CBA); nothing reads it. Taken as is |
| OT-0286 | CLOSED | settled: the options block at universe +0x10D0 starts with isInvertedYaxis (the controller page's item 1 toggles byte +0x10D0, 0x101A8CD0 case 1; it |
| OT-0287 | DONE | the pad's group-2 actions (A 0x200, B 0x201, up 0x202, right 0x204, down 0x203, left 0x207, Start 0x208) now feed `group2Held_` / `group2Changed_` f |
| OT-0292 | CLOSED | the writer exists: bit 0x1000 of the game flow's +0x84 is set only by 0x1019CBD0 (bit = display mode 5), which 0x1019CD10 calls when io::Interface v |
| OT-0295 | CLOSED | the add is shared: the loot screen's take (E, 0x101F3720) and the pickup both end in AppInventory::add 0x101F31E0, whose arming branch (behaviour 0x |
| OT-0298 | DONE | (on main by the enemies-combat round, commit 78b01d60, the same mirror: `Inventory::reloadPick`, `AppInventory::use`, the weapon part's request; my i |
| OT-0299 | CLOSED | the arming's call site is traced: 0x1024A7E0's only caller is the weapon's state 7 (0x10052CC0 at 0x10052E7B), mirrored in `Weapon_Entity.cpp` (inv- |
| OT-0303 | CLOSED | see OT-0259 |
| OT-0305 | STALE | the only caller of 0x10263490 is the death behaviour's update (0x10262D80, vtable 0x1031A388 + 0x14), mirrored in `DeathBehaviours.cpp:259` (`zd_Fla |
| OT-0308 | CLOSED | see OT-0257 |
| OT-0310 | CLOSED | (Round 4): the object maker `0xAE0A10` gives every object its `+4` from the context's `+0x508`, a record `0xAD7040` allocates at the context's start, |
| OT-0312 | DONE | (Round 4): `HumanPuppetFPS::handIk` (`HumanPuppetFPSArms.cpp`, solver 0x10011820 in `Rabbids/Math/InverseKinematics.h`): for a weapon in hand that isn't type 6 |
| OT-0318 | CLOSED | (Round 4): the players' flags word is the `.fir`'s `m_flags` (`0x70CB20` -> `0x70CDC0`, ORed into `+0x18` by `0x63E710`); bit 0 is the screen-space b |
| OT-0320 | DONE | (Round 4): the words +0x8C8..+0x908 the medicine's slip writes (slots 13..29) are the screen's own members, now written (`AppInventory::hotkeyWordSet |
| OT-0321 | DONE | (Round 4): the hand IK is mirrored (see OT-0312); the arm offsets of 0x10076760 were mirrored already (`armsOffset`, the row's text was stale); the f |
| OT-0337 | DONE | done with OT-0402 (a-flow-gpe.md Round 4): `BehaviourInteraction::walkIn` mirrors 0x101049C0 whole |
| OT-0338 | DONE | done with OT-0402 (a-flow-gpe.md Round 4): `BehaviourInteraction::walkIn` mirrors 0x101049C0 whole |
| OT-0197 | DONE | Done 2026-11-12 (sound audit SA-029): the sound-signal end has no guard now (`Actions/ActionSignals.cpp`) |
| OT-0209 | DONE | Done 2026-11-12 (sound audit SA-028) and OT-0195: the event-5 sender and GPE_Raven effect sounds are closed; the pigeon has no object (B) |

Rows moved to B by their own status: OT-0238, OT-0269, OT-0270, OT-0311, OT-0313, OT-0217, OT-0227.

Rows only partly stale (keep the rest as A): OT-0164 (its 'sorts each mesh particle on its own' half; the rest is A-09), OT-0115 (the diffuse address modes are used since 2026-11-12), OT-0239 (setMask done), OT-0242 (the HTML subset closed by census: `text_markup`), OT-0250 (`.fir` constants done), OT-0254, OT-0261 (the calibration half is B), OT-0264, OT-0304, OT-0315, OT-0317.

### 5.2 Stale markers in code and docs (verified against the code today, 2026-11-13)

`d.md` listed 11 stale code comments and said none had been edited. Reading each cited line now: 7 are fixed since (OT-0990, OT-1082, OT-1083, OT-1084, OT-1085, OT-1086, OT-1087) and 4 are still stale; OT-0361's comment is fixed too; this sweep found 3 more.

| Row | Where | What the comment or text says, and the fact | State |
|---|---|---|---|
| OT-0952 | `engine/src/LyN/Particles/ParticleDefinitions.h:264-265` | `globalColor` / `globalSize` still say `(use not traced)`; they are used (particles.cpp:130-131, :198, :912-915, CameraModifier.cpp:126) | **fixed 2026-11-14**: `ParticleDefinitions.h` says what the fields do (the draw, 0x492859; the quad generators' scale, 0x4E6D60) |
| OT-1014 | `engine/src/LyN/Skeleton/SkeletonModifier.cpp:333-334, CameraModifier.h:82, :90` | '+0x65 ... [I] read by the job, not mirrored': `Modifier::prepare()` reads it (0x637560) | **fixed 2026-11-14**: the three comments say `prepare()` reads +0x65 |
| OT-1057 | `engine/src/Rabbids/Bunnies/BunnyActor/BunnyActor.cpp:272-273` | 'only the tuning's armoured zombie sets them, 0x100994A0, [I] not mirrored': `armouredTake` sets them (BunnyActorSpecials.cpp:155-157) | **fixed 2026-11-13 (L8)**: the comment is the reset's full list now |
| OT-1058 | `engine/src/Rabbids/Bunnies/BunnyActor/BunnyActor.h:22-23, BunnyActor.cpp:387-388` | 'Its loot and serum callbacks and the auto-injector aren't mirrored' and 'the loot's callback ... isn't mirrored': mirrored (BunnyActorLoot.cpp, BunnyActorLoot.cpp, serum_->beforeDestroy at BunnyActor.cpp:296) | **fixed 2026-11-13 (L8)**: `BunnyActor.h` and `BunnyActor.cpp` say what is mirrored |
| new | `engine/src/LyN/World/Objects.cpp:1498` | '(the physics steps, 0xB690A0 / 0xB68FA0 / 0xB68CA0: MOTION isn't implemented)': MOTION is implemented (motion::Modifier at objects.cpp:27, :357-359; roadmap MOTION packages 1-7); the comment can say which step runs where | **fixed 2026-11-14**: it says the physics steps run once a frame in the host's frame, `Physics::update`, 0x647E00(1) |
| new | `engine/src/Rabbids/Player/PlayableActor/PlayableActorSenses.cpp:151` | 'behaviours 0x3D and 0x43 aren't mirrored': 0x3D is `BehaviourPairedPlayer` (Behaviour.cpp:92) and 0x43 is `BehaviourBackpack` (PlayerInteraction.h:137) | **fixed 2026-11-14**: it names the two behaviours' classes |
| new | `docs/deviations.md T45 (6)` | 'of the player manager's init (0x102DD2B0) only the sound helper on m_LoadingSoundBank': OT-0258 mirrored it whole in `PlayerManager::init` (2026-11-12) | **fixed 2026-11-14**: struck through, `PlayerManager::init` mirrors the init whole |

### 5.3 `d.md`: the 166 rows

**Update 2026-11-14:** the five claims the spot check could not clear are read: OT-0982 and OT-0983 (the wording "the AI director's notices" stood in T77 and in two code comments; now "the telemetry counters' notices", TrackingGlobalManager), OT-1014 (fixed in code), OT-1051 and OT-1061 (T48 (6) and T76 (4) already strike or correct the claim), OT-1079 (the roadmap's Circus row now strikes the death-line report); also OT-1054 (the "none (T24)" text is gone) and OT-1074 (T90 (8) was stale: struck through, `DoorBlocker::activation` mirrors `0x1016D960`). `d.md` is **not deleted**: 74 of its rows were never spot-checked, and eight say why they were kept or not changed (OT-0969, OT-0981 to OT-0984, OT-0986, OT-1009 and OT-1018, which the sweep did not find clearly stale). Each fixed or verified row's status says so.

Each row says what closed it. A spot check of 92 of them (the quoted stale claim searched for in `docs/` and `engine/src`, automated) found the claim gone in 87 and in the other 5 the phrase belongs to a different, current statement (OT-0982: a later row; OT-1014: the code comment above; OT-1051, OT-1061, OT-1079: the phrase also occurs in `known-bugs.md`, `deviations.md` T76 and `roadmap.md` for other facts). So the file's "doc text fixed" status holds. Once the four still-stale comments (and the three found here) in 5.2 are fixed, and the T90 (6e) / (8) text behind OT-1054 and OT-1074 is re-read (T40 (14), (1g), (2), (3), T45 (7) and T90 (2) are struck through in `deviations.md` today, checked), the whole file can be deleted: its content is this list's history.

- **doc text fixed** (133): OT-0941, OT-0942, OT-0943, OT-0944, OT-0945, OT-0946, OT-0947, OT-0948, OT-0949, OT-0950, OT-0951, OT-0953, OT-0954, OT-0956, OT-0957, OT-0958, OT-0959, OT-0960, OT-0961, OT-0962, OT-0963, OT-0964, OT-0965, OT-0966, OT-0967, OT-0968, OT-0970, OT-0971, OT-0972, OT-0973, OT-0974, OT-0975, OT-0976, OT-0977, OT-0978, OT-0979, OT-0980, OT-0985, OT-0987, OT-0988, OT-0989, OT-0991, OT-0992, OT-0993, OT-0994, OT-0995, OT-0996, OT-0997, OT-0998, OT-0999, OT-1000, OT-1002, OT-1003, OT-1004, OT-1005, OT-1006, OT-1007, OT-1008, OT-1010, OT-1011, OT-1012, OT-1013, OT-1015, OT-1016, OT-1017, OT-1019, OT-1020, OT-1021, OT-1022, OT-1024, OT-1025, OT-1026, OT-1027, OT-1028, OT-1029, OT-1030, OT-1031, OT-1032, OT-1033, OT-1034, OT-1035, OT-1037, OT-1038, OT-1039, OT-1040, OT-1041, OT-1042, OT-1043, OT-1044, OT-1048, OT-1049, OT-1050, OT-1051, OT-1052, OT-1053, OT-1055, OT-1056, OT-1059, OT-1060, OT-1061, OT-1062, OT-1063, OT-1064, OT-1065, OT-1066, OT-1067, OT-1068, OT-1069, OT-1070, OT-1071, OT-1072, OT-1075, OT-1076, OT-1077, OT-1078, OT-1079, OT-1080, OT-1081, OT-0171, OT-0172, OT-0183, OT-0186, OT-0210, OT-0215, OT-0225, OT-0230, OT-0232, OT-0360, OT-0371, OT-0377, OT-0390, OT-0397, OT-0408
- **code comment still stale** (9; OT-1057 and OT-1058 fixed 2026-11-13): OT-0952, OT-0990, OT-1014, OT-1082, OT-1083, OT-1084, OT-1085, OT-1086, OT-1087
- **not removed** (7): OT-1023, OT-1045, OT-1046, OT-1047, OT-1054, OT-1073, OT-1074
- **kept** (6): OT-0969, OT-0981, OT-0982, OT-0983, OT-0984, OT-0986
- **not changed** (2): OT-1009, OT-1018
- **code comment fixed** (2): OT-0366, OT-0375
- **... Not translated ... RDP_Scanner.rdp** (1): OT-0955
- **instead of 3** (1): OT-1001
- **death view' finds only T88). Delete 'age** (1): OT-1036
- **doc text fixed; the code comment says "[** (1): OT-0361
- **duplicate** (1): OT-0405

### 5.4 Retired rows still in `c.md`

**Done 2026-11-14:** the three rows are deleted and the section headings in `c.md` and the table in open-traces.md section 4 are recounted from the rows (208 checks: 12, 45, 28, 23, 12, 11, 22, 2, 16, 37).

OT-0860 and OT-0842 (the arena pistol over the hands after the M13 to M14 ladder capture: the port's, retired 2026-11-12) and OT-1198 (the wake's landing sound, known-bugs #243) are ticked `[x]`; delete the rows. Also the deviations rows that say 'Retired' (T117, T118, T123, T127, T129, T132, T133, T171: OT-0969) are short pointers by design.

### 5.5 The same item under several numbers

Merged in this file: OT-0053 = OT-0001; OT-0062 = OT-0047; OT-0063 = OT-0041; OT-0067 = OT-0056; OT-0107 = OT-0106 (and OT-0128 repeats OT-0108 (7)); OT-0081 = OT-0066 = OT-0073; OT-0083 = OT-0111 = OT-0146; OT-0110 repeats OT-0146's update-list half; OT-0116 = OT-0153 (+OT-0117, OT-0118, OT-0120, OT-0164 as its parts); OT-0095 = OT-0141; OT-0097 / OT-0098 / OT-0099 are parts of OT-0152; OT-0142 is part of OT-0158; OT-0173 = OT-0206; OT-0187 = OT-0188; OT-0261 = OT-0309 (with OT-0257 = OT-0308 closed); OT-0325 = OT-0350; OT-0351 = OT-0354; OT-0288 = OT-0301; OT-0405 = OT-0364; OT-0410 = OT-0016; OT-0391 = OT-0733; OT-0845 = OT-0853 = OT-0854 = OT-0938 = OT-0838; OT-0801 = OT-0896; OT-0893 = OT-0894. Inside B (the 30 rows that are the same item as another): {OT-0288, OT-0301}, {OT-0507, OT-0508, OT-0547}, {OT-0513, OT-0533, OT-0542, OT-0543}, {OT-0565, OT-0567, OT-0587, OT-0591}, {OT-0566, OT-0588}, {OT-0570, OT-0571}, {OT-0474, OT-0576}, {OT-0603, OT-0641}, {OT-0620, OT-0621}, {OT-0659, OT-0660, OT-0676}, {OT-0654, OT-0661}, {OT-0683, OT-0687, OT-0328}, {OT-0729, OT-0730}, {OT-0732, OT-0733}, {OT-0716, OT-0717, OT-0735}, {OT-0696, OT-0710}, {OT-0448, OT-0452, OT-0454, OT-0060}, {OT-0482, OT-0465}, {OT-0444, OT-0463}, {OT-0434, OT-0463}.

---

## 6. Outside the four buckets: E (permanent platform adaptations and blocked items)

The prior list's category E, kept so that nothing disappears: 109 rows in [e.md](open-traces/e.md). **Permanent adaptations (79):** macOS / Metal / SDL3 in place of Windows / Direct3D / DirectInput / XAudio2, the host CPU's libm and SSE estimates, the GamePad's second screen, Windows CRT state (rand()), heap-address orders; each has its row in the permanent table of [deviations.md](deviations.md) (the e.md note asks one agent to check that). **Blocked (30):** waiting for a capture, a decompile or an external binary; the ones the user could unblock are the AO sample pattern (OT-1115: needs a captured PC random-table state), the post chain's noise texture (OT-1120), an all-zero retail binding array (OT-1180 = OT-0892), Bink's private timing (OT-1137: it lives in binkw32.dll), the start screen's attract movie (OT-1193: blocked on the video player decision) and the CRT rand() state behind the loot deal (OT-1189 = OT-1208 in C-14). Tools-only rows (OT-1092, OT-1110, OT-1128, OT-1129, OT-1135, OT-1157) change no game behaviour.

- **Permanent (79):** OT-1088, OT-1089, OT-1090, OT-1091, OT-1093, OT-1094, OT-1095, OT-1097, OT-1098, OT-1099, OT-1100, OT-1101, OT-1104, OT-1105, OT-1106, OT-1108, OT-1109, OT-1111, OT-1112, OT-1113, OT-1114, OT-1116, OT-1117, OT-1119, OT-1121, OT-1122, OT-1123, OT-1124, OT-1125, OT-1126, OT-1127, OT-1130, OT-1131, OT-1132, OT-1133, OT-1134, OT-1138, OT-1139, OT-1140, OT-1141, OT-1142, OT-1143, OT-1145, OT-1146, OT-1149, OT-1150, OT-1151, OT-1152, OT-1153, OT-1155, OT-1156, OT-1158, OT-1160, OT-1204, OT-1161, OT-1162, OT-1163, OT-1164, OT-1165, OT-1166, OT-1167, OT-1169, OT-1170, OT-1171, OT-1173, OT-1174, OT-1175, OT-1179, OT-1181, OT-1182, OT-1184, OT-1186, OT-1187, OT-1188, OT-1190, OT-1191, OT-1192, OT-1194, OT-0017
- **Blocked (30):** OT-1092, OT-1096, OT-1102, OT-1103, OT-1107, OT-1110, OT-1115, OT-1118, OT-1120, OT-1128, OT-1129, OT-1135, OT-1136, OT-1137, OT-1144, OT-1147, OT-1148, OT-1154, OT-1157, OT-1159, OT-1168, OT-1172, OT-1176, OT-1177, OT-1178, OT-1180, OT-1183, OT-1185, OT-1189, OT-1193

---

## 7. Method, what was verified, and the limits

**Read:** the six A files, `b.md`, `c.md`, `d.md`, `e.md`, `open-traces.md`; `deviations.md` rows `T320` to `T348`; `roadmap.md`; the sound audit (`gaps.md`, `retail-checks.md`); `debug_features.md` section 9; the removed developer-console comparison note; `docs/known-bugs.md` (13 rows with a marker, 6 cited in the open traces, the other 7 are reproduced bugs, not missing pieces, except #102). **Searched:** `engine/src` and `tools` for `not|n't|never mirrored|traced|transcribed|implemented|built|decoded|ported|reproduced`, `untraced`, `unmirrored`, `still open`, `TODO`, `FIXME` (515 lines) and for `LOG_WARN` (198 calls).

**Verified:**

- every A row's status column was read (the 52 done or closed rows; 7 moved to B; 11 PARTLY; the rounds' notes on the open ones);
- for the DONE and CLOSED rows that cite code, every cited file and `Class::member` symbol exists in `engine/src` or `tools` (script, 24 rows, 0 missing);
- the four still-stale and the seven fixed code comments of `d.md`, and three stale comments found here, were read at their lines today (5.2);
- 92 of `d.md`'s quoted stale claims were searched for in `docs/` and `engine/src` (87 gone, 5 explained);
- A claims that a piece is *missing* were checked by search only where cheap: OT-0147 (`0x4B8950` has no hit in `engine/src`), OT-0151 (`remanence` appears only in a comment), OT-0061 / OT-0066 / OT-0073 / OT-0081 / OT-0096 / OT-0113 / OT-0127 / OT-0147 / OT-0315 (none of the exe addresses named in the row appears in `engine/src` or `tools`). The remaining A rows rest on their own verification column, and rows that say 'status not verified' in the open traces still do.

**Not done (limits):** no Ghidra session, so no address was re-read in the exe or the DLL; the B proofs are the open traces' and the docs' censuses, not re-run; the N-A items have no reach census; the C groupings merge by subject, so a sitting can need a save the user does not have yet (the row names the place); the 47 inert-class chain (A-03) and the full-suite rounds (A-01, A-05, OT-0028) were sized from their own plans, not re-estimated.

### 7.1 Coverage ledger

| Source | Rows | Where they are here |
|---|---:|---|
| a-physics-world.md (38) | 38 | A-01 to A-08, A-05 |
| a-rendering.md (92) | 92 | A-09 to A-17 |
| a-sound-misc.md open table (34) | 34 | A-08, A-18 to A-21; 0197 and 0209 in D (5.1); 0217 and 0227 in B-07 |
| a-player-ui.md (73) | 73 | A-05, A-22, A-23; 48 are in 5.1 and 5 moved to B (0238 in B-14; 0269, 0270, 0311 in B-13; 0313 in B-08); the other 20 are open |
| a-enemies-combat.md (18) | 18 | A-24 to A-27; 0337 and 0338 in 5.1 |
| a-flow-gpe.md (3 open + closed logs) | 3 | A-28; the closed logs are history |
| b.md (349) | 349 | B-01 to B-16 |
| c.md (207) | 207 | C-01 to C-14; 3 retired in 5.4 |
| d.md (166) | 166 | 5.3 |
| e.md (109) | 109 | section 6 |

