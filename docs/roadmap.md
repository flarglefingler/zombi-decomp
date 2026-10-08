# Roadmap

The plan, in order. It's shared by every agent working on this repo (Claude, Codex). Read [CLAUDE.md](../CLAUDE.md), [fidelity.md](fidelity.md) and [conventions.md](conventions.md) first: they're the rules, and this file is the work.

## How to work

- **Verify, don't guess.** Fix only what you've shown differs from the original: the exe (`ZOMBI.exe`), the DLL (`Rabbids.win32.f.dll`) or the data. If ours already matches, leave it, even if it feels off in play. If something can't be settled from code or data, change nothing: write it up as a retail check (what to do in the real game, and what to look for) in the spec's retail-check section. The user owns the game and checks.
- **A verification pass reports a checklist.** Each item is *faithful* (with the evidence: addresses, data, measurements), *fixed* (what was wrong), or *needs retail* (what to look for). Verify the whole system, not just the reported symptom.
- **Trace, cite, mark.** Cite the address at the code that mirrors it. Anything inferred is `[I]` and gets a Temporary entry in [deviations.md](deviations.md). Original bugs are reproduced and listed in [known-bugs.md](known-bugs.md).
- **Numbering.** Deviation (`T…`) and known-bug (`#…`) numbers collide between parallel branches. Take the next free number after main's highest *at merge time*, and fix every reference.
- **Branches.** Work on your own branch or worktree, merge `main` into it often, and keep edits to files another agent owns small. Claim a task below (put your name in its Owner field and commit that) before starting, so two agents don't take the same one.
- **Check before merging, sized to the change.** `tools/regress.sh` compares against baselines stored from main's build before your change; every difference must be explained, and new behaviour gets new cases. The full suite (69 renders, 136 headless checks) is slow, so run what the change can affect:
  - docs only: nothing;
  - tools, the console, the host layer without rendering: build, plus `--only <name>` for the cases that use it;
  - gameplay and game code (zombies, weapons, the player): `--texts`, the headless checks;
  - renderer, shaders, anything visual: `--renders`, plus `--texts` if gameplay is touched too;
  - engine-wide changes (the object pass, the physics core, animation, the archive reader, anything both sides use): the full suite.

  `-j N` runs N cases at a time (default 4). Only the cases that ran are compared, and a case that didn't finish is a failure.
- **Don't rebuild `engine/build` while a viewer runs from it** (`pgrep -f engine/build/zd_viewer`). The user often has one open. Build into another directory (`engine/build-check`) and run `ZD_BIN=engine/build-check tools/regress.sh`.
- **References are read-only.** Game files stay in `references/` (git-ignored). The Wii U shader sources (`references/ZombiU/content/assets/shaders`, `.fx` / `.fxh`) and the Just Dance 4 ELF are for names, structure and maths, never copied. The PC shader cache (`Cache/fxlist_PC.fxl`) is the authority for PC shader maths.
- **Layout.** New files go into the matching class or family folder ([engine.md](engine.md), Layout). The game code reaches the engine only through the AI function table and `abi/`.
- **Docs are the spec.** Update them in the same commit. Scratch output and screenshots go outside the repo.
- **Push.** After a merge round, push `main` to the private GitHub remote, first checking that no game files are in the diff.

## Phase 0: first thing

