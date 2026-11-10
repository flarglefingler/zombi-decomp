# Roadmap

The plan, in order. It's shared by every agent working on this repo (Claude, Codex). Read [CLAUDE.md](../CLAUDE.md), [fidelity.md](fidelity.md) and [conventions.md](conventions.md) first: they're the rules, and this file is the work.

## How to work

- **Verify, don't guess.** Fix only what you've shown differs from the original: the exe (`ZOMBI.exe`), the DLL (`Rabbids.win32.f.dll`) or the data. If ours already matches, leave it, even if it feels off in play. If something can't be settled from code or data, change nothing: write it up as a retail check (what to do in the real game, and what to look for) in the spec's retail-check section. The user owns the game and checks.
- **A verification pass reports a checklist.** Each item is *faithful* (with the evidence: addresses, data, measurements), *fixed* (what was wrong), or *needs retail* (what to look for). Verify the whole system, not just the reported symptom.
- **Trace, cite, mark.** Cite the address at the code that mirrors it. Anything inferred is `[I]` and gets a Temporary entry in [deviations.md](deviations.md). Original bugs are reproduced and listed in [known-bugs.md](known-bugs.md).
- **Numbering.** Deviation (`T…`) and known-bug (`#…`) numbers collide between parallel branches. Take the next free number after main's highest *at merge time*, and fix every reference.
- **Branches.** Work on your own branch or worktree, merge `main` into it often, and keep edits to files another agent owns small. Claim a task below (put your name in its Owner field and commit that) before starting, so two agents don't take the same one.
- **Check before merging, sized to the change.** `tools/regress.sh` compares against baselines stored from main's build before your change; every difference must be explained, and new behaviour gets new cases. Run what the change can affect, following the task's regression limits:
  - docs only: nothing;
  - tools, the console, the host layer without rendering: build, plus `--only <name>` for the cases that use it;
  - gameplay and game code (zombies, weapons, the player): `--texts`, the headless checks;
  - renderer, shaders, anything visual: `--renders`, plus `--texts` if gameplay is touched too;
  - engine-wide changes (the object pass, the physics core, animation, the archive reader, anything both sides use): the full suite.

  `-j N` runs N cases at a time (default 4). Only the cases that ran are compared, and a case that didn't finish is a failure.
- **Don't rebuild `engine/build` while a viewer runs from it** (`pgrep -f engine/build/ZOMBI.app/Contents/MacOS/ZOMBI`). The user often has one open. Build into another directory (`engine/build-check`) and run `ZD_BIN=engine/build-check tools/regress.sh`.
- **References are read-only.** Game files stay in `references/` (git-ignored). The Wii U shader sources (`references/ZombiU/content/assets/shaders`, `.fx` / `.fxh`) and the Just Dance 4 ELF are for names, structure and maths, never copied. The PC shader cache (`Cache/fxlist_PC.fxl`) is the authority for PC shader maths.
- **Layout.** New files go into the matching class or family folder ([engine.md](engine.md), Layout). The game code reaches the engine only through the AI function table and `abi/`.
- **Docs are the spec.** Update them in the same commit. Scratch output and screenshots go outside the repo.
- **Push.** After a merge round, push `main` to the private GitHub remote, first checking that no game files are in the diff.

## Current status

The user reports reaching the **ending cinematic** as of 2026-11-07. Credits still hang, so a complete start-to-finish playthrough is not yet verified. This milestone does not establish complete fidelity. Technical gaps belong in [deviations.md](deviations.md); original bugs in [known-bugs.md](known-bugs.md). Completed implementation histories stay in Git rather than being repeated here.

## Campaign and live verification

