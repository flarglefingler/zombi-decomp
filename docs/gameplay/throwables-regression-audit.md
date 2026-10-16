# Throwables / flare full-regression audit

[V] Codex, 2026-10-15. Baseline: reverted main `94e0469b`. Reintroduced code: `d8726359` and `763e7f19`, restored on that main by `bb4fad56`. This audits those two pieces; it does not certify grenade/fire damage or the remaining T200 work.

## Method and result

The unchanged full `tools/regress.sh` was run against a separately built `94e0469b` baseline, then against the restored branch. The lead's **147 differing cases** reproduce: **23 renders and 124 text checks**, plus **11 new cases** (six renders, five texts). The inputs, comparison tolerance and baselines were not changed to conceal these differences. All runs use scratch `ZD_SAVE_DIR` and `ZD_CONFIG_DIR`; captures and raw diagnostic logs remain outside version control.

Temporary diagnostic builds isolated the MOTION apply callback, GFX light-kit sound calls, light placement, light clock reset and shoot-signal handling. Those switches and diagnostic logging are absent from the submitted code.

- Disabling only `Modifier::zd_ApplyChanged` restores **19 of the 23 differing renders pixel-for-pixel** and **80 of the 124 differing texts byte-for-byte**.
- Of the remaining 44 texts, disabling light-kit sound calls as well restores 43. The remaining `inventory_keys` event is the disposable class/template lookup described below.
- Restoring only the old explosion-light placement, with the callback disabled, restores `zombie_explosive` pixel-for-pixel.
- Removing only the light-clock reset makes the tested left cursor capture pass (maximum channel delta 2). Restoring the old complete light math restores all three cursor captures pixel-for-pixel; a fresh baseline rerun of all three is also pixel-identical.
- Disabling the added shoot-signal check does **not** restore the four representative combat logs (`zombie_shove`, ragdoll, grab and bat-input probes). Disabling the apply callback does. The full text isolation covers firearms as well as melee.

Final clean full-suite result: **all 490 cases completed (163 renders, 327 texts)**; **332 existing cases match**, **147 existing cases differ**, **11 cases are new**. The include-boundary check also passes. The final difference list is identical to the first restored-build run. All 147 differing names and all 11 new names are enumerated below. This is an explained-differences result, not an identical regression pass.

Commands, from the branch worktree (all builds use the same game data):

```sh
ZD_SAVE_DIR=/tmp/fire-final-save ZD_CONFIG_DIR=/tmp/fire-final-config ZD_BIN=engine/build-audit tools/regress.sh
```

The separately built reverted-main baseline is `engine/build-fire`; final output is `out/regress/new`, compared against `out/regress/base`. The full run log is `/tmp/fire-audit-final-full.log`. Diagnostic counterfactuals live under `out/regress/noapply` and `out/regress/noapplynosound-text`; they are not submitted build options.

## Evidence and causes

### M — body lifetime, wake and query membership

[V] The callback is required by the original. `0x7503F0` gates sector-driven changes on owner control `0x400`, and suppresses object-driven changes for owner flag `0x10000`. `0x632250` supplies the sector-change flag; `0x630A10` supplies the object-change flag. `0x7403F0` changes wrapper flag 2; `0x729D10` enables a body only with flags 2, 1 and `0x800`. The enabled nonstatic sleeper is woken with zero velocities. The library disable path (`0x878BF0` → `0x878440` → `0x891220`) removes the broadphase proxy, island and contact participation. The solver was not modified.

The old code left unused puppet bodies in queries. `SetupPuppets` (`0x100E47B0`) disables the old main and unused puppet through vt+`0x84(0,0)`; `HumanPuppet` control (`0x10071BF0`) reaches `OBJ_ControlApplySet`. That must reach MOTION as well as rendering.

**Combat:** in the Safe House attack-clearance sphere cast (radius 0.2, `0x100B3160`), the old build hits the inactive `Player_Fixed_Part_third.obj` body 0 at the spawn `(3.990,3.300,55.499)`, distance **0.46439**. With the callback the same cast has **zero hits**. The decision code ignores the current player's kinds 1/2, not an inactive cached puppet, and accepts a single obstruction only when it belongs to a BunnyPuppet. The stale body therefore blocked the attack. Its removal permits brain state **0x1A / behaviour 0x4D** (punch preparation), followed by the existing attack/grab path. It is not initially a near-grab transition.

Consequences: old timed bat/shot/finish fixtures meet a different zombie pose; the `subway_grab` fixture now reaches a grab. **The zombie is still killed in `zombie_ragdoll_mid`/`_rest`.** Their `--zpaf 0x100032,400,6,6,9,1,1` injects **400 damage at 9 seconds**, processed at frame **541**. Before that the player has entered the grab, with HP 80. The hit aborts the grab in phase 5 with `bites=1`, `bitten=0`, `lethal=1`. Its exit calls the pending bite and sets player HP to 0; the zombie also reaches HP 0. The old build's blocked attack left the player alive.

[V] The DLL does this explicitly: `0x100A1E80` calls `0x100A3440` when grab bytes `+0x1B` (bite enabled) and `+0x18` (not yet bitten) require it, **before** checking the aborted argument. `0x100A3440` sets player health to zero when `+0x1C` is lethal and posts kill `0x1008001`. It does not cancel that bite when the zombie is hit. The diagnostic logs the abort and lethal call, so the new death screen is not evidence that damage or the zombie's death stopped working.

These two unchanged inputs now capture the player's death screen and no longer exercise their named ragdoll render coverage. They need separate, earlier-kill capture inputs if that coverage is to be restored; their existing baselines were not replaced here. `zombie_kill` separately records 400 damage, zombie HP 0 and player HP 100. Retail gameplay timing remains subject to the existing AI/physics deviations; this audit establishes the original's body-removal, attack-query and pending-bite semantics, not bit-identical retail fights.

**Backpack camera:** `0x101936C0` casts each candidate camera ray before choosing among clear views. In `survivor_body_spawn`, old candidate rays hit that same stale third-person body at **0.06995** and **0.41830** metres. After the callback, the first is clear and the second reaches the actual loading door at **2.52746** metres. The selected camera therefore changes. This is not a head/outfit/material change. The subsequent 0.1 m camera sweeps (`0x101945F0`) were also checked; the relevant change originates in the candidate rays.

**Props/corpses:** sector removal and reactivation now change which bodies simulate, while the callback wakes active sleepers. Contacts, support positions, hanged-body motion, carcass swing and subsequent ragdoll poses consequently differ. The per-case callback-off reruns reproduce the old outputs. This does not erase the pre-existing MOTION gaps (including T60).

### A — activation timestamp and body sounds

[V] `0x7503F0` writes the current frame to the entity's `+0x158` when applied. `0x72FCF0` waits **20 frames** from that timestamp before contact sound playback. At physics frame 34, two placed dead bodies previously had timestamps **12/13**; now both have **30**. At frame 35, two more previously had **14/15**, now **30**. Their old frame-2/3 BodyFall/BodySlide events therefore disappear: they are inside the original's post-activation quiet period. No sound-name suppression was added. Later sector-inactive bodies also stop contributing contacts. Different sound events advance the existing sound-selection RNG differently, changing later randomized clips/levels. This does not claim the host RNG is the PC's exact random stream.

### S — restored light sound kits

[V] `0x1013CCE0` plays kit item 0 at start. `0x1013C960` keeps multiplier parameter `0x6E`, starts its list when needed, and plays item 1 at the zero-to-nonzero transition. Existing electric-cable objects consequently add `Amb_Sfx_ElectricCable_Buzz_Lp_01` and `Amb_Sfx_ElectricCable_Spark_Rd_01` events. This changes voice counts and subsequent randomized clip/level choices. Disabling only these calls together with M restores the 43 remaining audio-related text differences. Interaction progression and weapon state in these cases are not changed by the light sound calls.

### L — explosion flash placement

[V] `Effect_Explosion::state8Enter` (`0x1003E4C0`) supplies the direction; `0x1013CCE0` places a copied light at **effect position − direction × length(offset)**. The `zombie_explosive` capture uses template `5AD044FB`, effect `(-205.92467,-104.91268,-20.58502)`, direction `(0,0,-1)`, offset `(0,0,1.2)`. Correct z is **−19.38502**. The former component-wise subtraction put it at **−21.78502**, below the floor, explaining the large environment-lighting difference. Reverting just this placement restores the old render exactly.

### C — menu light restart clocks

[V] `0x1013CCE0` clears all four curve clocks (`+0x19C..+0x1A8`) on start. The menu's lights start again with their multiplier clocks at **0.016666668**; the old implementation retained that tick. Resetting it changes their lighting by a small amount across the three cursor captures. The cursor code is unchanged. Removing only the clock reset restores the tested capture within tolerance (maximum channel delta 2); restoring the old start method gives exact pixels. The complete old-math diagnostic gives exact pixels for all three. The original explicitly resets these clocks, so the reset is retained.

### W — inventory template classification

[V] The one `inventory_keys` event changes its final layout arguments **11,33 → 4,77** for the flashlight description. `PlayerInventory.reflx` (`6D0025CE`) maps both item **502 and 503** to **`5AD03F4D`, `PFB_Pick_WeaponSecondary_Flare.obj`**. Its pickup reflection `5AD03F7A` references `5AD04475`, `WPN_FlareHand_Entity`, a `Weapon_Entity_Disposable`. This is the shipped data's shared template, not a change to flashlight inventory contents. `0x101FA990` follows `0x1024A530 → 0x100D9000 → 0x10169600 → 0x100D9140`; the last searches for the weapon base class. A found weapon uses **4,0x4D**, otherwise **0xB,0x21**, passed by `0x101F5F60`. Recognizing the previously omitted disposable subclass therefore changes this event correctly.

## Weapon-path check

[V] The shared shoot update's added wait follows `0x1025E900 → 0x1025BE60 → 0x100F5080` (signal list 1011, id 0); it runs only while the shot is pending. The replacement branches in `0x1025E900` / `0x1025E690`, hidden-puppet branch in `0x100502C0`, and no-reserve controller fallback `0x100F3839 → 0x100EC270` are restricted to the original disposable type lists. Ordinary bat and firearm paths do not enter those replacement/visibility branches. Their full-suite differences disappear when the body callback and light audio changes are isolated, with the weapon changes still enabled. The sole remaining inventory event is the verified subclass lookup W above.

