# Roadmap

How to work on the project, and what is still open. Finished work is not listed here: the specs describe it and the git history has the details.

## Status

The game can be played from a new game to the ending cinematic (a complete run on a fresh save was first reported on 2026-11-14). That doesn't mean every detail matches: known differences are in [deviations.md](deviations.md), the original's own bugs that we reproduce in [known-bugs.md](known-bugs.md), and what only the retail game can settle in [retail-checklist.md](retail-checklist.md).

## How to work

- **Verify, don't guess.** Change only what you have shown differs from the original: the exe (`ZOMBI.exe`), the DLL (`Rabbids.win32.f.dll`) or the data. If code and data can't settle something, change nothing and write it up as a retail check: what to do in the real game and what to look for.
- **Trace, cite, mark.** Cite the address at the code that mirrors it. Anything inferred is `[I]` and gets a Temporary entry in [deviations.md](deviations.md).
- **Numbering.** Deviations (`T…`) and known bugs (`#…`) are numbered. Take the next free number when you merge.
- **Check what the change can affect** with `tools/regress.sh`, against baselines made from your own build before the change:
  - docs only: nothing;
  - tools and the host layer without rendering: build, plus `--only <name>` for the cases that use it;
  - gameplay: `--texts`;
  - renderer, shaders, anything visual: `--renders`, plus `--texts` if gameplay is touched too;
  - engine-wide changes (the object pass, physics, animation, the archive reader): the full suite.
- **Game files stay out of the repository.** They live in `references/`, which git ignores. The Wii U shader sources and the Just Dance 4 ELF are read for names, structure and maths, never copied. The PC shader cache is the authority for PC shader maths.
- **Docs are the spec.** Update them in the same commit as the code.

The rest of the rules are in [fidelity.md](fidelity.md) and [conventions.md](conventions.md).

## Open

### Needs tracing