- [x] **Front Gates napalm and the vault's vent crawler** (Owner: Claude, 2026-11-10): `Exec_SendPaf` (M15's `SEQ_OnFire` lights the yard's zombies; M04-05's helicopter fire), `Test_EnterDoorPicking` (the bunker vault's lockpick spawns the vent crawler) and `Test_LockPickUnlockLevel` (never true in the DLL) are registered. `front_gates_fire` and `vault_vent_crawler` pass; the real-game checks are in [scripts](gameplay/flow/scripts.md) 3.

- [x] **Credits and final-mission presentation** (Owner: Codex, 2026-11-07): native FIRe credits scrolling/styles, completion/confirm and M17 handoff; Bunker RQ disappearance VFX, USB scale and download-monitor states. `credits_campaign`, `object_scale` and `bunker_final_presentation` pass. User handles visual retail comparison.

- [x] **Former survivor corpse retirement** (Owner: Codex, claimed 2026-11-07): restored the DLL's loot-open/close and damage retirement callbacks. `survivor_corpse_retirement` reproduces the old duplication and checks real looting, area return, bed save/continue, untouched bodies and damage. John Doe persistence and adjacent ragdoll checks remain identical.

- [ ] **Crossbow headshot attachments** (Owner: Codex, claimed 2026-11-07): corrected the DLL's local-X-axis insertion and neck-origin branch; headshot retention, loot count and settled placement pass targeted checks. The intermittent absent-bolt report remains a live comparison; the checked corpse keeps its bolt.

- [x] **Letters and world interaction fixes** (Owner: Codex, claimed 2026-11-06): acquired-page counts, collection objectives, doctor delivery and save/continue (`dee_letters`); retained bolt removal on loot and hanging-rope decapitation cleanup (`corpse_attachments`); authored Palace fire damage (`palace_fire`); third-person torch apply-off propagation (`torch_handoff`). Existing crossbow retention was reproduced; the intermittent missing-bolt report was not. Targeted checks only (`-j 2`).

- [ ] **Hanged corpse loot stall (M02 supermarket)** (Owner: Claude, 2026-11-10): the live report (cut the hanged zombie down, looted at once, stayed in behaviour `0x34` with no screen) is **not reproduced**: the cut, the scare (`0x51`), walking in, mashing E, aiming, the scanner and the idle fidgets all open and close the screen (`hanged_loot`). Traced and measured in [loot](gameplay/loot.md) (the supermarket's hanged corpse); the report needs the retail checks listed there (the HUD line, the weapon, the pad's state).
- [ ] **Circus live reports** (Owner: Claude, claimed 2026-11-09): from the 2026-11-07 playthrough: first-person arms keep the confiscated weapon's animation in the cage; the arena pistol draws over the arms; cage movers return to their start after rising; the drop-room zombies (armoured, screamer/explosive) circle instead of dropping; arena lights and flares blind; the final-button camera and cinematic bars are missing; a circus crew death line doesn't play over another. Drop rooms: after a death in the arena the links' sequencer stayed off (the AI modifier's apply flag wasn't restored at `WOR_Reinit`); fixed, `circus_drop_rooms` ([campaign](gameplay/flow/campaign.md) 6). Retest live after a death in the arena.
- [ ] **Ambient animals: crows and rats** (Owner: Claude, 2026-11-10): traced as cinematic props driven by `ActivatorEvent` tracks ([gameplay/ambient_animals.md](gameplay/ambient_animals.md)); the idle at load (the action kit init's action 0), the `0x10000` sound-signal consumer (rats' and crows' sounds), the shot crow's death actions, SLib's signal tracks and `Test_SoundSignal` (the animals managers) are implemented and checked (`fauna_ambient`). Open: compare a perched crow, a shot crow and the double flap sounds in retail (the page's last section).
- [ ] **Circus progression and scanner/cinematic handoff** (Owner: Claude, taken over from Codex 2026-11-09): confiscation/recovery, arena/church rebirth (including prior-zombie clearing), Nightmare death/title/Survival routing and authored blink/DOF/radial blur are implemented and checked. Waves, bus gate and Boris's gate line pass `circus_campaign`; the live stall still needs retesting. John Doe stays absent through the M02 round-trip/continue fixture; its intermittent live report remains open. Nursery BOUH search/scan branches and first-person action 353 are checked; compare scanner UI in PC retail. The church's stale teleport is disabled (retired #205). The fatal-fall fallback is ported; no matching zombie kill plane was found in the audited paths. Corpse-channel retention survives the full cleanup/material audit; default cleanup is divergence #12 with a PC toggle, and visible retail parity stays open (#216). Remaining render limits include remanence and T165/T170. Use isolated saves/configuration and targeted checks only (`-j 2`).
- [x] **Live reports 2026-11-07: Survival label, untried doors, grab damage** (Owner: Claude, 2026-11-10): `0x101BFB60(1)` zeroes the state's health (the slot reads "You are dead", not "Game completed"; `survival_death_slot`); every lock type is updated and enabled, so card-lock and hack doors offer their prompt and show "Keycard Required" / "Scan for remote hack." with the rattle (`door_tries`); the zombies' hub asks `0x100DCF70` before any attack, so no second zombie punches in a grab (`grab_exclusive`). Retail checks: [death](gameplay/flow/death.md), [doors](gpe/doors.md), [zombies](gameplay/zombies.md) 11.1.
- [ ] **Play through the remaining campaign** (Owner: Codex): credits and the M17 handoff are implemented and headless-checked; the two M17 ending cinematics now run `Exec_SaveAndGoToMainMenu` (profile marked finished, main menu, slot "Game completed": `ending_campaign`) and the credits' labels no longer pop (FIRe's tweens run after the player's step); the first-time Prepper lines on items are implemented ([dialogues](gameplay/flow/dialogues.md) 9); verify the complete ending route live (the M17 helicopter's timing and the credits' keys are retail checks, [campaign](gameplay/flow/campaign.md) 4; an M17 level change stops headless fixtures in `Entity::spawnCallback`). The user confirms the ending trigger matches retail. M14 inventory stripping is implemented; first-pickup Prepper lines (T89) remain open. See [campaign](gameplay/flow/campaign.md).
- [ ] **Nursery and Church follow-ups** (Owner: Codex): shelf activation, medicine approach, quest-item removal and BOUH camera/HUD are implemented. Reproduce the scanner FPS drop and any horde wave that stays inactive after its authored handoff; compare environmental audio in retail. Existing saves can retain previously delivered books. See [inventory](gameplay/inventory.md), [zombie types](gameplay/zombie_types.md) and [sound](formats/sound.md).
- [ ] **Tower and Sondra retail checks** (Owner: Codex): dock climb, Decipher upgrade, walls, greeting, sniper encounter, laser and route have targeted checks. Compare reported wall-edge rise/fall and verify M17 extraction. See [scripts](gameplay/flow/scripts.md).
- [ ] **Live encounter/input checks** (Owner: Codex): compare Palace paired-grab spacing, intermittent mouse lock and corpse-loot alignment. Lift movement/sounds, container scare and lab drawer are implemented. See [scripts](gameplay/flow/scripts.md) and [loot](gameplay/loot.md).
- [ ] **Water surface rendering** (Owner: Codex): the PC normal/refraction/flashlight equations and environment multiplier have been checked; reproduce the remaining flicker and view-angle discontinuity. See [water](gameplay/water.md).
- [ ] **Virucide glow clearing on dead/cadaver zombies (deviation #12)** (Owner: Claude, 2026-11-10): the DLL's scanner close clears the green channels only on the live zombies; the default clears dead ones and cadavers too, because the user has never seen the stale glow in retail. A trace of the layers' draw, the object lifecycle, the zombies' own updates and the close paths found nothing that hides it (#12, [scanner](gameplay/scanner.md) 4.1); no behaviour changed. Left: a retail check (auto-injector empty so carriers are common; scan a dead carrier and a cadaver, close, look at them in light) to settle whether retail shows it. If it does, retire #12 and keep the DLL's omission (#216) as the original's behaviour; if it doesn't, the mechanism that hides it is still to be found. `virucide_extraction` covers dead and cadaver carriers in both modes.
- [ ] **Wet arms below the Front Gates manhole** (Owner: Codex): not reproduced at tested tunnel positions; needs an exact live position. See [weather](gameplay/weather.md).
- [ ] **Minimap presentation** (Owner: Codex): projection, clipping and radio jammers are implemented; compare fast-turn icon timing, brightness and PC composition in retail. See [minimap](gameplay/minimap.md).
- [ ] **Music and sound triggers** (Owner: Codex): verify continuous-route timing, shutter-slide sounds and remaining kit methods. Room sends/presets and the filter propagation opt-in are implemented; other limits remain T66. See [sound](formats/sound.md). Audited 2026-11-10 (sound open-traces batches B4 / B5): SLib's play modes 2, 3, 5 and 6, the world pause's fade and the reset, the weapons' door shots and area variants, the kit trigger methods (every method the shipped kits name is registered) are done; not done: the bind progressions of types 0, 2, 5, 6, 7 and the layer update's extras, the slot-1 echo effect (type 0), the segment navlinks. See [sound](formats/sound.md) (Open retail checks, Not exact yet) and deviations T302 / T303.
- [ ] **Player/HUD retail comparison** (Owner: Codex): interaction landing sounds, gauges, battery, ammunition, prompts and input behavior. See [player](player.md) and [FIRe](formats/fire.md).
- [ ] **The pad in the game** (Owner: Codex): movement, look, combat, interactions, glyphs and rumble run; remaining look-assist branches/callers are T64. See [player](player.md).
- [ ] **Zombie brain verification**: compare remaining attack, traversal and manager paths against retail; [zombies](gameplay/zombies.md).

## Engine and front end

- [ ] **MOTION package 7: queries on the library** (Owner: Claude): rays, sphere/capsule sweeps and explosion sphere overlaps are implemented. Remaining shape-pair coverage and query limits are recorded in [motion](formats/motion.md), T201 and T203.
- [x] **Water gameplay** (Owner: Claude, claimed 2026-10-15; reserved deviations T235–T244, known bugs #189–#193): floating zones, player/zombie water responses and throwable extinguishing are implemented. Remaining surface-rendering checks are separate above. See [water](gameplay/water.md).
- [ ] **Game flow** (Owner: Claude, the spec): the [flow spec](gameplay/flow.md) and [package index](gameplay/flow/plan.md) cover implemented mission, streaming, save and rebirth systems; campaign verification remains open.
- [ ] **Main menu, options and localisation** (Owner: Codex): boot, menu/settings, pause, input and persistence run. Uplay Rewards and remaining presentation checks are open; [front end](gameplay/flow/front_end.md).
- [ ] **Bink/EVE completion checks** (Owner: Codex): decoding, startup/intro/rebirth/loading/monitor playback and skip/hold paths are implemented. Verify remaining cinematic consumers and ending routes; [video](formats/video.md).
- [ ] **SCR/STR completion checks** (Owner: Codex): shipped scripts, EFF lines and 2D glyphs run. Remaining 3D/wrap/viewport paths and end-to-end mission checks are T107–T109; [scripts](gameplay/flow/scripts.md).
- [ ] **Regression fixtures**: revisit `zombie_fight` if its critical draw prevents the intended capture; verify repeated first-second blood-mouth starts in `pistol_critical`, and add a dedicated three-cadaver capture showing the cheap/full-body split.
- [ ] **Developer cheats**: `god` and `notarget` still need a gamecode tools-export hook.

## Implemented milestones

These systems run; individual limits and retail checks remain in their specs.

- [x] **One ZOMBI application** (Owner: Claude): native SDL3/Metal window, headless mode, console/overlays and separate inspection tools; [engine](engine.md).
- [x] **Rendering and animation**: PC pass/material reconstruction, skinned runtime parts, cinematics, particles and decals; [shader audit](formats/shader-audit.md), [animation](formats/animation.md).
- [x] **Survivors, death and rebirth** (Owner: Codex): appearance/voice, equipment, six-life order and corpse/loot records; [death](gameplay/flow/death.md).
- [x] **Saves and world persistence** (Owner: Codex): registered records and dependencies, C4 walls, mounted guns and CCTV across death/return/continue; T86 retired. Native service limits are T276; [saves](gameplay/flow/saves.md).
- [x] **Inventory, doors and tools**: backpack, wheel, pickups/loot, hammer, lockpicks/keypads, scanner hacks and mounted weapons; [inventory](gameplay/inventory.md), [doors](gpe/doors.md).
- [x] **Throwables, mines, fire and explosives** (Owner: Codex): held/projectile behavior, water tests, shared explosion response, burning, barrels/tanks and chains; [throwables](gameplay/throwables.md).
- [x] **Corpse/ragdoll lifecycle and zombie types**: decay, cadaver selection, special behaviors, grabs/counters, ladder/fall actions and mover navigation; [zombies](gameplay/zombies.md), [types](gameplay/zombie_types.md).
- [x] **Door/prop attachments and sectors** (Owner: Codex): hierarchy propagation, streamed transforms, sector gates and live debug state; [world](formats/world.md).
- [x] **Weather and area ambience** (Owner: Codex): rain, wetness, splashes, Front Gates thunder and source lifetime across streaming; [weather](gameplay/weather.md), [sound](formats/sound.md).
- [x] **Documentation cleanup** (Owner: Codex, 2026-11-06): stale status and redundant implementation logs removed; README refreshed and merged work branches retired.

## After the faithful game is complete

- [ ] Publish a faithful `pc` branch and `v1.0-pc` tag after the game can be completed and verified.
- Keep faithful behavior the default. Optional Wii U parity, per-bug fixes, mod support, co-op, achievements, performance work, additional platforms and companion support are planned separately in [after-finishing](after-finishing/README.md).

## Retail checks

The actionable comparisons live with each system: [player](player.md), [melee](gameplay/melee.md), [firearms](gameplay/firearms.md), [zombies](gameplay/zombies.md), [gore](gameplay/gore.md), [motion](formats/motion.md) and [flow](gameplay/flow/plan.md). A targeted replay proves only the route it exercises; don't close a later live report merely because the implementation is present.