## Corrections made during this audit

- [V] Corrected the MOTION callback comment: its second flag distinguishes sector-driven propagation; direct modifier control uses the clear-flag path too.
- [V] `GFX_LightAnim` now duplicates/enables the light before setting its position, in `0x1013CCE0` order, instead of using `OBJ_DuplicatePosSet`.
- [V] Corrected `0x1013C960`'s `0x10039E60` call to select the helper's tracked list (`param_4=0`, `+0x20`), rather than its own list (`param_4=1`, `+0xC`). The explicit multiplier sound list is still updated separately.

## Every differing existing case

Each row belongs to the unchanged full-suite comparison. **M/A** means the body callback causes state/contact differences and/or activation sound timing; **S**, **L**, **C**, **W** refer to the independently traced causes above. For text cases, an M/A-only row becomes byte-identical with the callback disabled; an S row becomes byte-identical when its sound calls are disabled as well (except W, whose precise event is explained above). Render rows labelled M become pixel-identical with the callback disabled. The table reports differences, not an all-identical pass.

### Renders

| Case | Pixels above tolerance / maximum channel delta | Explanation |
|---|---:|---|
| `bat_blood_on_cam` | 277,442 / 239 | M: attack clearance changes the zombie pose at the timed bat strike and ensuing camera blood. |
| `bat_blood_on_cam_move` | 283,977 / 149 | M: same timed strike, followed by backwards movement; blood/target pose differ. |
| `bat_blood_on_cam_turn` | 414,172 / 170 | M: same timed strike, followed by camera rotation; blood/target pose differ. |
| `freezer_carcass_swing` | 32,809 / 56 | M: reactivated hanging carcass bodies change swing and shadows. |
| `freezer_light_flicker` | 34,418 / 87 | M: carcass pose/shadow changes in the flickering-light view; callback-off restores it exactly. |
| `safehouse_card_door_half` | 590 / 194 | M: physical objects in the half-open door view shift; door attachment logic is unchanged. |
| `safehouse_collision_dynamic` | 76,809 / 249 | M: the debug drawing exposes changed active body transforms/contact state. |
| `subway_domino` | 270,684 / 155 | M: changed attack/impact timing changes the resulting bodies and poses. |
| `subway_grab` | 892,951 / 230 | M: stale capsule no longer blocks attack clearance; this idle fixture reaches a grab. |
| `subway_hanged_rope` | 5,191 / 25 | M: hanged ragdoll wake/simulation changes its rope/body pose. |
| `subway_zombie_putrefaction` | 404,593 / 175 | M: changed corpse transforms affect the putrefaction capture. |
| `survivor_body_far` | 302,266 / 216 | M: nearby zombie pose changes in the foreground; the player and backpack camera retain the same view. |
| `survivor_body_spawn` | 915,280 / 239 | M: stale capsule no longer blocks candidate backpack cameras; a different view is selected. |
| `ui_cursor_centre` | 3,483 / 32 | C: restarted menu-light clocks; cursor unchanged. |
| `ui_cursor_left` | 3,488 / 32 | C: restarted menu-light clocks; cursor unchanged. |
| `ui_cursor_right` | 3,481 / 32 | C: restarted menu-light clocks; cursor unchanged. |
| `zombie_explosive` | 842,596 / 191 | L: flash is above the explosion instead of below the floor. |
| `zombie_finish_blow` | 707,480 / 248 | M: the zombie reaches a different attack/ragdoll state before the timed finishing input. |
| `zombie_half_head` | 274,196 / 247 | M: attack/impact pose changes the resulting severed-head view. |
| `zombie_head_off` | 84,899 / 172 | M: attack/impact pose changes the resulting head-off view. |
| `zombie_in_splatter` | 359,666 / 142 | M: attack/impact timing changes the corpse and splatter view. |
| `zombie_ragdoll_mid` | 903,919 / 255 | M: the 9 s injected hit kills the zombie and aborts its grab; the pending lethal bite also kills the player (0x100A1E80). |
| `zombie_ragdoll_rest` | 899,453 / 255 | M: same kill/abort-bite sequence as mid; later capture still shows the death screen, not the corpse. |

### Text checks

| Case | Cause | Changed output |
|---|---|---|
| `auto_burst` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `auto_burst_empty` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `bat_prop_knock` | M/A | Body transforms, contacts or sleep/support state, hit records. |
| `crossbow_world` | M/A | Combat state, player movement/camera values. |
| `dialogs_safehouse` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `dialogs_subtitles` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `door_hack_blink` | M/A | Sound events and/or randomized sound levels/clips only. |
| `flow_nightmare_run` | M/A | Zombie pose/action/AI records. |
| `freezer_carcass_walk` | M/A | Body transforms, contacts or sleep/support state. |
| `hanged_man_pose` | M/A | Body transforms, contacts or sleep/support state, zombie pose/action/AI records. |
| `horde_m03` | M/A | Hit records. |
| `hunter_reload_both` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `hunter_reload_one` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `inventory_keys` | W | Flashlight description layout arguments 11,33 → 4,77; item contents unchanged. |
| `loot_body_punched` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, combat state, active sound counts, player movement/camera values. |
| `melee_miss` | M/A | Hit records, effect positions/timing. |
| `melee_zombie` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, effect positions/timing, combat state, player movement/camera values. |
| `missions_nightmare` | M/A | HUD events, player movement/camera values. |
| `motion_ragdoll_zcmd` | M/A | Sound events and/or randomized sound levels/clips only. |
| `motion_zombie_bones` | M/A | Body transforms, contacts or sleep/support state. |
| `pistol_critical` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, combat state, player movement/camera values. |
| `pistol_critical_forced` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, combat state, player movement/camera values. |
| `pistol_critical_jammer` | M/A | Zombie pose/action/AI records, hit records, combat state, player movement/camera values. |
| `pistol_empty` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `pistol_headshots` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records; sound events/choices also differ. |
| `pistol_prop_push` | M/A | Body transforms, contacts or sleep/support state. |
| `pistol_reload` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `pistol_reload_auto` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `pistol_shot` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `pistol_zombie` | M/A | Zombie pose/action/AI records, ragdoll activity. |
| `pistol_zoom` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_aim_footsteps` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_barricade` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_barricade_remove` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_bat_swing` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_breath` | M/A + S | Breath clip selection; sound events/choices also differ. |
| `player_commode` | M/A + S | Active sound counts, player movement/camera values; sound events/choices also differ. |
| `player_commode_door` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_commode_locked` | M/A | Active sound counts; sound events/choices also differ. |
| `player_corpse_push` | M/A | Body transforms, contacts or sleep/support state. |
| `player_crouch_armed_sound` | M/A | Active sound counts; sound events/choices also differ. |
| `player_crouch_cycles` | M/A | Active sound counts; sound events/choices also differ. |
| `player_crouch_sound` | M/A | Active sound counts, player movement/camera values; sound events/choices also differ. |
| `player_door` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_door_back` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_door_bar` | M/A | Active sound counts; sound events/choices also differ. |
| `player_door_bash` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_door_field` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_door_locked` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_fall_sound` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_footsteps` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_ladder_unfold` | M/A | Active sound counts; sound events/choices also differ. |
| `player_landing` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_paf` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_shelf_armed_sound` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_shelf_sound` | M/A + S | Active sound counts, player movement/camera values; sound events/choices also differ. |
| `player_shove` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_slide_armed_sound` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_torch` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `player_vault_armed_sound` | M/A + S | Active sound counts; sound events/choices also differ. |
| `player_vault_sound` | M/A + S | Active sound counts, player movement/camera values; sound events/choices also differ. |
| `player_wheel_sound` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `prop_cone_push` | M/A | Body transforms, contacts or sleep/support state; sound events/choices also differ. |
| `prop_drum_push` | M/A + S | Body transforms, contacts or sleep/support state; sound events/choices also differ. |
| `prop_package_push` | M/A | Body transforms, contacts or sleep/support state; sound events/choices also differ. |
| `props_rest` | M/A | Body transforms, contacts or sleep/support state; sound events/choices also differ. |
| `props_support_subway` | M/A | Body transforms, contacts or sleep/support state. |
| `props_support_supermarket` | M/A | Body transforms, contacts or sleep/support state. |
| `rifle_shot_reload` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `scope_remington_look` | M/A | Hit records, combat state, player movement/camera values. |
| `scope_remington_sound` | M/A | Sound events and/or randomized sound levels/clips only. |
| `shotgun_empty` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `shotgun_reload` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `sound_music_anxiety_pause` | M/A | Active sound counts, player movement/camera values. |
| `sound_music_death_rebirth` | M/A | Active sound counts. |
| `sound_propagation_door_closed` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `sound_propagation_door_open` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `strip_curtain_walk` | M/A | Body transforms, contacts or sleep/support state. |
| `ui_pause_dialog_gate` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `ui_pause_sounds` | M/A + S | Sound events and/or randomized sound levels/clips only. |
| `zombie_chase` | M/A | Zombie pose/action/AI records, player movement/camera values. |
| `zombie_chase_breath` | M/A | State/timing output; sound events/choices also differ. |
| `zombie_combo` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_crawl_shin` | M/A | Zombie pose/action/AI records, effect positions/timing, combat state, player movement/camera values. |
| `zombie_cut_shin` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_domino` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, combat state, player movement/camera values; sound events/choices also differ. |
| `zombie_door_bash` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_door_bash_barricaded` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_fight` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, effect positions/timing, combat state, player movement/camera values; sound events/choices also differ. |
| `zombie_finish` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, effect positions/timing, combat state, active sound counts, player movement/camera values; sound events/choices also differ. |
| `zombie_finish_lying` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, combat state, active sound counts, player movement/camera values. |
| `zombie_finish_offer` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, combat state, active sound counts, player movement/camera values. |
| `zombie_finish_offer_getup` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, combat state, player movement/camera values. |
| `zombie_grab` | M/A | Zombie pose/action/AI records, hit records, combat state, player movement/camera values; sound events/choices also differ. |
| `zombie_kill` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_lose` | M/A | State/timing output; sound events/choices also differ. |
| `zombie_lose_corner` | M/A | Zombie pose/action/AI records, player movement/camera values. |
| `zombie_ragdoll_getup` | M/A | Body transforms, contacts or sleep/support state, zombie pose/action/AI records, ragdoll activity, hit records, combat state, player movement/camera values. |
| `zombie_ragdoll_kill` | M/A | Body transforms, contacts or sleep/support state, zombie pose/action/AI records, ragdoll activity, hit records, combat state, player movement/camera values; sound events/choices also differ. |
| `zombie_rumble_grab` | M/A | State/timing output. |
| `zombie_rumble_near` | M/A | Zombie pose/action/AI records, player movement/camera values. |
| `zombie_rumble_smash` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records. |
| `zombie_screamer_bus_filter` | M/A | Zombie pose/action/AI records, hit records; sound events/choices also differ. |
| `zombie_shove` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, player movement/camera values; sound events/choices also differ. |
| `zombie_shove_dead` | M/A | Zombie pose/action/AI records, hit records, combat state, player movement/camera values. |
| `zombie_shove_lying` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, combat state, player movement/camera values. |
| `zombie_smell` | M/A | Zombie pose/action/AI records. |
| `zombie_spawn` | M/A | Zombie pose/action/AI records, player movement/camera values. |
| `zombie_type_armored` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_armored_attack` | M/A | Zombie pose/action/AI records, hit records, combat state, player movement/camera values. |
| `zombie_type_armored_voice` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_evolved` | M/A | Zombie pose/action/AI records, hit records, combat state, player movement/camera values. |
| `zombie_type_explosive` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_explosive_chain` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_explosive_corpse` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_explosive_head` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_jammer` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_jammer_death` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_screamer` | M/A | Zombie pose/action/AI records, hit records, effect positions/timing, combat state, player movement/camera values; sound events/choices also differ. |
| `zombie_type_spitter` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_stuck` | M/A | Sound events and/or randomized sound levels/clips only. |
| `zombie_type_super` | M/A | Zombie pose/action/AI records, ragdoll activity, hit records, effect positions/timing, combat state, player movement/camera values. |
| `zombie_vault` | M/A | Zombie pose/action/AI records, player movement/camera values. |
| `zombie_voices` | M/A | Zombie pose/action/AI records, player movement/camera values; sound events/choices also differ. |