- **The first-person arms are lit wrongly in the Nightmare chute**: going down the chute in the Nightmare, the viewmodel arms are bright in our build while in retail they are dark, along with the whole chute (checked in retail by the maintainer). Not traced. The arms take their light from the world's lighting at the player's position (the player's light probe or the sector's ambient and the lights that reach the arms, plus any viewmodel-specific ambient), so start from how the exe lights the first-person arms (the arms' material and the light set used for the viewmodel pass, the ambient or probe lookup, and whether a darkness or exposure setting of the chute's sector or render parameters applies to them) against ours (`Host/Render/Metal` lights and the viewmodel pass, `LyN/K3D` lights and render parameters, the sector the player is in while sliding). Check other dark areas (the arms in other dark rooms) for the same. **Traced 2026-11-23, not fixed (second round, same day):** the chute is the shaft fall (`CineEVT_RTC_MNm__M01_Nightmare_Fall`, scripted action 505, the player moved to `Cine_Teleport_in` at z 2.24, then falling to about z -24 in about 2 s and teleported to `Cine_Teleport_out` at z -29.8). Ours lights the arms only with retained SH (the arms' Hips sample): the shaft lies between PointCloudHaut (probes at z >= about 2.85; the platform's sample at (0.74, -25.79, 3.78) hits, group 3, c0 about 0.05) and PointCloudBas (z <= -26.6), the sample misses from the first fall frame on, and a miss leaves the block's last hit (c0 = 0.085, 0.068, 0.042, from about (-1.31, -25.68, 2.94)). The exe keeps the block on a miss too (`0x529FF0` -> `0x4D04E0` -> `0x4D0570` -> `0x4CF790` / `0x4CF8D0`, the coefficients written only on a full tetrahedron hit), so retail's dark arms (dark from the very first frame of the fall, the maintainer's check) need the block zeroed: `0x5AE200` does it whenever `0x5AE120` builds or reuses a render instance, which `0x5297C0` does (through `0x529FF0`) when the instance is missing or its `+0x40` differs from the generation counter `DAT_00D310E0`. **What was ruled out** (details in [formats/lighting.md](formats/lighting.md#sh-probe-cloud-type-12), The render instance's generation): the counter is bumped only by `0x476D60` (level reset), `0x4B60A0` (a view's scene target recreated, and only for a view with `+0x2C4` set), `0x478F50` (a message of kind 1 and code 1 to the device or the visibility manager: no sender found; the DLL's ABI has no call that sends it), `0x482BB0` and the destructor / release of the sampler-state table `0xC6BE34` (`0x4C3890`, `0x4C3B50`). `0x482BB0`'s gate `settings+0x238` is **not** the shake curve (the earlier note): the post-process object is at settings `+0x220`, so it is post `+0x18`, the bloom group's `FAKE_HDR_LUM` switch, which no shipped `.rdp` (432) or M00 settings block (246) sets: that site never fires. `0x4B60A0` needs a size or type change of a view's target: the cinematic's bars are a post effect (`CINE_FX_BackBorder.rdp`), not a view rectangle, and nothing found changes a view at the fall's start. The arms' `.lod` has one level, so `0x537810`'s per-level instances do not apply; the arms' materials do not change at the start (`--survivor-look`); the group factors of the volumes (`RDP_Nightmare_haut` / `_bas`, 0.75 light factor, precomputed factors 1) do not darken them. Not found: the event at the cinematic's start that makes the exe rebuild the arms' render instance (or send the message `0x478F50` takes); the sender of that message and the writer of a view's `+0x2C4` are the untraced links. **Deviation applied 2026-11-23 (T360, [deviations.md](deviations.md)):** the arms' SH block is zeroed once where a locked cinematic takes control (`PlayerManager::cinematicSet`), what `0x5AE200` does in retail, so the fall's arms are dark from the first frame as the maintainer saw; the exe's own event is still not found (the row stays open for it; revert: remove the one call). Doc corrections done: the SH block's `+0x44` is the cloud epoch `DAT_00D93CB0+0x420` (bumped by `0x63F550` when a type-12 point-cloud light component changes registration), not a frame stamp; the `0x80000` re-lookup flag is set by `0x4D1B70` when the matrix changed and by `0x5297C0`; `Scene.h`'s block comment follows. Question for the maintainer (retail): does the same darkening happen when a lit probe-cloud room is left into a cloudless dark corridor (that would show a rebuild at a cloud change rather than at a cinematic's start)? **Third round, 2026-11-24 (no trigger found, T360 stays):** the exe's free and rebuild routes of a render instance (`0x4D21B0` and its callers, `0x5AE120` / `0x5ADC90`), every writer of the SH block (only `0x5AE200` and a hit of `0x4D0570`), the seven bump sites of the counter again, the render-target manager (`0x4C3890` / `0x4C3B50` run at device shutdown and a display-size change only), the DLL's cinematic start (`cinematicSet`: the layout's natives are plain field writes and its rectangles do not depend on a cinematic) and the teleport (`0x62FBE0` only queues) were traced: none is reached by a locked cinematic's start; what is still unknown is the sender of `0x478F50`'s message and the writer of a view's `+0x2C4` / `+0x1B0` ([formats/lighting.md](formats/lighting.md#sh-probe-cloud-type-12), Second trace). The engine's arms already leave the cloud on the platform's edge (x about -0.76) a step before the cinematic, keeping the block, which the exe's code as read does too. Retail checks that would settle it: do the arms darken at the platform's edge or only at the fall's first frame, and does a second dynamic object in sight (the weapon in hand, a zombie) darken at that frame too? **Retail answers from the maintainer (2026-11-24):** the arms darken at the fall's first frame (not before; the platform edge cannot be checked, the arms are not visible while crouching); no other dynamic object is in sight at that frame (no weapon in the Nightmare, no zombie in the empty room), so the whole-scene versus per-object question stays open.
- **Flicker on decals** (investigated 2026-11-23, not reproduced): decals flicker as the camera angle changes, reported with the CCTV monitors, which are fixed. CrackDirt decals draw LESSEQUAL without bias like the exe (`0x4EF9A0`); in the Nursery view a 1 ulp bias changes 48 to 66 pixels of 920,000, far away only (the top of the frame), 6 ulps 350 to 570: far decals do sit within a few ulps of their surface at distance, but nothing flickers visibly in the headless sweeps. Sector visibility (`ZD_NO_SECTORS`, `ZD_NO_FRUSTUM_CULL`, `ZD_NO_OCCLUDERS`) hides nothing wrongly in the 27 cameras. The exe sets no depth bias for the transparency list (the state block applier `0x5A1990` writes only ZFUNC, ZWRITEENABLE and stencil; the only DEPTHBIAS writes are the shadow maps', `0x5A8A00`). Left: a retail look at a far decal, or a log from a run that shows it.
- **Sound**: the remaining gaps (SA-008, SA-024, SA-025) are in [sound_audit/gaps.md](sound_audit/gaps.md), the other limits in [sound.md](formats/sound.md).
- **Physics queries**: the shape pairs and query limits still missing are in [motion.md](formats/motion.md) (T201, T203).
- **Scripts and text**: 3D, wrapped and viewport text paths (T107 to T109), [scripts.md](gameplay/flow/scripts.md).
- Everything else that is not mirrored or not traced is in [open-traces.md](open-traces.md).

### Needs a comparison with the retail game

- **Enemies**: attacks, traversal and managers, [zombies.md](gameplay/zombies.md); crows and rats, [ambient_animals.md](gameplay/ambient_animals.md).
- **Combat and loot**: bolts that stay in a corpse; a hanged corpse's loot screen that once didn't open (run with `ZD_LOOT_TRACE=1`), [loot.md](gameplay/loot.md).
- **Campaign**: the Circus arena after a death, the Nursery and Church hordes, the Tower and the last mission's extraction, the Palace grabs, [campaign.md](gameplay/flow/campaign.md).
- **Picture**: water flicker at some angles, [water.md](gameplay/water.md); the minimap's brightness, [minimap.md](gameplay/minimap.md); the scanner's glow on dead zombies (deviation 12), [scanner.md](gameplay/scanner.md).
- **Player and menus**: gauges, prompts and input, [player.md](player.md); the front end, [front_end.md](gameplay/flow/front_end.md); videos, [video.md](formats/video.md).

### VR (this branch)

- The notebook, letters, CCTV and door codes on the Prepper Pad.
- A button layout that uses what the pad has freed.
- More testing on Windows, and with headsets and controllers other than the Quest 2's.

What is built and how is in [vr.md](after-finishing/vr.md).

### Ports and tools

- **Vulkan on real hardware**: most testing was through MoltenVK and Wine. Native Windows and Linux runs, audio quality and load times need checking, [vulkan-backend.md](after-finishing/vulkan-backend.md), [windows-linux-port.md](after-finishing/windows-linux-port.md).
- **Render thread**: the headless runs still draw in the old order, [render-thread.md](after-finishing/render-thread.md).
- **Performance**: the remaining steps are in [performance_report.md](performance_report.md).
- **Regression cases**: `zombie_fight` can miss its capture on a critical hit; `pistol_critical` sometimes starts with a bloody mouth; a three-cadaver case is missing.

Optional features and later ideas are in [after-finishing](after-finishing/README.md).