- [x] **Preserve the blood puddle** (Owner: Claude). `0x10265610` is mirrored in `rabbids::CharacterVFX` (`gamecode/rabbids/vfx/character_vfx_hits.cpp`, `CharacterVFX::puddle`), called from the update (`0x1026AC20`) after the mouth's timer, as the original does:
  - the trigger `+0x1C0`;
  - the effect `+0x26C`;
  - the template `+0xE8` (`m_BloodPuddle_SFXTemplate`, `VFX_Zombies_Generic_BloodDeadZombi`).

  Gates: trigger set, no puddle yet, not decaying, enabled, and the puppet at rest (vt+0xB4). It casts a ray 0.5 m down from `m_BoneId_Default`, ignoring the zombie. At the first hit it builds a frame from the hit normal and the puppet object's sight (its vt+0x2C, exe `0x710970`: traced, no `[I]`), lifts z by 0.01, and calls `effectSpawn(template, 0, m, false)`. The clear destroys it and clears the trigger (`0x10269A70`); the decay's start does too, which isn't mirrored yet.

  **The trigger is never armed:** the original never sets `+0x1C0` (known-bugs #52), so this is preserved, unreachable code, and every regression case is identical. Later it's a candidate switch for the enhanced profile ([gameplay/gore.md](gameplay/gore.md) 11, 13).

## Phase 1: verify and finish what exists

### Rendering
- [x] **Inventory every pass of the original's frame** (Owner: Codex): the PC cache, exe calls, settings gates and Metal passes are checked in [formats/shader-audit.md](formats/shader-audit.md). It distinguishes active passes from the AO (its compute never drawn by ZOMBI, the "Rabbids" project's gate; its apply settings-gated) and cached but dormant remanence and blur variants; missing material families are listed there.
- [x] **Check every existing Metal shader** (Owner: Codex) against its PC source and cache variants: corrected the BasicRabbids G-buffer dynamic bit and SkyMat layer-zero alpha; see [formats/shader-audit.md](formats/shader-audit.md). This check does not claim byte-for-byte comparison of every compiled variant or completion of unported material classes.
- [x] **Trace reachability for unported cached material families** (Owner: Codex). [formats/shader-audit.md](formats/shader-audit.md#cached-paths-outside-the-current-renderer) records the shipped material, world, component and trail bindings for BasicOpaque, GPUSprite, PixelTransparency, SelfIllumOpaque, SimpleSprite and VertexTransparency. Some are initially drawable in gameplay worlds; others need weather, script or UI activation, and exact shader-key selection is still a separate trace. No shaders were ported. Script-driven activation of dormant post effects remains separate; AO has its original gates (the project's and the settings').
- [x] **Port initially drawable cached materials** (Owner: Codex): VertexLitTransparency (Nursery bus windows and T67 trail shader key), BasicOpaque (supermarket shop and Palace / Front Underground ground), then SelfIllum (bunker guard-room screen). The exe-selected file/technique and material defines, PC cache keys, Metal equations, parser continuation and target captures are in [formats/shader-audit.md](formats/shader-audit.md#initially-drawable-cached-material-ports-2026-10-08). Against `b69da4c`, all 170 text cases matched and all 92 render cases passed; a 2-pixel AO difference vanished on repeat, and the 14-pixel AO difference reproduced exactly in a fresh build of the starting commit. The guard screen's animated Bink input still needs a video decoder; its material and subsequent SplashRabbids layer are decoded. GPUSprite follows the weather work.
- [x] **Compare side by side** with the retail captures in `references/reference-photos/` (Safe House rooms, outside the saferoom, the news stand, a menu/UI reference, `flickering-decals.mov`). The flickering decals tie to the old CrackDirt decal nondeterminism. **Done** (2026-10-08): the user compared our renders side by side with retail and found them at parity; no further rendering verification pass is planned.
- [x] **The first-person arms and weapon go black or badly lit in some spots** (Owner: Codex). The PC shaders and exe confirm that the arms and weapon take SH from the first containing point cloud, ambient from the render settings, the scene's deferred lights, and the torch's existing first-person fill. The engine had kept only the first cloud and substituted its nearest probe on a miss; it now searches every active cloud and only accepts a containing tetrahedron; a miss retains the instance's last SH while `USE_SH` stays enabled ([formats/lighting.md](formats/lighting.md#sh-probe-cloud-type-12)). Ravens Flat's exterior arm and gun views with the torch on and off, plus cloud-miss and no-cloud dynamic-mask views, are render regressions. A retail capture of any remaining dark spot is still requested in [formats/visual.md](formats/visual.md#retail-checks); no extra fill was added.
- [x] **Zombie rendering: run-time layers, culling, LOD** (Owner: Claude). Explosive and jammer zombies had no hair and armoured ones no visor; parts of zombies culled wrongly (a head floating where its body was culled). Fixed:
  - **The layers.** A run-time visual's CrackDirt decals (the hair bands and beards) and forward BasicRabbids (the explosive's and nurses' hair, the visors, the eyes' wet layer, the guards' hats, the Browning's sights) were dropped; they now draw as the scene's, skinned (`GM_vs_Main_Skinning`, a new `basic.metal` `FW_vs_Main_Skinning`, the PC cache's `USE_GEOM1` variants). No run-time material has a refracting, smog or sky layer ([formats/visual.md](formats/visual.md#skinned-meshes)).
  - **The parts' sectors.** A head or accessory `TBL_LinkCreate` links is placed by itself (`0x63E1E0`, by its box in its bone's space); a shape object (the outfit, the eyes) keeps the sectors its copy took (`0x63D960`, sector 0 for a character); the engine had it the other way round. Run-time objects now have volumes from their components (`0x63DB30` flag 4, the table's `+0x68` box, `0x69EF20`), deviations.md T34 for the classes not matched.
  - **Faithful:** the parts' bone-space volumes (`0x63EDD0`), the frustum test, the LOD pick (every character set has one level), the head kit's render bit.
  - Checks: `tools/regress.sh` (full) against the starting commit's build, new cases `zombie_hair_explosive`, `zombie_hair_nurse`, `zombie_visor_armored`, `zombie_hair_band`, `zombie_floating_head`; retail checks in [formats/visual.md](formats/visual.md#retail-checks).
- [x] **Volumetric regressions** (Owner: Codex): the shadow-map caster pass now traverses from each light's camera, as the original does (`0x4B3A90` → `0x47DDD0` → `0x47D990`), and the no-start-sector path still clips casters to its frustum (`0x47E0A0`). The PC shaft shader was already using that shadow map. The Ravens Flat exterior leak is gone while the disco room stays lit. In the crypt, the grate shapes the shaft when the Front Gates art is absent; `M04M05_FrontSwamptoFrontGates` loads geometry above the grate that darkens it. Both world states and both Ravens views have regression cases ([formats/lighting.md](formats/lighting.md), Volumetric shafts). Reviewed (Claude): `DAT_00D93CB0` is the device the shadow pass sets the light's view on (`0x477BA0`, `0x482F90`), so the light-camera start is the exe's and the earlier camera-sector start was wrong.

### Physics
- [x] **MOTION package 6: the box and hull contact pairs, props** (Owner: Claude): the library's box and hull pairs (the meshes' `0x91D4D0` / `0x923B10`, box–capsule `0x92A530`, the hull pairs; deviations T53) and MPR for the overlaps (`0x91ACF0`, T60); the level's dynamic MOTION bodies in zd_player and zd_viewer; props resting, pushed by the zones, bullets and the bat, with their contact sounds; the spitter's slime ball landing ([formats/motion.md](formats/motion.md) 11, package 6). **Done** (formats/motion.md 10): every box and hull pair and the hull's construction, bit for bit against the exe under the emulator; MPR and the box tests for the overlaps; the props taken into the tools' world, resting and pushed by the zones with their sounds; the door zones; the object pass's live rank lists (the slime ball lands: 15 on the player and the puddle). Bullets and the bat don't reach the props yet: the engine's queries don't see their bodies (deviations.md T68, the library's queries, package 7). Regression against main's `d6055f9` (a scratch build), in two steps. Without the object pass, 164 cases differ: every zd_player output's new line (the objects taken in); the props' contact sounds at the start (the hanged man's chair, a subway cone), which move the sound system's random levels and variations of every later sound (breaths, footsteps, voices) and the live sounds' count; ragdolls and zones meeting props (a dead zombie's ragdoll against a cone, `player_corpse_push`'s cone ahead of the player, the zombies' buckets and the Palace's chairs pushed in renders); the props settled 0.8 cm onto the floor in the subway's renders; `motion_check`'s counts of shapes on dynamic bodies. The object pass alone, 37 cases: the bullets' impacts and pafs, the effects' first updates (their draws, states and projectors) a frame earlier, the zombies' hits and the fights after them, `zombie_explosive`'s blast a frame further on, the slime ball's landing. After merging main's `f1e8597`, against the branch's outputs before it: main's new cases and its own changes only (the super zombie's smoke and the zombies' blood mouths in the Palace's and the explosives' cases and renders).
- [ ] **MOTION package 7: queries on the library** (Owner: Claude): rays, sweeps and overlaps on MOTION's own world ([formats/motion.md](formats/motion.md) 11, package 7), retiring the stand-ins (T8, T16, T37 (1), T68, firearms' package-1 stand-in): bullets and the bat reach the props, and every case that casts is compared with the stand-ins' numbers. Also the query interface the sound propagation needs (`0x5CE550` / `0x5CF860` / `0x5CF1F0`, Codex's next after it).

### AI and zombies
- [x] **Zombies lose the player as soon as they round a corner** ("dumb as a doorknob") (Owner: Claude). Verified against the DLL: sight, the 1 s memory (a 0.5 s confirmation clock), the last-known-position hand-off, smell and noise, the investigation and the roaming after it, the enemy manager, the path follower: all faithful ([gameplay/zombies.md](gameplay/zombies.md) 5.2, regression case `zombie_lose_corner`); the subway's roamers walk at half the player's walking speed, which is the original's. Fixed on the way: the crawl (crawl zones under shutters and in vents, a lost leg; the Zde world's layer pairing, the zone objects in the engine's world, the head's sphere), 6.6. Retail checks: 11.1.
- [ ] **Zombies climb ladders** (evolved and super zombies only, up only): the NET module (`.net`, `NET_*` natives), the `Crossable_Gen`'s NET ends, the follower's crossing state 4, the climbing GoTo (`0x10281FF0`) and a tools switch for an evolved zombie; traced in [gameplay/zombies.md](gameplay/zombies.md) 6.2, the Safe House's ladder at (−38.48, −35.52, 64.92).
- [x] **The outfit and head picks** (Owner: Claude) leave pieces missing or odd, and some families (guards, soldiers) seem to pick from a tiny selection: verified the whole appearance randomizer against the DLL and the data ([gameplay/zombies.md](gameplay/zombies.md) 7.7: the chain, every family's tables and how many looks each can make, the kits per area). The picks were faithful but for the textile sets, now mirrored (`rabbids::EnumTextileSetManager` and the bodies' colour picks, `0x10279D90`: the Casual, Chav and Trader outfits skipped up to two table draws each). The guards and soldiers have one uniform each in the data; the viewer now reseeds from the clock's second in play, as the game does. Retail checks: zombies.md 11.1, 10 to 13 (the area kits, the same looks every launch, the skin tones, the OmegaGuard's two heads, known-bugs #94).
- [ ] **Show the outfits' skin sets, materials and colours.** The picks are mirrored, their application isn't (deviations T20): `MATANIM_CreateInstanceAnimSpec` (exe `0x7D5250` → `0x7D5420`) swapping a part's material for an `MNG_Material_Definition` entry's `.mta`, and the colours, from `Shape_Manager`'s `0x10278F60`, `0x10279D90`, `0x102794E0`, `0x10279880` and `0x1027A0C0`. It's most of the guards' and soldiers' variety (the heads' and bodies' Caucasian, African and Asian skins and tints), the civilians' clothes' colours, and some of the odd looks (a head kit's own skin, Asian or rotten, over a Caucasian body, where the game puts the skin set's matching pair) ([gameplay/zombies.md](gameplay/zombies.md) 7.7). Engine and renderer work, with the rendering agent.
- [x] **Build the special zombie types** (Owner: Claude): all eight packages of [gameplay/zombie_types.md](gameplay/zombie_types.md) are in (evolved, armored, spitter, explosive, super and the doctor, the jammer, the screamer, the stuck zombie), with the retail verification of every type's health and the critical's exclusions (zombie_types.md 15: the pistol's shots to kill per type, the ghost's look and shadow). What stays unmirrored is listed per type in deviations.md T65 and T69 and zombie_types.md 14: the camera shakes, burning, the doctor's eye extraction (serum, inventory, GamePad), the jammer's GamePad jamming and BOUH, the screamer's and stuck zombie's mission-script parts, the player-zombie loot, the kill statistics.
- [ ] **Verify the rest of the brain:** attacks, traversal, the managers.

### Weapons
- [x] **Automatic fire** (Owner: Codex; rifles, SMGs; traced in firearms.md 8.6, all four shipped continuous templates checked headlessly).
- [x] **No rumble and no dry click from the automatics** (Owner: Claude; the user's live play, 2026-10-08). Every fire mode verified against the DLL ([gameplay/firearms.md](gameplay/firearms.md) 8.6, The fire modes): the single and pump/bolt guns were faithful; the automatics now rumble on every shot (`0x100557AF`), click when empty (`0x10053020`'s continuous play, `0x1025E900`'s empty path), play their burst's tail (`0x1025E690`), and stop on the retail release (behaviour `0x21`, two rounds at least: `0x100F2806`..`0x100F2A63`, retiring T67 (1)); the rumble manager picks as `0x102BE600` does (known-bugs #96, #97). Checks: `auto_burst`, `auto_burst_empty`, `shotgun_empty`.
- [x] **Muzzle flash, shell ejection, bullet trails, impacts** (Owner: Codex; firearms.md package 7). The bullet's TRG XMen modifier builds its history strip and draws the active `VertexLitTransparency` layer.
- [x] **Trace the bullet trail's remaining XMen details** (Owner: Codex): the `0x543C50` two-pass smoothing stencil, the `+0x58` fade rate from `0x543960`, and the `0x5431E0` camera-world backward axis are traced and mirrored ([gameplay/firearms.md](gameplay/firearms.md) 8.6).
- [ ] **Inventory the original way** (Owner: Claude; firearms.md package 6):
  - **The backpack:** Tab, put the weapon away, the third-person kneel, the bag out, the inventory UI.
  - **The HUD:** the loot popup on the left when an item is picked up or given.
  - **The rest:** weapon switching and ammo pickups; the spare rounds come from the backpack (it replaces `PlayableActor::zd_Reserve`).
  - **Until missions exist:** a temporary console `give_item`.
- [ ] **The hammer**, after the inventory: ripping boards off doors, barricading doors with planks.

### Player
- [x] **Camera screen effects follow the view** (Owner: Codex). The DLL's camera parenting for blood (`0x100DC8B0`) and spit (`0x100E2EE0`) was already mirrored; the missing engine paths were element `0x200` (local particles at `0x4E12A0`, world quads at `0x491010` / `0x492830`) and `.pam` `0x1040` (old particles carried at `0x4E6FD0`). `Blood_OnCam.pam` uses the first path, `Spit_OnCam.pam` the second. Moving and turning render cases cover both. Against the starting commit's baselines, all 170 `--texts` cases are identical; `--renders` has 81 identical and 12 explained changes: three blood-on-camera, two spit-on-camera, two first-person muzzle-flash and five other blood-effect views (`zombie_finish_blow`, `zombie_half_head`, `zombie_in_splatter`, `zombie_ragdoll_mid`, `zombie_ragdoll_rest`). Those use the shipped `0x307` or `0x1044` flags; no geometry or unrelated view changed. No new [I] path was added ([formats/vfx.md](formats/vfx.md)).
- [ ] **Two sets of footsteps while aiming any weapon**, and odd footstep detection. (Owner: Codex) The timed and animation signal paths and the GMat ray are traced; the physics surfaces still use the MOTION stand-in (deviations T8/T16). The location and retail audio comparison in [player.md](player.md#phase-1-player-retail-checks) remain.
- [ ] **Some vaults end with the player on top of the object,** where retail doesn't. (Owner: Codex) The Safe House sofa and counter follow the shipped root motion and collision; compare the exact objects in retail as [player.md](player.md#phase-1-player-retail-checks) specifies before changing a landing.
- [ ] **Ladders:** (Owner: Codex)
  - [x] pulling one down from the top: the two reflected parts now slide and the ladder sound plays (`0x10174E60`, `0x101751A0`);
  - [x] the climb seems too fast: timed retail comparison remains ([player.md](player.md#phase-1-player-retail-checks)); Closed by the user (2026-10-08) after comparing with retail.
  - [x] the weapon now finishes lowering before the enter action (`0x100FB490`, `0x100E6D30`).

### UI and sound
- [ ] **Verify the HUD** against the original (health, battery, crosshairs, ammo, prompts).
- [x] **Sound pan matrix, T66 (3).** (Owner: Codex) The single-micro stereo route now uses the shipped channel positions, flags, side and distance bounds, spread and MIC angular thresholds (`0x5F2980`, `0x5F2BB0`, `0x5F2EA0`, `0x5F3310`, `0x5D3D90`). Left/right/rear, blended stereo-channel and 2D spread WAV checks are in [formats/sound.md](formats/sound.md). Against the starting `f1643ef` text baseline, 166 cases were identical; the only difference was an added diagnostic blend-range print in `sound_filter_distance`, which was removed and that case then matched exactly. The wall/door path remains separate.
- [ ] **Sound: environmental processing,** (Owner: Codex) traced from the exe's XAudio2 / X3DAudio use and the data's parameters:
  - per-room reverb (functional, with the original's parameters; not an emulation of XAudio2's algorithm; log it as a deliberate deviation);
  - occlusion and obstruction (muffling behind surfaces);
  - distance filters and 3D panning.
- [ ] **Verify the rest of sound.** (Owner: Codex)
  - Verified this pass: shipped distance/filter curves, bus routing and levels, kit random level and user pitch, the two field layers' area/bind behaviour, and the DLL's timed and signal footstep paths. Added `Categories.sca` voice limits and stealing (`0x5C9030`, `0x5CB200`, `0x5C90D0`) and the snapshot's group type-1 low-pass (`0x5DBF40`, `0x5DFB20`, `0x5F52A0`). [formats/sound.md](formats/sound.md) records the addresses and remaining checks.
  - Open: the wall/door propagation cutoff (`0x5CE550`, `0x5CF860`, `0x5CF1F0`) still needs its complete interface and state trace before a faithful implementation. The equal-distance open/wall WAVs remain identical. Aimed footsteps still need the exact retail walk check; category limits now reject a same-frame duplicate in the regression.
  - Regression against the pre-change `bc19c77` text baseline: 58 existing cases differ in sound and breath logs (refused capped voices, then different local sound random draws; `sound_filter_distance` also prints the new inspection fields). After stripping those audio lines, every existing case's game state is identical. Main's new screamer case has no starting baseline; the added `zombie_screamer_bus_filter` case passes repeatably and logs the 300 Hz zombie-bus cutoff.

### Leftovers
- [x] **`wor::Objects::pass` should re-read each rank's list count live,** as the exe does (`0x601010`; duplicates join at once, `0x6108D0`). This removes the bullet's one-frame lag, but it shifts every spawn's timing, so do it alone, with a full re-baseline. **Done** with MOTION package 6 (its own commit and its own regression step: the spitter's slime ball needs it, its flight's start turning off the pair with the spitter's arm before the physics step).
- [ ] **Rebuild `zombie_fight`:** the bat's view kick moved the random draws, and the third hit is now a critical. Add a tools-only switch that suppresses criticals.
- [ ] **The blood mouth starts several times per zombie** in the first second (`pistol_critical`): pooled copies, or a lifecycle bug? Verify.
- [ ] **A cheap-cadaver case:** more than 2 cadavers, three kills.
- [ ] **Console `god` and `notarget`:** they need a tools-only hook in the game code's tools export (`abi/tools.h`).

## Phase 1b, in parallel: SDL3 (host only)

- [x] **Move `host/platform`** (Owner: Claude) (window, input, frame loop) to SDL3, pulled in through CMake at a pinned version. Keep Metal through SDL's Metal view. Done: SDL 3.4.16 fetched and built statically (`host/platform/sdl3.cmake`), the window's CAMetalLayer from SDL's Metal view set up as MTKView's was, the frames paced by the display, Esc as before; the Cocoa app code is gone ([engine.md](engine.md), Build and run).
- [x] **Gamepads, the host's part** (Owner: Claude): SDL's gamepad API read every frame into XInput's own state (the four user indices, `platform::XInputPad`), what the exe's pad starts from; the exe's and the DLL's reading of a pad traced ([player.md](player.md), The pad).
- [ ] **The pad in the game** (Owner: Codex; engine and gamecode, not host-only): fed into the game's own Xbox 360 pad mapping (`m_PadMapping_Xbox360Pad`), not a mapping of our own. The engine's `io::Interface` (`abi/`) over the pad state as the exe's Gear pad and LyN's pad layer make it (the buttons, the per-axis dead zones, the threshold of 30, the sticks' length, the triggers as stick 2), then the DLL's bindings per group (`0x10005210` and the binding kinds' vtables), the key tests' pad half, the move stick, the look's pad part (`0x100EFA70`) and the platform's glyph set (`0x101990B0`); the rumble. Check with a pad: move, look, sprint, crouch areas, interact, shove, aim and fire. **Current status (2026-10-07):** Xbox One S pad verified in live play, including shot and reload rumble; scripted pad crouch, movement and prompts are in regress.sh. The four rumble hooks in AI-owned zombie/entity files are a traced handoff in [player.md](player.md), and the look assist branches remain T64, so this item stays open.
- [x] **Proper text input** (Owner: Claude) for the developer console (dead keys, input methods): SDL's text input while its window is open, a composition shown at the caret ([devconsole.md](devconsole.md), The window).
- [x] **Get right** (Owner: Claude): mouse capture, mapping keys to the game's Windows virtual keys, Retina scaling. The offscreen regression path must stay unchanged and identical: it never starts SDL; `tools/regress.sh` passes, the full suite against 9eabdb6's build, every text and 59 of 60 renders identical (`ravens_flat_disco_room` varies run to run with the build before SDL too).

## Phase 2: make the game playable start to finish

- [ ] **The game flow.** Research spec first (Owner: Claude, the spec): **done**, [gameplay/flow.md](gameplay/flow.md) (the campaign, the scripts and missions, streaming, saves, death and rebirth; 13 packages in [gameplay/flow/plan.md](gameplay/flow/plan.md), the first seven make M00–M03 playable). Then packages (Owner: Claude, packages 1–3, then 4):
  - level scripts, missions and objectives (they also drive the Safe House's objective lights);
  - rooms streamed in behind doors (doors stage 5; `--all-slots` is only a viewing aid);
  - checkpoints and saves;
  - death and rebirth as a new survivor.
- [ ] **The Prepper pad** (the Wii U GamePad's DRC screens, overlays on PC): scanner, map and minimap, the backpack screen.
- [ ] **The main menu, options, localisation.**
- [ ] **Weather.**
- [ ] **Play it through and fix** until it can be beaten start to finish with no weird bugs.

## Milestone: the faithful game is complete

- [ ] **A `pc` branch on GitHub**, plus a `v1.0-pc` tag: faithful ZOMBI PC, no enhancements. Fixes to reimplementation mistakes found later get copied over to it.

## Phase 3, on main: the definitive version

Only after the milestone. Everything is behind options, and the faithful behaviour stays the default and regression-tested.
- **Profiles:**
  - `pc`: the default, faithful;
  - `wiiu`: Wii U parity (sprint screen effects, damage camera shake, …), traced from dormant DRC code in the PC binaries or the user's Wii U dump in `references/ZombiU`;
  - `enhanced`: opt-in per-bug fixes and quality of life (better lighting, fixed water, the blood puddle, …).
- **Settings:** trace how the main menu's Settings page is built and add our own settings (graphics options PC lacks, the profile, enhancements). Use the game's option list if it's data-driven; otherwise a runtime patch layer or a launcher. Never ship modified game files.
- **The patch layer and mod support.**
- **Achievements:** the Steam version's own, if the exe has them, which would make them faithful.
- **More platforms:** shaders and the host layer.
- **Phone or companion support** for the GamePad screens.

## Open retail checks

Things only the real game can settle, gathered from the specs:
- [melee.md](gameplay/melee.md) §11, item 8: shoving a flat body, a sleeper's hit, how long finisher prompts last.
- [gore.md](gameplay/gore.md) §14: how long the arm blood lasts, no death cry on a headshot (#79), the drool, no pools.
- [motion.md](formats/motion.md) §12: ragdoll timing, the corpse push distance (12.11), the Palace scaffold sleeper (12.12), props.
- [flow/plan.md](gameplay/flow/plan.md) §3: the end and the credits, when the game saves, the death screen, the survivors' order, the dead survivor's zombie, the save files, the Safe House's objective lights, the loading screens, Survival mode.
- [firearms.md](gameplay/firearms.md): no sideways recoil, about 5° of kick, the RELOAD prompt at 3 rounds or fewer.
- [fire.md](formats/fire.md) 7.5: the health bar at level start; the crosshair after an unarmed shove (#50).
- [zombies.md](gameplay/zombies.md) 11.1: losing the player round a corner, smelling round one, the running noise, the crawl spaces, a lost leg, ladders; the looks: the families an area's kit lacks, the same zombies at every launch, the skin tones, the OmegaGuards' two heads.