## New cases (no pre-change baseline)

| Case | Kind | Coverage |
|---|---|---|
| `throwable_grenade_hand` | Render | Registered disposable and grenade hand puppet. |
| `throwable_molotov_hand` | Render | Molotov hand puppet and its wick effect. |
| `throwable_flare_hand` | Render | Flare hand puppet. |
| `throwable_grenade_release` | Render | Signal-timed grenade release. |
| `flare_burning` | Render | Rested flare, light and smoke at 6 s. |
| `flare_expired` | Render | Extinguished flare light/smoke at 25 s. |
| `throwable_grenade_repeat` | Text | Two throws, flight, contacts, replacement and return to bat. |
| `throwable_molotov_flight` | Text | Flight past the inactive owner capsule and floor impact. |
| `throwable_flare_quickslot` | Text | Quick-slot assignment/equip/throw/replacement. |
| `flare_lifetime` | Text | Release, rest, ignition, 14 s effect and eventual cleanup. |
| `flare_attraction` | Text | Existing perception follows the flare stimulus and resumes player targeting. |

For data values, addresses and remaining limitations see [throwables.md](throwables.md). No main merge or main push is performed by this branch.

## Checklist / limits

- **Faithful, retained:** apply gating, wake and activation stamps (`0x7503F0` / `0x7403F0`); stale-body removal and query consequences; grab exit's pending bite (`0x100A1E80`); light position, clocks and sound calls; disposable type branches and inventory classification. Evidence and case isolation are above.
- **Fixed:** the light's duplicate/enable/place order and helper sound-list argument. The clean full suite includes both corrections.
- **Coverage loss, reported:** `zombie_ragdoll_mid` and `zombie_ragdoll_rest` now capture the death screen. The headless trace confirms the zombie dies, but these inputs no longer check its rendered corpse. Existing baselines and timed inputs are preserved for review.
- **Needs retail:** from the same Safe House start, let the roaming zombie approach without attacking and compare attack/grab timing; interrupt a committed lethal grab with a hit from another source and check the pending bite. The binary confirms the branches; this pass has no retail capture of those sequences. For flare visuals and controls, the exact live checks remain in [throwables.md](throwables.md). Existing AI/physics deviations are not certified away by this audit.

Integration at the accepted audit (`6ab80413`): this branch contains the revert-of-revert (`bb4fad56`) on `94e0469b`; that restoration is part of its history. Grenade work was not included in that audit; its later commit and full-suite result follow below.

## Accepted-audit follow-up: restore ragdoll captures

The lead accepted the audit and requested new inputs for the two captures. Both retain the same `--play-zpaf` type, 400 damage, weapon type and hit part, but inject at **6 s** instead of 9 s. The headless trace processes the kill at frame **361**: zombie HP 0, ragdoll commands `0x32` and `0x33`, player HP 80 and alive. This precedes the committed grab described above; no gameplay code or bite behavior changed.

- `zombie_ragdoll_mid`: capture at frame **380 (6.333 s)**, showing the headless body falling.
- `zombie_ragdoll_rest`: capture at frame **600 (10 s)**; after the kill, 20 frames of downward mouse input put the corpse fully in view. The corresponding headless run reaches ragdoll flags `0x3F` at frame **547 (9.117 s)** and zero movement; the player remains alive.
- Ran `tools/regress.sh --renders --only zombie_ragdoll` and reran `--only zombie_ragdoll_rest` after framing the resting body, using `engine/build-audit` and scratch save/config directories. Both images were inspected. Expected baseline changes are these two images: **790,551** pixels / max **255** for mid; **831,629** / max **240** for rest against the preserved `94e0469b` baselines. Their inputs and capture times intentionally changed. The 147-case table above remains the historical audit of the old inputs.

## Grenade full-suite follow-up

[V] `ac690d61`, after the accepted audit and ragdoll input commit `2e41d8be`. Ran the entire unfiltered suite with `ZD_BIN=engine/build-audit`, `ZD_SAVE_DIR=/tmp/grenade-full-save` and `ZD_CONFIG_DIR=/tmp/grenade-full-config`. **All 495 cases completed: 164 renders and 331 texts.** Include boundary passes; no outputs are missing. The run log is `/tmp/grenade-full.log`.

The local `base` directory also held focused development baselines for grenade/explosive cases. To make the full comparison unambiguous, all completed outputs were additionally compared against the untouched `out/regress/base-94e0469b` using `tools/regress_compare.py` and the run's `.selected` list. That comparison is `/tmp/grenade-full-vs94.log`: **332 existing cases match, 147 differ, and 16 are new**. Its 147 differing names are exactly those individually enumerated above; no name is added or removed. All text diff excerpts and all render comparison metrics are unchanged from the accepted audit, except for the two intentional ragdoll input changes documented immediately above. The existing-case explanations therefore remain M/A/S/L/C/W from the audit, with those two renders now explained by the earlier kill and changed framing as well.

The sixteen new cases consist of the eleven already listed above and these five additions:

| Case | Kind | Coverage / expected change |
|---|---|---|
| `grenade_damage` | Text | Four-second fuse, player/zombie damage and gore. Against its pre-grenade development baseline, four cardboard contact sound events are added by the prop impulse and two subsequent randomized sound volumes change; damage/gore output is unchanged. |
| `grenade_props` | Text | Office chair excluded by the original `0x110800` overlap mask; identical to its development baseline (365 lines). |
| `grenade_props_impulse` | Text | Eligible package bodies wake and move at detonation; the player hurt path emits a 300 ms simulated-pad pulse. |
| `grenade_blast` | Render | Flash, particles and a dismembered falling zombie at frame 470. The final camera/input replaces a preliminary development view inside geometry; that fixture change accounts for its 913,656-pixel local-baseline difference. |
| `motion_overlap` | Text | Eleven sphere-overlap checks, all passing: primitive boundaries, shape count, result limits, masks and entity exclusion. |

The focused comparison against the accepted implementation also keeps all seven explosive-zombie cases identical (four text checks and three renders), plus grenade hand/release renders and repeated throws. Addresses, measured prop movement and remaining T201 boundaries are in [throwables.md §6](throwables.md#6-grenade-piece-3). No baseline was updated after the full run. This branch is pushed for the lead to merge; main is unchanged by Codex.

## Mines: reinit dependency and full-suite audit

[V] Baseline: **`a34963a2`**, `origin/main` when this work began, built separately in
`/tmp/zombi-mines-base-a34963a2/engine/build`. Its unfiltered baseline run
completed **525 cases: 174 renders and 351 texts**, with scratch saves/config.
The branch merged that main as `f329a26f`; the mine implementation uses its own
`engine/build-audit`. No main checkout or baseline output is edited by the mine
probes. The eight added cases are listed in [throwables.md §7](throwables.md#7-mines).

### Dependency caught by the full check

[V] File mines duplicate themselves in reset (`0x10167BF0`). World reinit deletes
those unowned copies (`0x601BC0`), so the missing EntityManager reset exposed
queued callbacks to deleted entities. The DLL's reset **`0x102A7B30`** frees
requests, clears the entity map and empties its destruction list. Its callback
check `0x102A68F0` checks the function pointer, not whether an owner still lives.
The implementation now mirrors the reset and keeps a stable retained-object
list while reset can append mine copies (`0x601B00` / `0x601E90`).

The first broad check was **rejected**, not accepted as baseline drift: adding
that manager reset alone made doors disappear and broke the bag/wake and outfit
checks. An isolation build with just that reset disabled reproduced the old
`pistol_aimed` image **pixel-for-pixel**. The cause was the paired engine omission
in T130: only destroyed file objects regained their initial apply/render flags.
Other entities stayed off after their old init, relying on the stale requests
that the new reset correctly removed. **`0x632250` restores every retained
object's file control**, before its reset/init. Mirroring that restoration fixes
the missing entities; `door_rebirth`, `rebirth_wake` and its camera render again
match main exactly. The incomplete run is not the final suite reported below.

[V] The complete reset changes the direct-start warmup by one frame in
`flow_session`: event `0xB` at B33 instead of B32; play at **B36 instead of B35**,
with identical subsequent player rows. Fixed-input captures can therefore show
one-frame differences in animation, particles, sound/random selection and later
combat contacts. The host's initial update/reinit scheduling remains T130; this
change does not claim to settle that wider ordering against retail.

The restoration also exposed a **tool-fixture** dependency: startup `--zapply`
and `--play-obj-apply` were runtime switches made before reinit, so their forced
spawners/triggers were correctly switched back off. They now set the initial
control bits in the test's in-memory objects, as `--zplace` already does for
initial transforms. Timed headless `--obj-apply` remains a runtime switch. The
Tower outfit probes complete again; the thunder strike capture returns to an
**exact pixel match**, without any weather/script/rendering change.

### Registration and renderer isolation

[V] Registering `MiniMap_Danger` (`0x101F0CA0`, start `0x101F0BA0`) also lets the
host's `Objects::loadLevel` take in placed objects carrying this class. In the
Safe House these are `DAD035F0`, `DAD035F9` and `DAD03602` (two gas tanks and the
small gas tank). The Front Gates data names `95D00D20` (gas tank), `95D00D2B` and
`95D00F4D` (barrels), and `5F10C6E0` (C4 blocker). The barrels contain PAR modifiers
`95D00D26` / `95D00F48`; they construct particle systems on world entry, even
before emission. Thus the change includes their collision/zone components and
changes the order of runtime particle-system creation. It does **not** implement
their destructible class: that remains the later barrel/tank piece.

Two scratch libraries isolated this from the reset dependency. With the old
host reset and EntityManager reset disabled, 28 of 34 inspected captures exactly
matched the old main baseline. The other six were `safehouse_collision_dynamic`,
`weather_rain_scope`, `weather_wet_survivor`, `zombie_explosive`,
`zombie_explosive_corpse` and `zombie_screamer_cry`. Disabling only the new danger
class registration in that isolation build made **all six pixel-identical** to
main. Repeated captures of unmodified main also matched exactly. These are not
unexplained GPU nondeterminism or changes to weather/explosion shaders.

The collision view gains the loaded objects' shapes. Particle-pattern changes
expose the existing T42 seed limitation: runtime PAR systems use a creation
counter (`Objects::zd_ParticleSeed`, `vfx::Modifier::enterWorld`) instead of the
PC's shared random stream. The registration and component data are verified;
bit-exact retail particle patterns are **not** claimed by this mine patch. T42
remains open, and weather/particle code is unchanged.

The same old-reset isolation reproduces the baseline's timed physics/event rows
for `water_prop_float` and `water_corpse_float` exactly. Their small buoyancy and
settling deltas therefore come from the reset/startup phase, not a water change.

### Test fixture corrections

[V] The reset changes which valid random trader head the fifth survivor selects.
`survivor_look` had accepted only `05D19057/58`; the shipped skin-set 16 also names
head material 15, `C5000890` (`ChCom_M_Head00_Skin_AS_H_AsiatMale_D.mta`). The check
now accepts that human material only with head ID 9 / skin 16. It still requires
human upper/lower materials, matching arms/body tint and bank binding, and the
corpse's matching selected head. No outfit or material-selection code changed.
The previously failing run was rerun after correcting this data-backed assertion.

### Main update before submission

[V] After the first complete comparison against `a34963a2`, origin/main advanced
to **`96f8da71`** (EnemyManager start/reset, `0x10292110`). The branch merged it as
**`b62a7913`**. Both the separate main baseline build and branch were rebuilt and
the unfiltered full suites rerun. The final table below compares those two builds;
the earlier isolation results explain the dependencies, not a substitute baseline.


The later main **`c0dbb1b7`** (character-water and survivor-arms work) was merged
as **`49b48be0`**. The only stash-restore conflict was the regression script's
Python-check dispatch list; both `check_survivor_arms.py` and `check_mines.py`
are retained. At the user's request the new baseline run was stopped to release
machine resources; no additional suite or rebuild was started. Thus the complete
results below belong to the **96f8da71 integration**, not to the final c0dbb1b7
integration. The latter is source-integrated and whitespace/conflict-checked,
but **not rebuilt or runtime-verified** in this submission. No incomplete new
baseline is used. Barrels/gas-tank destruction is excluded from the remaining
Codex scope; molotov/fire follows after the user's break.

### Final result and cause key

[V] **533 cases completed: 176 renders and 357 texts. Against the 525-case baseline, 206 match, 319 differ (55 renders and 264 texts), and 8 are new. No missing outputs or check assertions failed**. The comparison uses the unmodified `96f8da71` baseline,
not a refreshed branch baseline. The full runner returns nonzero for the listed
changes/new cases; that is not an assertion failure. Every existing difference
is enumerated below. Text counts are removed/added lines, including moved rows.
Render counts use the suite's >2-channel-difference metric and 300-pixel tolerance.

- **N — newly registered danger instances:** `MiniMap_Danger` and the mine now
  participate in the existing level loader. Coverage tallies increase; taking
  those objects in also changes registration/initialisation order, including
  diagnostic listing order and NavLink diagnostic token order. The data and
  six-image isolation are above; no navigation/path-finding algorithm changed.
- **R — paired reset:** `0x102A7B30` clears stale EntityManager requests and
  `0x632250` restores retained file controls. Entities respawn through new
  requests; startup completion, order of random draws, chosen zombie outfits,
  initial puppet poses and later fixed-input contacts change. Particle, audio,
  camera and HUD samples downstream change too. This does not change melee,
  firearm, damage, ragdoll or movement algorithms. The trap-specific weapon
  branch is restricted to types 302/303. The host initial-update timing is still
  T130; these deltas are explained consequences, **not a claim that every
  fixed-frame result has been verified against retail**.
- **P — existing particle limits:** the creation-counter seed and runtime
  update phase (T42). New particle instances and different event times produce
  different deterministic patterns. No weather or particle shader edit.
- **J — traced jamming dependency:** `0x100982E0` → `0x102AC2E0` → `0x102AE7A0`.
  Mines read the pending jamming word. The consumer also hides/shows the DRC
  interference element and plays its entry/exit sounds; this adds an initial
  `dps_jam.visible = 0 refused` diagnostic when that movie element is absent.

Large combat/camera differences are not hidden by moving the original inputs.
In particular, `subway_grab` reaches a later lethal-grab state, and the old
`zombie_half_head` image loses its specific half-head outcome because its strike
contact changes. These two fixed-input images have less specific coverage now;
the injected ragdoll/head-severing cases and the full check assertions still run.
The retail attack-timing check from the accepted audit remains applicable.

#### Render differences

| Case | Difference | Cause / observed result |
|---|---|---|
| `bat_blood_on_cam` | 114809 pixels differ by more than 2 (max 245) | R/P: changed strike contacts and blood-particle placement; blood still follows the view. |
| `bat_blood_on_cam_move` | 107995 pixels differ by more than 2 (max 101) | R/P: changed strike and blood pattern after moving; camera-follow path unchanged. |
| `bat_blood_on_cam_turn` | 147353 pixels differ by more than 2 (max 161) | R/P: changed strike and blood pattern after turning; camera-follow path unchanged. |
| `bat_concrete_mark` | 8129 pixels differ by more than 2 (max 104) | R: impact placement/random decal selection after startup reset. |
| `corpse_push_mid` | 149970 pixels differ by more than 2 (max 131) | R: corpse contact/pose at the fixed capture frame. |
| `crossbow_flight` | 7252 pixels differ by more than 2 (max 170) | R: random spread changes the bolt direction; flight remains present. |
| `crossbow_scope_tv` | 34470 pixels differ by more than 2 (max 60) | R: target pose at the fixed scoped capture; scope composition retained. |
| `crossbow_stuck_zombie` | 20977 pixels differ by more than 2 (max 152) | R: target pose and shot contact change the attached bolt position. |
| `flare_burning` | 121097 pixels differ by more than 2 (max 229) | R/P: startup/physics phase and particle creation order change the resting flare plume. |
| `grenade_blast` | 545666 pixels differ by more than 2 (max 221) | R/P: changed enemy selections, blast contacts, corpse pose and particle pattern; blast still runs. |
| `palace_armored_helmet` | 34885 pixels differ by more than 2 (max 35) | R: fixed-frame armored puppet pose after reset. |
| `pistol_aimed` | 6401 pixels differ by more than 2 (max 56) | R: fixed-frame puppet/idle pose; old-reset isolation is pixel-identical to baseline. |
| `pistol_kick` | 9151 pixels differ by more than 2 (max 76) | R: fixed-frame recoil/target pose after reset. |
| `pistol_magazine` | 5931 pixels differ by more than 2 (max 95) | R: fixed-frame reload pose after reset. |
| `pistol_reloading` | 6258 pixels differ by more than 2 (max 144) | R: fixed-frame reload pose after reset. |
| `pistol_slide` | 7103 pixels differ by more than 2 (max 40) | R: fixed-frame slide/hand pose after reset. |
| `pistol_trail` | 9279 pixels differ by more than 2 (max 71) | R/P: shot spread and fixed-frame trail/impact placement. |
| `prop_cone_pushed` | 544 pixels differ by more than 2 (max 13) | R: small fixed-frame contact/settling difference. |
| `remington_scope_tv` | 34539 pixels differ by more than 2 (max 60) | R: target pose at the fixed scoped capture; scope composition retained. |
| `rifle_bolt` | 4546 pixels differ by more than 2 (max 36) | R: fixed-frame bolt/hand and target pose after reset. |
| `safehouse_card_door_half` | 2097 pixels differ by more than 2 (max 240) | R: fixed-frame door attachment/animation phase; attachment remains on the door. |
| `safehouse_collision_dynamic` | 24076 pixels differ by more than 2 (max 245) | N/R: danger-bearing gas tanks enter the gamecode path; their collision overlay and startup poses change. |
| `scanner_virucide_off_tv` | 6377 pixels differ by more than 2 (max 108) | R: target/scan pose at the fixed frame. |
| `scanner_virucide_tv` | 70425 pixels differ by more than 2 (max 152) | R: changed target/scan pose and randomized virucide selection; scanner screen still renders. |
| `subway_domino` | 237331 pixels differ by more than 2 (max 158) | R: changed initial zombies and subsequent hit/fall contacts. |
| `subway_door_bash` | 1393 pixels differ by more than 2 (max 22) | R: fixed-frame door/zombie animation phase. |
| `subway_grab` | 890160 pixels differ by more than 2 (max 231) | R: the unchanged 650-frame wait reaches the lethal bite and corpse view instead of the earlier grab pose; no input retiming hides it. |
| `subway_shove` | 13201 pixels differ by more than 2 (max 148) | R: target pose/contact at the shove capture. |
| `subway_vault` | 48530 pixels differ by more than 2 (max 72) | R: traversal pose at the fixed capture frame. |
| `subway_zombie` | 14583 pixels differ by more than 2 (max 93) | R: changed random outfit and locomotion pose. |
| `subway_zombie_close` | 18396 pixels differ by more than 2 (max 119) | R: changed random outfit and locomotion pose. |
| `subway_zombie_puffs` | 25191 pixels differ by more than 2 (max 42) | R/P: changed puppet pose and footstep particle placement. |
| `subway_zombie_putrefaction` | 216054 pixels differ by more than 2 (max 164) | R/P: changed puppet selection/pose and particle pattern. |
| `survivor_body_far` | 206281 pixels differ by more than 2 (max 226) | R: changed nearby enemy position and inventory-camera pose after the teleport; survivor visual checks pass. |
| `survivor_body_spawn` | 915280 pixels differ by more than 2 (max 239) | R: inventory-camera framing and nearby enemy phase change; body remains present and survivor lifecycle checks pass. |
| `throwable_grenade_release` | 1837 pixels differ by more than 2 (max 14) | R: small fixed-frame release/hand-pose difference; grenade timing branch unchanged. |
| `ui_pause_quit_play` | 4854 pixels differ by more than 2 (max 12) | R: quit-to-menu camera animation phase shifts with the game-entry timing; menu still returns. |
| `video_safehouse_bob` | 35047 pixels differ by more than 2 (max 206) | R: fixed-frame cinematic puppet/scene phase; video path unchanged. |
| `water_corpse_splash` | 48177 pixels differ by more than 2 (max 98) | R/P: body contact/splash phase and particle pattern; water implementation unchanged. |
| `weather_rain_scope` | 42937 pixels differ by more than 2 (max 70) | N/P: new danger-bearing barrel PARs change runtime particle seed order; no-danger isolation exactly matches main. |
| `weather_wet_survivor` | 4766 pixels differ by more than 2 (max 27) | N/P: runtime particle pattern after danger registration; no-danger isolation exactly matches main. |
| `zombie_death_down` | 38700 pixels differ by more than 2 (max 162) | R: changed downed pose after different initial spawn/RNG state. |
| `zombie_death_fall` | 45237 pixels differ by more than 2 (max 173) | R: changed fall pose after different initial spawn/RNG state. |
| `zombie_explosive` | 265922 pixels differ by more than 2 (max 169) | N/P: explosion particle pattern; no-danger isolation exactly matches main. |
| `zombie_explosive_corpse` | 76976 pixels differ by more than 2 (max 176) | N/P: lingering explosion particles; no-danger isolation exactly matches main. |
| `zombie_finish_blow` | 520408 pixels differ by more than 2 (max 151) | R: changed target/finish contact and ensuing camera/body pose. |
| `zombie_half_head` | 125190 pixels differ by more than 2 (max 245) | R: changed melee contact and enemy outcome; this fixed-input image no longer shows the old half-head pose. Other injected dismemberment cases remain. |
| `zombie_head_off` | 118059 pixels differ by more than 2 (max 122) | R/P: changed puppet pose and blood placement; detached-head result remains. |
| `zombie_in_splatter` | 256919 pixels differ by more than 2 (max 140) | R/P: changed puppet pose and particle pattern. |
| `zombie_ladder_mid` | 10698 pixels differ by more than 2 (max 198) | R: fixed-frame climbing pose after startup reset; crossing check remains. |
| `zombie_ragdoll_mid` | 394858 pixels differ by more than 2 (max 218) | R/P: different corpse/particle pose at frame 380; injected kill still captures a ragdoll, not a death screen. |
| `zombie_ragdoll_rest` | 390119 pixels differ by more than 2 (max 122) | R/P: different settled corpse pose/framing at frame 600; player remains alive. |
| `zombie_screamer_cry` | 93768 pixels differ by more than 2 (max 189) | N/P: scream particle pattern; no-danger isolation exactly matches main. |
| `zombie_super` | 13701 pixels differ by more than 2 (max 58) | R: fixed-frame super puppet/idle pose. |
| `zombie_wounds` | 58409 pixels differ by more than 2 (max 172) | R: changed target pose/strike outcome and wound location. |

#### Text differences

| Case | Lines − / + | Cause / observed result |
|---|---:|---|
| `arms_matanim` | −1 / +1 | N: gamecode tally 297→300 |
| `auto_burst` | −23 / +23 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `auto_burst_empty` | −20 / +20 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `bat_concrete_impacts` | −36 / +36 | N; R: gamecode tally 297→300; effect records change with reinit/spawn order |
| `bat_matanim` | −1 / +1 | N: gamecode tally 297→300 |
| `bat_prop_knock` | −4 / +4 | N: gamecode tally 326→328; same warning set reordered |
| `crossbow_world` | −8 / +8 | N; R: gamecode tally 318→321; Spread draw and wall hit/bolt direction change; speed remains 140 m/s. |
| `crossbow_zombie` | −96 / +98 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, weapon/contact records, state/view samples change with reinit/spawn order |
| `dialogs_rebirth_film` | −22 / +22 | N; R: gamecode tally 318→321; flow/sequence events change with reinit/spawn order |
| `dialogs_rebirth_reminder` | −25 / +25 | N; R: gamecode tally 318→321; flow/sequence events, state/view samples change with reinit/spawn order |
| `dialogs_safehouse` | −225 / +223 | N; R: gamecode tally 297→300; flow/sequence events, sound events, state/view samples change with reinit/spawn order |
| `dialogs_subtitles` | −93 / +92 | N; R: gamecode tally 297→300; sound events, flow/sequence events change with reinit/spawn order |
| `door_burst_player` | −162 / +163 | N; R: gamecode tally 318→321; door/interaction records, AI/puppet records, spawn records, weapon/contact records, state/view samples change with reinit/spawn order |
| `door_hack_blink` | −7 / +7 | R: flow/sequence events change with reinit/spawn order |
| `door_push_zombie` | −123 / +125 | N; R: gamecode tally 318→321; door/interaction records, AI/puppet records, spawn records, weapon/contact records change with reinit/spawn order |
| `fade_title_airlock` | −10 / +10 | R: flow/sequence events, state/view samples change with reinit/spawn order |
| `flare_attraction` | −280 / +285 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, weapon/contact records, state/view samples change with reinit/spawn order |
| `flare_lifetime` | −504 / +482 | N; R: gamecode tally 297→300; effect records, sound events, weapon/contact records change with reinit/spawn order |
| `flow_area_nightmare` | −22 / +22 | R: flow/sequence events, state/view samples, sound events change with reinit/spawn order |
| `flow_area_subway` | −14 / +14 | N; R: gamecode tally 318→321; flow/sequence events change with reinit/spawn order |
| `flow_nightmare_run` | −313 / +393 | R: flow/sequence events, spawn records, AI/puppet records, state/view samples, sound events change with reinit/spawn order |
| `flow_seq_safehouse` | −12 / +12 | N; R: gamecode tally 297→300; flow/sequence events change with reinit/spawn order |
| `flow_session` | −10 / +10 | N; R: gamecode tally 297→300; Boot event 0xB and play entry move one frame; subsequent player samples match. |
| `freezer_carcass_walk` | −7 / +7 | N: gamecode tally 244→246; same warning set reordered |
| `front_opening_generator` | −5 / +5 | R: Opening callback and loading-completion frames shift; final generator/flow transitions still complete. |
| `grenade_damage` | −530 / +590 | N; R: gamecode tally 318→321; effect records, spawn records, AI/puppet records, sound events, weapon/contact records, body/physics samples, state/view samples change with reinit/spawn order |
| `grenade_props` | −4 / +4 | N: gamecode tally 326→328; same warning set reordered |
| `grenade_props_impulse` | −942 / +941 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, state/view samples, body/physics samples change with reinit/spawn order |
| `hanged_man_pose` | −1 / +1 | N: gamecode tally 318→321 |
| `horde_m03` | −26 / +26 | N; R: gamecode tally 278→281; flow/sequence events, weapon/contact records, state/view samples change with reinit/spawn order |
| `hunter_reload_aim` | −1 / +1 | N: gamecode tally 297→300 |
| `hunter_reload_both` | −31 / +31 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `hunter_reload_one` | −28 / +28 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `hunter_reload_sprint` | −1 / +1 | N: gamecode tally 297→300 |
| `hunter_shots_reload` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_backpack` | −12 / +12 | N; R: gamecode tally 297→300; flow/sequence events change with reinit/spawn order |
| `inventory_backpack_after_loot` | −11 / +11 | N; R: gamecode tally 297→300; Inventory-camera samples shift with reset/spawn timing. |
| `inventory_backpack_displays` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_carousel` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `inventory_close_button` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_drag` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_drag_loot` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_give` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_keys` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `inventory_loot_log` | −4 / +5 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; HUD events change with reinit/spawn order |
| `inventory_mouse_hold` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_pad_close` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_pickup` | −4 / +5 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; HUD events change with reinit/spawn order |
| `inventory_pickup_floor` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_pickup_full` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `inventory_pickup_subway` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_pickup_upstairs` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_quest_items` | −8 / +8 | N; R: gamecode tally 297→300; flow/sequence events change with reinit/spawn order |
| `inventory_rebirth` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_script_tests` | −10 / +10 | N; R: gamecode tally 297→300; flow/sequence events change with reinit/spawn order |
| `inventory_touch` | −1 / +1 | N: gamecode tally 297→300 |
| `inventory_wheel` | −15 / +16 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; weapon/contact records, HUD events change with reinit/spawn order |
| `inventory_wheel_kept` | −1 / +1 | N: gamecode tally 297→300 |
| `loading_text_airlock` | −24 / +25 | J; R: initial dps_jam hidden call; flow/sequence events, HUD events change with reinit/spawn order |
| `loot_badge_door` | −7 / +7 | N; R: gamecode tally 297→300; door/interaction records change with reinit/spawn order |
| `loot_body_punched` | −1506 / +1487 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples, weapon/contact records change with reinit/spawn order |
| `m01_run` | −30 / +30 | N; R: gamecode tally 297→300; flow/sequence events, state/view samples change with reinit/spawn order |
| `m02_safehouse` | −41 / +41 | N; R: gamecode tally 297→300; door/interaction records, flow/sequence events, AI/puppet records, state/view samples change with reinit/spawn order |
| `m02_supermarket` | −3 / +3 | R: flow/sequence events change with reinit/spawn order |
| `melee_miss` | −47 / +62 | N; R: gamecode tally 318→321; effect records, state/view samples, weapon/contact records change with reinit/spawn order |
| `melee_zombie` | −925 / +1053 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, effect records, state/view samples, weapon/contact records change with reinit/spawn order |
| `missions_complete` | −6 / +6 | N; R: gamecode tally 297→300; flow/sequence events, state/view samples change with reinit/spawn order |
| `missions_generator` | −4 / +4 | N; R: gamecode tally 297→300; flow/sequence events, state/view samples change with reinit/spawn order |
| `missions_nightmare` | −0 / +1 | J: initial dps_jam hidden call |
| `motion_ragdoll_zcmd` | −503 / +513 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, body/physics samples, state/view samples change with reinit/spawn order |
| `motion_zombie_bones` | −416 / +436 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, body/physics samples, state/view samples change with reinit/spawn order |
| `pad_aim_fire` | −7 / +7 | N; R: gamecode tally 318→321; weapon/contact records change with reinit/spawn order |
| `pad_crouch` | −1 / +1 | N: gamecode tally 378→381 |
| `pad_door` | −8 / +9 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; HUD events, door/interaction records change with reinit/spawn order |
| `pad_look` | −1 / +1 | N: gamecode tally 297→300 |
| `pad_move` | −1 / +1 | N: gamecode tally 297→300 |
| `pad_rumble` | −1 / +1 | N: gamecode tally 318→321 |
| `pad_shove` | −1 / +1 | N: gamecode tally 297→300 |
| `pad_sprint` | −1 / +1 | N: gamecode tally 297→300 |
| `physics_rays` | −4 / +6 | N; R: gamecode tally 318→321; state/view samples, sound events change with reinit/spawn order |
| `physics_rays_room` | −1 / +1 | N: gamecode tally 297→300 |
| `pistol_body` | −99 / +94 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, weapon/contact records change with reinit/spawn order |
| `pistol_critical` | −58 / +58 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, weapon/contact records, state/view samples change with reinit/spawn order |
| `pistol_critical_forced` | −59 / +59 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, weapon/contact records, state/view samples change with reinit/spawn order |
| `pistol_empty` | −31 / +31 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `pistol_far` | −43 / +45 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, weapon/contact records change with reinit/spawn order |
| `pistol_headshots` | −140 / +140 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, weapon/contact records change with reinit/spawn order |
| `pistol_prop_push` | −17 / +17 | N; R: gamecode tally 318→321; Spread draw and prop contact/impulse point change. |
| `pistol_recoil` | −1 / +1 | N: gamecode tally 297→300 |
| `pistol_reload` | −24 / +24 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `pistol_reload_auto` | −30 / +30 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `pistol_reload_hud` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `pistol_reload_none` | −1 / +1 | N: gamecode tally 297→300 |
| `pistol_reload_sprint` | −1 / +1 | N: gamecode tally 297→300 |
| `pistol_reload_sprint_late` | −1 / +1 | N: gamecode tally 297→300 |
| `pistol_shot` | −13 / +13 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `pistol_shot_hud` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `pistol_zombie` | −61 / +61 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, weapon/contact records change with reinit/spawn order |
| `pistol_zoom` | −11 / +11 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_aim_footsteps` | −46 / +45 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_aim_walk` | −1 / +1 | N: gamecode tally 297→300 |
| `player_barricade` | −30 / +31 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; state/view samples, sound events change with reinit/spawn order |
| `player_barricade_remove` | −34 / +35 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; state/view samples, sound events change with reinit/spawn order |
| `player_barricade_remove_display` | −1 / +1 | N: gamecode tally 297→300 |
| `player_barricade_remove_pad` | −34 / +34 | N; R: gamecode tally 297→300; state/view samples, sound events change with reinit/spawn order |
| `player_bat_hud` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `player_bat_swing` | −22 / +22 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_battery_hud` | −5 / +6 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; HUD events change with reinit/spawn order |
| `player_breath` | −92 / +92 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_commode` | −48 / +46 | N; R: gamecode tally 297→300; state/view samples, sound events change with reinit/spawn order |
| `player_commode_door` | −55 / +54 | N; R: gamecode tally 297→300; door/interaction records, state/view samples, sound events change with reinit/spawn order |
| `player_commode_locked` | −22 / +22 | N; R: gamecode tally 297→300; door/interaction records, state/view samples, sound events change with reinit/spawn order |
| `player_corpse_push` | −735 / +799 | N; R: gamecode tally 318→321; body/physics samples, state/view samples change with reinit/spawn order |
| `player_counter` | −1 / +1 | N: gamecode tally 297→300 |
| `player_crawl` | −1 / +1 | N: gamecode tally 378→381 |
| `player_crouch_armed_sound` | −1 / +1 | N: gamecode tally 378→381 |
| `player_crouch_cycles` | −1 / +1 | N: gamecode tally 378→381 |
| `player_crouch_sound` | −1 / +1 | N: gamecode tally 378→381 |
| `player_door` | −25 / +25 | N; R: gamecode tally 297→300; door/interaction records, state/view samples, sound events change with reinit/spawn order |
| `player_door_back` | −20 / +19 | N; R: gamecode tally 297→300; door/interaction records, state/view samples, sound events change with reinit/spawn order |
| `player_door_bar` | −56 / +57 | N; R: gamecode tally 318→321; door/interaction records, sound events, state/view samples change with reinit/spawn order |
| `player_door_bash` | −16 / +16 | N; R: gamecode tally 297→300; door/interaction records, state/view samples, sound events change with reinit/spawn order |
| `player_door_field` | −29 / +29 | N; R: gamecode tally 297→300; door/interaction records, sound events change with reinit/spawn order |
| `player_door_hud` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `player_door_locked` | −28 / +27 | N; R: gamecode tally 297→300; door/interaction records, state/view samples, sound events change with reinit/spawn order |
| `player_door_locked_hud` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `player_door_push` | −7 / +7 | N; R: gamecode tally 297→300; door/interaction records change with reinit/spawn order |
| `player_fall_sound` | −5 / +5 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_footsteps` | −40 / +40 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_kneel_return` | −39 / +39 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_ladder` | −4 / +4 | N: gamecode tally 299→301; same warning set reordered |
| `player_ladder_armed` | −4 / +4 | N: gamecode tally 299→301; same warning set reordered |
| `player_ladder_down` | −4 / +4 | N: gamecode tally 299→301; same warning set reordered |
| `player_landing` | −5 / +5 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_paf` | −53 / +53 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_paf_hud` | −4 / +5 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; HUD events change with reinit/spawn order |
| `player_shelf_armed_sound` | −82 / +79 | N; R: gamecode tally 297→300; state/view samples, sound events change with reinit/spawn order |
| `player_shelf_sound` | −48 / +46 | N; R: gamecode tally 297→300; state/view samples, sound events change with reinit/spawn order |
| `player_shove` | −7 / +7 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_shove_hud` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `player_slide` | −1 / +1 | N: gamecode tally 297→300 |
| `player_slide_armed_sound` | −39 / +38 | N; R: gamecode tally 297→300; state/view samples, sound events change with reinit/spawn order |
| `player_sprint` | −1 / +1 | N: gamecode tally 297→300 |
| `player_strafe` | −1 / +1 | N: gamecode tally 297→300 |
| `player_torch` | −23 / +23 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `player_torch_battery` | −1 / +1 | N: gamecode tally 297→300 |
| `player_torch_pause` | −1 / +1 | N: gamecode tally 297→300 |
| `player_torch_third` | −1 / +1 | N: gamecode tally 297→300 |
| `player_turn` | −1 / +1 | N: gamecode tally 297→300 |
| `player_vault` | −1 / +1 | N: gamecode tally 297→300 |
| `player_vault_armed_sound` | −39 / +38 | N; R: gamecode tally 297→300; state/view samples, sound events change with reinit/spawn order |
| `player_vault_sound` | −35 / +34 | N; R: gamecode tally 297→300; state/view samples, sound events change with reinit/spawn order |
| `player_walk` | −1 / +1 | N: gamecode tally 297→300 |
| `player_wheel_sound` | −23 / +23 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `prop_cone_push` | −53 / +71 | N; R: gamecode tally 318→321; sound events, body/physics samples, state/view samples change with reinit/spawn order |
| `prop_drum_push` | −21 / +20 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `prop_package_push` | −34 / +32 | N; R: gamecode tally 318→321; sound events change with reinit/spawn order |
| `props_rest` | −26 / +27 | N; R: gamecode tally 318→321; sound events change with reinit/spawn order |
| `props_support_subway` | −1 / +1 | N: gamecode tally 318→321 |
| `props_support_supermarket` | −4 / +4 | N: gamecode tally 326→328; same warning set reordered |
| `rifle_lee_shots` | −1 / +1 | N: gamecode tally 297→300 |
| `rifle_shot_reload` | −37 / +37 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `rifle_shots` | −1 / +1 | N: gamecode tally 297→300 |
| `scanner_container_hud` | −101 / +102 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; HUD events change with reinit/spawn order |
| `scanner_hack` | −7 / +7 | R: door/interaction records, flow/sequence events change with reinit/spawn order |
| `scanner_lowered_sound` | −25 / +24 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `scanner_pad_turn` | −1 / +1 | N: gamecode tally 297→300 |
| `scanner_pick_during_scan` | −1 / +1 | N: gamecode tally 297→300 |
| `scanner_pick_nearest` | −1 / +1 | N: gamecode tally 297→300 |
| `scanner_pickup` | −1 / +2 | N; J: gamecode tally 297→300; initial dps_jam hidden call |
| `scanner_script_scan_state` | −7 / +7 | N: same warning set reordered |
| `scanner_virucide` | −8 / +1 | N; R: gamecode tally 318→321; Different post-reset zombie draws change the rolled virucide carriers. |
| `scanner_virucide_hud` | −160 / +154 | N; J; R: gamecode tally 318→321; initial dps_jam hidden call; Different carriers and scan-label positions; also the new jamming visibility call. |
| `scanner_zombie` | −1 / +1 | N: gamecode tally 297→300 |
| `scope_crossbow` | −1 / +1 | N: gamecode tally 318→321 |
| `scope_remington` | −1 / +1 | N: gamecode tally 318→321 |
| `scope_remington_look` | −10 / +10 | N; R: gamecode tally 318→321; Random spread samples and the later incoming hit shift; scope state remains exercised. |
| `scope_remington_set` | −7 / +7 | N; R: gamecode tally 318→321; weapon/contact records change with reinit/spawn order |
| `scope_remington_sound` | −31 / +36 | N; R: gamecode tally 318→321; sound events change with reinit/spawn order |
| `scope_remington_then_door_bar` | −1 / +1 | N: gamecode tally 318→321 |
| `scope_then_barricade_remove` | −1 / +1 | N: gamecode tally 297→300 |
| `scope_then_door_bar` | −1 / +1 | N: gamecode tally 318→321 |
| `shotgun_benelli_reload` | −1 / +1 | N: gamecode tally 297→300 |
| `shotgun_empty` | −24 / +24 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `shotgun_reload` | −38 / +38 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `shotgun_reload_aim` | −1 / +1 | N: gamecode tally 297→300 |
| `shotgun_reload_sprint` | −1 / +1 | N: gamecode tally 297→300 |
| `shotgun_shots` | −1 / +1 | N: gamecode tally 297→300 |
| `sound_music_anxiety_pause` | −40 / +40 | N; R: gamecode tally 318→321; flow/sequence events, state/view samples change with reinit/spawn order |
| `sound_music_death_rebirth` | −20 / +20 | N; R: gamecode tally 318→321; flow/sequence events change with reinit/spawn order |
| `sound_music_nightmare_exit` | −2 / +2 | R: flow/sequence events change with reinit/spawn order |
| `sound_propagation_door_closed` | −23 / +23 | N; R: gamecode tally 297→300; sound events change with reinit/spawn order |
| `sound_propagation_door_open` | −29 / +29 | N; R: gamecode tally 297→300; door/interaction records, sound events change with reinit/spawn order |
| `streaming_palace_kitchen` | −13 / +13 | R: door/interaction records, flow/sequence events change with reinit/spawn order |
| `streaming_safehouse_m02` | −28 / +28 | N; R: gamecode tally 297→300; door/interaction records, flow/sequence events, AI/puppet records change with reinit/spawn order |
| `strip_curtain_walk` | −7 / +7 | N: gamecode tally 244→246; same warning set reordered |
| `throwable_flare_quickslot` | −132 / +141 | N; R: gamecode tally 297→300; sound events, weapon/contact records, body/physics samples, state/view samples change with reinit/spawn order |
| `throwable_grenade_repeat` | −153 / +155 | N; R: gamecode tally 297→300; sound events, weapon/contact records, body/physics samples, state/view samples change with reinit/spawn order |
| `throwable_molotov_flight` | −37 / +37 | N; R: gamecode tally 297→300; sound events, weapon/contact records, body/physics samples change with reinit/spawn order |
| `ui_death_screen_exit` | −15 / +16 | N; J; R: gamecode tally 318→321; initial dps_jam hidden call; flow/sequence events, HUD events change with reinit/spawn order |
| `ui_pause_dialog_gate` | −73 / +73 | N; R: gamecode tally 297→300; flow/sequence events, sound events change with reinit/spawn order |
| `ui_pause_focus` | −10 / +10 | N; R: gamecode tally 297→300; flow/sequence events change with reinit/spawn order |
| `ui_pause_navigation` | −10 / +11 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; flow/sequence events change with reinit/spawn order |
| `ui_pause_quit_start` | −10 / +11 | N; J; R: gamecode tally 297→300; initial dps_jam hidden call; flow/sequence events change with reinit/spawn order |
| `ui_pause_quit_top` | −11 / +11 | N; R: gamecode tally 297→300; flow/sequence events change with reinit/spawn order |
| `ui_pause_sounds` | −17 / +17 | N; R: gamecode tally 297→300; flow/sequence events, sound events change with reinit/spawn order |
| `water_corpse_float` | −159 / +159 | N; R: gamecode tally 412→415; Buoyancy samples/body settling shift with the startup frame; water code unchanged. |
| `water_prop_float` | −11 / +11 | N; R: gamecode tally 412→415; Buoyancy samples/body settling shift with the startup frame; water code unchanged. |
| `zombie_chase` | −64 / +64 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples change with reinit/spawn order |
| `zombie_chase_breath` | −92 / +94 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, state/view samples change with reinit/spawn order |
| `zombie_combo` | −150 / +161 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, weapon/contact records change with reinit/spawn order |
| `zombie_contact` | −96 / +96 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples change with reinit/spawn order |
| `zombie_crawl_shin` | −225 / +231 | N; R: gamecode tally 318→321; effect records, spawn records, AI/puppet records, weapon/contact records, state/view samples change with reinit/spawn order |
| `zombie_crawl_vent` | −126 / +126 | N; R: gamecode tally 318→321; AI/puppet records, spawn records change with reinit/spawn order |
| `zombie_cut_shin` | −136 / +158 | N; R: gamecode tally 318→321; effect records, spawn records, AI/puppet records, sound events, weapon/contact records change with reinit/spawn order |
| `zombie_dead_body` | −24 / +26 | N; R: gamecode tally 318→321; spawn records, AI/puppet records change with reinit/spawn order |
| `zombie_domino` | −184 / +190 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, state/view samples, weapon/contact records change with reinit/spawn order |
| `zombie_door_bash` | −352 / +349 | N; R: gamecode tally 318→321; door/interaction records, AI/puppet records, spawn records, sound events change with reinit/spawn order |
| `zombie_door_bash_barricaded` | −503 / +486 | N; R: gamecode tally 318→321; door/interaction records, AI/puppet records, spawn records, sound events, state/view samples change with reinit/spawn order |
| `zombie_fight` | −986 / +1208 | N; R: gamecode tally 318→321; effect records, spawn records, AI/puppet records, sound events, state/view samples, weapon/contact records change with reinit/spawn order |
| `zombie_finish` | −480 / +431 | N; R: gamecode tally 318→321; effect records, spawn records, AI/puppet records, sound events, state/view samples, weapon/contact records change with reinit/spawn order |
| `zombie_finish_lying` | −90 / +93 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples, weapon/contact records change with reinit/spawn order |
| `zombie_finish_offer` | −94 / +97 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples, weapon/contact records change with reinit/spawn order |
| `zombie_finish_offer_getup` | −99 / +99 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, weapon/contact records, state/view samples change with reinit/spawn order |
| `zombie_grab` | −299 / +286 | N; R: gamecode tally 318→321; Initial spawn/pose and committed-bite timing change; damage is retained, not suppressed for the fixture. |
| `zombie_grab_pushed` | −487 / +481 | N; R: gamecode tally 318→321; Initial spawn/pose, shove contact and committed-bite timing change. |
| `zombie_hearing` | −29 / +29 | N; R: gamecode tally 318→321; spawn records, AI/puppet records change with reinit/spawn order |
| `zombie_items_drop` | −1 / +1 | R: Drop-registration frame shifts with reinit. |
| `zombie_kill` | −159 / +164 | N; R: gamecode tally 318→321; effect records, spawn records, AI/puppet records, sound events, weapon/contact records change with reinit/spawn order |
| `zombie_ladder_evolved` | −37 / +37 | N; R: gamecode tally 318→321; AI/puppet records, spawn records, state/view samples change with reinit/spawn order |
| `zombie_ladder_plain` | −30 / +30 | N; R: gamecode tally 318→321; AI/puppet records, spawn records change with reinit/spawn order |
| `zombie_look` | −187 / +187 | N; R: gamecode tally 318→321; AI/puppet records, spawn records, state/view samples change with reinit/spawn order |
| `zombie_lose` | −121 / +121 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, state/view samples change with reinit/spawn order |
| `zombie_lose_corner` | −270 / +270 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples change with reinit/spawn order |
| `zombie_matanim` | −1 / +1 | N: gamecode tally 318→321 |
| `zombie_outfit_materials` | −1 / +1 | R: Different valid random outfits change counted skin/material/tint selections; data assertions all pass. |
| `zombie_puffs` | −72 / +91 | N; R: gamecode tally 318→321; effect records, spawn records, AI/puppet records change with reinit/spawn order |
| `zombie_ragdoll_getup` | −193 / +193 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, body/physics samples, weapon/contact records, state/view samples change with reinit/spawn order |
| `zombie_ragdoll_kill` | −406 / +422 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, body/physics samples, weapon/contact records, state/view samples change with reinit/spawn order |
| `zombie_roam` | −67 / +67 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples change with reinit/spawn order |
| `zombie_rumble_grab` | −13 / +12 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples change with reinit/spawn order |
| `zombie_rumble_near` | −16 / +15 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples change with reinit/spawn order |
| `zombie_rumble_smash` | −75 / +78 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, weapon/contact records, state/view samples change with reinit/spawn order |
| `zombie_screamer_bus_filter` | −4 / +4 | N: gamecode tally 299→301; same warning set reordered |
| `zombie_shove` | −113 / +115 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, state/view samples, weapon/contact records change with reinit/spawn order |
| `zombie_shove_dead` | −112 / +119 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples, weapon/contact records change with reinit/spawn order |
| `zombie_shove_lying` | −257 / +258 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples, weapon/contact records change with reinit/spawn order |
| `zombie_smell` | −25 / +25 | N; R: gamecode tally 318→321; spawn records, AI/puppet records change with reinit/spawn order |
| `zombie_spawn` | −132 / +132 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, state/view samples change with reinit/spawn order |
| `zombie_torch` | −23 / +23 | N; R: gamecode tally 318→321; spawn records, AI/puppet records change with reinit/spawn order |
| `zombie_type_evolved` | −1 / +1 | N: gamecode tally 346→352 |
| `zombie_type_explosive` | −5 / +5 | N; R: gamecode tally 346→352; Effect destruction moves by one frame; explosion damage algorithm unchanged. |
| `zombie_type_explosive_chain` | −1 / +1 | N: gamecode tally 346→352 |
| `zombie_type_explosive_corpse` | −1 / +1 | N: gamecode tally 346→352 |
| `zombie_type_explosive_head` | −1 / +1 | N: gamecode tally 346→352 |
| `zombie_type_jammer` | −99 / +98 | J; R: Jammer interference loop and distance parameter now run, changing sound random consumption as well. |
| `zombie_type_jammer_death` | −66 / +67 | J; R: Interference starts and exits on jammer death; subsequent randomized sound samples change. |
| `zombie_type_screamer` | −112 / +112 | N; N/P: gamecode tally 299→301; same warning set reordered; Effect lifetime/particle sequence after danger-bearing objects enter; screamer implementation unchanged. |
| `zombie_type_stuck` | −4 / +4 | N: gamecode tally 326→328; same warning set reordered |
| `zombie_type_super` | −146 / +146 | N; R: gamecode tally 297→300; effect records, AI/puppet records, spawn records, weapon/contact records, state/view samples change with reinit/spawn order |
| `zombie_type_super_death` | −95 / +96 | N; R: gamecode tally 297→300; effect records, AI/puppet records, spawn records, weapon/contact records change with reinit/spawn order |
| `zombie_vault` | −109 / +109 | N; R: gamecode tally 318→321; AI/puppet records, spawn records, state/view samples change with reinit/spawn order |
| `zombie_voices` | −58 / +55 | N; R: gamecode tally 318→321; spawn records, AI/puppet records, sound events, state/view samples change with reinit/spawn order |
| `zombie_wound_rows` | −364 / +422 | N; R: gamecode tally 318→321; effect records, spawn records, AI/puppet records, weapon/contact records change with reinit/spawn order |

#### New cases

`mine_armed`, `mine_bullet`, `mine_catacombs`, `mine_gas_station`, `mine_hand`, `mine_place_return`, `mine_saves`, `mine_zombie`. Their assertions, observations and evidence are in throwables.md §7.

## Shared-manager merge: targeted audit (2026-10-15)

[V] Integrated `origin/main` (`c0dbb1b7` at fetch) and local main `accf89fe`
(the requested minimap/resources merges). This completes the runtime recheck
deferred in the preceding mine submission. Main was not modified.

### Reconciliation and evidence

- Keep main's `DRCManager::jam` / `jammingUpdate` (`0x102AC2E0`, `0x102AE7A0`)
  and jammer caller (`0x100982E0`, two requests). Mines consume `jamMask()`
  (`0x10166B20`); they do not produce a second jamming update. The consumer
  positions the FIRe interference and resolves the live scanner.
- Use main's `MiniMap_Danger`, apply callbacks and PlayerManager list. The mine
  feeds its explosion curve to `radiusFromCurve` (`0x101F0ED0`), then calls
  `alertSet` / `goneSet` (`0x101F0EA0` / `0x101F0EC0`). Remove the duplicate
  scanner-directory class and duplicate ABI entry.
- Rechecked EntityManager `0x102A7B30` and EnemyManager `0x10292110`: different
  lists and slots (reset vt+0x10, start vt+0x18). EXE `0x7032B0` resets the
  instance and sets first-apply flag `0x10000000`; `0x702FA0` calls start once,
  clears that flag, then updates. Neither manager resets the other. The
  retained-object restoration audited above stays; T130's broader initial host
  scheduling limit is not claimed resolved.
- Preserve main's PickableObject resource list through the trap's delegating
  constructor. Keep both mine and resources checks in the runner.

### Runs and comparison boundary

[V] Built `engine/build-audit` with `-j 2`. Ran only `mine_`,
`zombie_type_jammer`, `scanner_`, `minimap_`, `throwable_`, and `flare_`, each
with `tools/regress.sh --only … -j 2`, scratch save/config folders.
**42 cases completed (15 renders, 27 texts); no missing outputs, crashes or
check assertion failures. No full suite was run.**

The comparison is to the 37 corresponding saved outputs of this branch's
completed **96f8da71 integration** above, copied before this build to
`/tmp/zombi-mines-integration/before`, not an untouched accf89fe baseline.
**7 match, 30 differ (7 renders, 23 texts), 5 are new to that comparison.**
Logs, differences and inspected render contact sheet are under
`/tmp/zombi-mines-integration/`. Baselines were not updated.

Causes used below:

- **Objects:** main's newly mirrored classes increase the final coverage count.
  Cases marked “only” have no gameplay-log differences.
- **Random:** main's resources manager (`f76a3764`, `0x102C3EB0`, `0x102C3740`,
  `0x102C4480`, shuffle `0x102C2180`) consumes shared integer/table random
  streams. Existing zombie appearance/sound consumers, throw dispersion
  (`0x10057530`), and backpack camera's random clear-action selection
  (`0x101936C0`) select different samples. No fixed seed, outfit, camera angle
  or altered projectile constants were added to recover old outputs. This
  explains the merge differences; it is not a new fidelity claim about every
  subsequent AI/physics sample.
- **Minimap:** main's new FIRe events, sonar sound and TV picture in picture.
- **Chest:** main `95294f07` draws the kit chest (existing T93(4)).
- **Water:** main's water material/contact code adds the Catacombs water landing
  sound. Throwable extinguishing remains T200, for the next piece.

### Every differing render

| Case | Pixels differing by >2/channel | Cause |
|---|---:|---|
| `flare_burning` | 132983 | Random throw direction changes floor contact and plume placement. Launch still 215; ignition 287→265. |
| `mine_hand` | 3265 | Chest at right edge; held mine/hand unchanged. |
| `scanner_lowered_tv` | 71205 | Minimap PIP appears at bottom right. |
| `throwable_flare_hand` | 3280 | Chest; held item/hand unchanged. |
| `throwable_grenade_hand` | 3400 | Chest; held item/hand unchanged. |
| `throwable_grenade_release` | 1475 | Small release-pose/grenade differences with random throw direction; maximum channel difference 17. |
| `throwable_molotov_hand` | 3280 | Chest; held item/hand unchanged. |

### Every differing text

| Case | Removed / added lines | Cause and checked result |
|---|---:|---|
| `flare_attraction` | 218 / 217 | Random zombie shape/voice, motion and perception samples; flare launch/ignition/attraction still exercised. |
| `flare_lifetime` | 465 / 475 | Random throw direction; launch frame/position unchanged, contact 287→265, resulting effects/sounds differ. Expired render passes. |
| `mine_bullet` | 1 / 1 | Objects only, 224→279. |
| `mine_catacombs` | 80 / 80 | Water material-18 landing sound at frame 0; sound counts increment. Random zombie appearance/sounds. Every mine-state row identical, including placed and pickup examples. |
| `mine_gas_station` | 34 / 37 | Random sounds/AI; small secondary-target position/damage delta 312.0022→312.0133. Every mine-state row identical; warning 122, damage 170 retained. |
| `mine_place_return` | 48 / 49 | Random voice/footstep/ambient sounds. Every mine-state row identical, including safe radius and return detonation. |
| `mine_zombie` | 334 / 462 | Random body/voice/blood/motion and later combat. Every mine-state row identical; warning 244, damage 292, tracked target receives 400 and dies. Secondary damage changes with target position. |
| `scanner_container_hud` | 1 / 197 | Added minimap/HUD calls; Objects. Nothing changes outside HUD/coverage lines. |
| `scanner_hack` | 1 / 1 | Objects only, 218→250. |
| `scanner_lowered_sound` | 1 / 1 | Objects only, 300→321. |
| `scanner_pad_turn` | 1 / 1 | Objects only, 300→321. |
| `scanner_pick_during_scan` | 1 / 1 | Objects only, 300→321. |
| `scanner_pick_nearest` | 1 / 1 | Objects only, 300→321. |
| `scanner_pickup` | 1 / 266 | Added minimap/HUD calls; Objects. Nothing changes outside HUD/coverage lines. |
| `scanner_script_scan_state` | 1 / 1 | Objects only, 180→191. |
| `scanner_virucide` | 1 / 1 | Objects only, 321→332. |
| `scanner_virucide_hud` | 1 / 205 | Added minimap/HUD calls; Objects. Nothing changes outside HUD/coverage lines. |
| `scanner_zombie` | 1 / 1 | Objects only, 300→321. |
| `throwable_flare_quickslot` | 201 / 201 | Minimap sonar sound; random sounds/throw spread and clear backpack camera action. Quick-slot flow completes, launch 1080/contact 1138 retained. The new backpack pose also appears in main's existing output; no added camera transform. |
| `throwable_grenade_repeat` | 146 / 148 | Random sounds, throw directions and contacts. Both launches remain 216/403; explosion/chain response exercised. |
| `throwable_molotov_flight` | 30 / 35 | Random sounds/throw direction/flight position. Launch 215/contact 245 retained; fire is the next piece. |
| `zombie_type_jammer` | 1 / 1 | Objects only, 193→271. Jamming/audio trace otherwise identical. |
| `zombie_type_jammer_death` | 1 / 1 | Objects only, 193→271. Death/jamming/audio trace otherwise identical. |

### Matching and new coverage

Matching renders: `mine_armed`, `scanner_pad_turn_tv`, `scanner_pad_tv`,
`scanner_virucide_off_tv`, `scanner_virucide_tv` (all pixel-identical), plus
`flare_expired` (175 pixels, maximum 8, within existing 300-pixel tolerance).
`mine_saves` is text-identical; inventory/STMF/continue assertions pass.

New-to-this-baseline cases inherited from main: `minimap_lists`,
`minimap_markers`, `minimap_sonar`, `minimap_pip`, `minimap_pip_sonar`.
All produced output. These have no pre-merge branch baseline and are not
reported as identical passes. The PIP render was inspected.

The available engine water query will be used in the next fire piece. Barrels
and gas tanks remain excluded. The preceding old Codex worktree cleanup
reclaimed approximately 11.8 GiB; the active fire-explosives worktree and
Claude worktrees were retained.
