# Codex pass: front end and playable opening

Temporary checklist, started 2026-10-13 from main `ed7c1f30`. Owner: Codex; handed over to
Claude on 2026-10-14 while Codex is offline: the death, rebirth and cinematic items to the
Claude pass (rows marked "Claude"), the front end and pause items (CP05's fade, CP07, CP14,
CP15) to the menu pass.
Work one open item at a time: trace, verify, update this file and the permanent
spec, commit, then report to the user. Follow [roadmap.md](roadmap.md),
[fidelity.md](fidelity.md) and [conventions.md](conventions.md).

Delete this file when every item is resolved and the evidence/checks are in the
permanent specs. An implementation commit does not close a later live bug report.

## Completed work

Completed parts of the videos/front-end/opening work; remaining problems in
the same systems are listed below. Details: [formats/video.md](formats/video.md).

| Done | Work / implementation commits | Verification and limits |
| --- | --- | --- |
| [x] | Bink decoding from archives, YCrCb conversion, audio tracks and EVE playback (`f1f9d3dc` onward). | Decode/hash and event checks exist. Monitor orientation is fixed (CP01); transitions remain open. |
| [x] | Startup logos, launch image, press-start/menu flow, shipped FIRe menus and settings (`1186656e`, `e2116287`, `cb834f35`). | User confirmed basic menu/settings operation; later UI reports remain below. |
| [x] | Animated menu camera and idle sway (`cb834f35`). | User confirmed corrected orientation and bob. |
| [x] | Music begins at press-start (`315a5f3c`); menu selection timing (`90c955c4`). | Implemented; final sound/transition checks remain below. |
| [x] | Shipped cross cursor (`cdb43b01`) and PC row hit regions (`ba99b454`). | Cursor distortion is fixed (CP06); broader live hit accuracy remains CP14. |
| [x] | Settings persistence, localization lookup and saved display presentation (`dc180c2e`). | Option/remap probes exist; remaining live settings checks are CP14. |
| [x] | Esc opens pause; free camera moved to backslash (`e4489039`). Pause cue/mix snapshot (`ace884e7`). | User confirms pause and its cue; background, capture and audio behavior remain open. |
| [x] | Pickup script triggers and Prepper Pad level (`ac717952`, `4de39103`). | User confirms Pad pickup now works and progresses. |
| [x] | Generator data triggers and CCTV objective sequence (`25f89690`). | User confirms generator → CCTV objectives work; initial lighting/playback remain open. |
| [x] | Bat pickup wakes John Doe (`d3f183cc`); backpack hidden during handover (`95c36c01`). | User confirms wake-up; placement and complete handover remain open. |
| [x] | Cinematic movement/look locks and zombie AI gate (`7415c083`, `e5e526b0`). | Implemented consumers; loading/rebirth lifetime and sound need checks. |
| [x] | Shipped death recap and saved survivor time/score (`695a0f02`, `ecfc6d88`). | Implemented; live death/respawn coverage remains CP13. |
| [x] | Placed bed wake event and cinematic survivor/head setup (`79846e16`, `ebdf58e2`, `09a206c3`). | These pieces are in; complete wake-up remains broken in the user's test. |
| [x] | Intro skip cancels EVE tracks (`c2c28cfc`; DLL `0x10289910` → `0x10289730` → `0x1014E330`). | `video_front_end_skip`: video count 1 before Enter, 0 on skip, playable M00 without video later. Host call site [I], T121. All 392 selected regression cases matched after two empty-output cases were rerun. |
| [x] | Build executables locate FFmpeg dylibs (`ed7c1f30`). | Main rebuilt; its intro-skip probe passed. |

## Open work

User reports take precedence over an earlier implementation claim. Close each
item only after checking the behavior described here.

| ID | Status | Issue / completion check |
| --- | --- | --- |
| CP01 | **Fixed — Codex, 2026-10-13** | **Monitor videos upside down:** separate texture/window orientation from `0x4B8060` / `0x4B7F60` → `0x4B7B30`, confirmed by PC cached VS keys `0x0004` / `0x0184`. Playing CCTV and bunker monitor renders corrected; full-screen video unchanged. See [formats/video.md](formats/video.md#decoder-and-render-paths). |
| CP02 | **Fixed — Claude, 2026-10-15** | **Safe House starts lit:** the user's retail screenshots of the arrival show the room pitch dark but for the torch; ours had its lightmaps lit. `CineEVT_M01_LumOff`'s parameter tracks set the room volume's precomputed-light groups 0 and 3 to 0 (`0x83C3F0`, `0x7AA910`, `0x529FF0`, `0x5AF630`): mirrored (T170, `safehouse_arrival_dark`). See the log. |
| CP03 | **Wedge fixed — Claude, 2026-10-15** (the steering's DYN off while the wake-up locks the NPCs, `0x1027FB50`; [gameplay/zombie_types.md](gameplay/zombie_types.md) 10, `john_doe_wedged`) | **John Doe missing/misplaced:** trace initialization, placed transform, animation and activation; verify he stays wedged in the shutter, wakes for the bat and is hittable. |
| CP04 | **Fixed — Codex, 2026-10-13** | **Pause mouse capture/background:** in-session FIRe background flag, released host pointer and `BasicGlobal` font initialization (`0x1018DF00`). User confirms background and pointer movement; the plus glyph is verified in the pause render. Resume restores capture. |
| CP05 | **Cues fixed — Codex; world pause built — Claude (2026-10-15)** (its fade's application site [I], T127) | **Pause/options audio:** shared in-session bank routing and navigation/confirm/adjust/back/unpause calls are restored (`0x100099F0`, `0x101AD0E0`). The world's pause now pauses SLib's level 0 as the exe does: the world's sounds fade out over `0xB0D04267` and are held, the menu's cues (`us_Flags` `0x8`) go on, the resume fades them in ([formats/sound.md](formats/sound.md), The world's pause). |
| CP06 | **Fixed — Codex, 2026-10-13** | **Cursor distortion:** 2D STR now follows the EXE's final batch flush after post/FIRe (`0x48E0D0` / `0x48DF00` / `0x47F5E0`). Left/centre/right glyph geometry is stable; mouse hover/click and backpack regressions are unchanged. Broader live hit accuracy remains CP14. See [formats/video.md](formats/video.md#decoder-and-render-paths). |
| CP07 | **Fixed — Claude, 2026-10-14** (and the live `--play` window, 2026-10-15) | **Quit to menu breaks menu/Quit:** the return (`0x1E`, `0x1019F710` / `0x1019F7F0`) now ends the dialogues, closes the menu and turns FIRe's players off as the DLL does; the direct start spends the menu's first reset (`0x1019CF30`), so its return opens the top list; the headless mode no longer crashes on the rows after the player is gone. Play → menu → Quit: `ui_pause_quit_menu`. See the log. |
| CP08 | **Black and handoff fixed — Claude, 2026-10-15** (the music and the loading text left: see the log) | **M00 exit video audio/loading:** the title's Bink has no audio track; its event holds the world paused (`Exec_SetGameInPause`, the world's sound held since CP05's world pause), fades to black at its frame 264 (`Exec_StartFade`, now the SFX manager's fade over the render parameters' FadeBlack) and stays black through the airlock's load (the SFX reset's black); M01 fades in over 2 s at its start. The title's audio is the escape music's outro (`rabbids::MusicPlayer`, not built: another agent's); the in-game "Loading" text is the polish pass's item 7. |
| CP09 | **Fixed — Codex, 2026-10-13** | **Area door camera softlock:** instantiate the kit's loading cinematic (`0x1019D830`) and rewind retained EVE tracks (`0x6DFF10` → `0x6FF5E0`). Both Safe House/Brick Lane directions play and skip, a return trip restarts the movie, natural completion works, and walking moves the player camera afterward. See [gameplay/flow/streaming.md](gameplay/flow/streaming.md#area-door-cinematic-verification-cp09-2026-10-13). Kit loading remains T10; the cancel call site remains T121. |
| CP10 | **Fixed — Claude, 2026-10-14** | **Bed wake-up:** trace camera, skeleton/root motion and visibility; complete sleep/wake must end outside the bed with movement restored. |
| CP11 | **Fixed — Claude, 2026-10-14** | **Survivor introduction:** trace name/time-alive presentation and show it at the original wake/rebirth point. |
| CP12 | **Traced; partly fixed — Claude, 2026-10-14** | **Gameplay beneath loading/rebirth video:** verify world, actor and sound gates on Continue and death-screen confirm through video end/skip. Intro-specific skip does not close this. |
| CP13 | **Fixed — Claude, 2026-10-14** | **Death screen:** check recap delay, numbers, confirmation, rebirth and no-save/Survival paths against DLL/data; capture actual presentation. |
| CP14 | **Fixed — Claude, 2026-10-14** (live window check of the launch presentation left) | **Settings/menu details:** the selection's transition before a page change (`+0x21C`/`+0x220`, 0.7 s, `0x101AFAD0`), the rows' hit regions (`0x10006CC0`) and the brightness row's text (rank `0x46`, as `0x101A9B00`) follow the DLL; Back empties the value strip (`0x10008740(-1)`); the display's DEFAULT and a new global's defaults now clear vsync and antialiasing (`0x1018E490` category 2; antialiasing was written as an integer into its bool). The launch's saved fullscreen goes through the universe's presentation (T115). See the log. |
| CP15 | **Verified — Claude, 2026-10-14** (the unspecified prompt left as reported) | **Start/menu audio and prompts:** the boot now reaches the menu's own start screen (state 5): its music at once, its "Press <8> to start" prompt (rank `0x9D`), its Enter cue; a slot's start plays the loading bank's item 10 (`0xF` for Chicken); the credits swap the music. Original report ended at “Menu also doesn't prompt”; exact missing prompt was unspecified. See the log. |
| CP16 | **Fixed — Claude, 2026-10-14** | **John Doe backpack cinematic:** verify survivor/bag visibility and animation for the full handover, beyond the inventory result. |
| CP17 | **Resolved with CP09** | **General EVE reinit (T121):** the traced reset is required for repeated loading movies. The extended Nightmare check proves mission 19 objective 1 validates after the reset wake-up releases the world (frame 713, previously 431), then mission 1 objective 1 activates. The earlier short check mistook a delay for suppression. This closes the reinit portion of T121; its cancel call-site inference stays open. |
| CP18 | Open — original task | **Remaining packages 9–10:** finish unverified cinematic consumers and end-to-end video routes, Uplay Rewards and credits animation in [roadmap.md](roadmap.md) and the video spec. |
| CP19 | **Done — Claude, 2026-10-26** | **One ZOMBI executable:** viewer/play app plus headless mode, separate dev tools, migrated regression/editor commands/docs; identical output required (roadmap item). |
| CP20 | **Fixed — Claude, 2026-10-14** | **Cinematic camera flag:** `0x10022B80` / `0x10022E90` set and clear GameFlow `+0x84` bit `0x200`; the port wrote an unread player field. |
| CP21 | **Fixed — Claude, 2026-10-14** | **Activator outgame gate:** `0x1014DBF0`, `0x1014DA20`, `0x1014DAD0`, `0x1014E230`, `0x1014E330` skip the player manager's cinematic slot while flow bit 2 is set. |
| CP22 | **Fixed — Claude, 2026-10-14** | **CinePj preview completeness:** `0x102D9470`'s voice kits, `RenderControlChange_CB`, old-position control, the bag level and `+0xF1`; T102 update. |
| CP23 | **Fixed — Claude, 2026-10-14** | **Survivor look details:** first-person colour override and garment sub-material (`0x1027A0C0`, `0x1027A270`, `0x10279D90`, `0x10279F80`). |
| CP24 | **Fixed — Claude, 2026-10-14** | **Darker, glossier heads:** survivor 2's and Sondra's heads against their bodies; trace the head material path. |
| CP25 | **Fixed — Claude, 2026-10-14** | **Death/rebirth checks in regress.sh:** `check_death.py`, `check_zombie_outfits.py` and cases for the items above. |
| CP26 | **Fixed — Claude, 2026-10-14** | **Direct-start fixture:** tool runs began a new game and played M01's first-survival wake-up, teleporting the Safe House direct starts into the bed; they now begin past the opening as a save made after it would, `--opening` / `--play-opening` keep it. |
| CP27 | **Fixed — Claude, 2026-10-14** | **Full cinematic input lock (T133):** every action read gated on `0x10288D60`. |
| CP28 | **Fixed — Claude, 2026-10-14** | **No failing check in a baseline:** `check_zombie_outfits.py` states for the rare families; `check_survivor_look.py`'s Stress step. |
| CP29 | **Fixed — Claude, 2026-10-14** | **A continue replayed the first-survival opening:** completed sequences were dropped from the saved sequencer records. |
| CP30 | **Fixed — Claude, 2026-10-14** | **No pause under a cinematic:** the play update's pause path runs only through `0x10288D00`. |

## Pass log

- **2026-10-13 — CP01 claimed.** Starting commit `ed7c1f30`. Earlier
  uncommitted CCTV office/DRC edits are preserved separately and excluded from
  this texture-orientation fix.
- **2026-10-13 — CP01 fixed.** The material pass now uses the original's
  unflipped variant, and captures upload the current event frame when assigned.
  Added a three-second CCTV portrait render. No material UV edits or new `[I]`
  behavior. Full suite: 263 text checks match (one incomplete `player_door_bash`
  result matched on an isolated rerun); 126 of 130 renders match within the
  existing tolerance. The four expected changes are `material_selfillum_screen`
  (115,793 pixels over the threshold), `video_safehouse_activator` (425,337),
  `video_safehouse_cctv` (425,221), and the new portrait case (427,376).
  The bunker change is texture orientation; the Safe House changes also replace
  the default frame with the current event frame. Full-screen video/boot renders
  and decoded-frame hashes are unchanged. Logs: `out/regress/`, with the complete
  run in `/tmp/codex-pass-monitor-full.log`. Stop here for this pass.

- **2026-10-13 — CP09 claimed.** Starting commit `99c73f09`. Trace and
  reproduce the area-loading cinematic, its skip/completion and camera release.
  Uncommitted CCTV office/DRC work is preserved separately.
- **2026-10-13 — CP09 fixed; CP17 resolved as its prerequisite.** The
  persistent kit supplies the live ellipse activator; EVE init restores its
  serialized apply/render flags and rewinds its tracks. Both doors, both
  skips, natural completion, replay from zero and the following player/camera
  movement pass `check_area_cinematic.py`. The extended opening still reaches
  mission 1. No new `[I]` behavior; the existing T10/T121 limits remain.
  Full regression: **129 of 131 renders match** within the existing tolerance.
  `flow_area_cinematic_mid` changes 921,346 pixels because the missing movie
  and skip prompt now draw; `flow_arrival_supermarket` changes 921,600 because
  the camera now reaches the destination. **260 of 263 existing text cases
  match**, and the new three-part cinematic check passes. The expected text
  changes are `flow_area_subway` and `m02_safehouse` leaving loading and running
  the destination's placement/streaming/sequences, plus `flow_area_nightmare`
  deferring objective validation until the reset wake-up releases the world.
  The first run exposed an existing headless shutdown use-after-free:
  `PlayerSession` released puppet sounds after its `snd::System` was destroyed.
  The tool now keeps sound alive through session teardown; all 264 text checks
  were rerun, with no incomplete outputs. Logs: `/tmp/cp09-full.log`,
  `/tmp/cp09-texts-final.log`, `/tmp/cp09-final-comparison.log` and
  `out/regress/`. Other checklist items remain open. Stop here for this pass.

- **2026-10-13 — CP06 claimed.** Starting commit `523bede5`. Trace STR cursor
  submission and PC draw order; check the pointer against UI hit coordinates.
  Use focused UI renders and relevant text checks for this pass, as requested.

- **2026-10-13 — CP06 fixed.** `0x4AA9A0` queues 2D entries before the
  scene, but batch flag 1 (`0x48E0D0`) excludes them from the early draw
  (`0x48DF00`). `0x47F5E0`'s final flush draws them after post and FIRe.
  The shared Metal 2D STR pass now follows that order. No new `[I]` behavior.
  Focused regression, as requested: three cursor renders change as expected
  (left 1,659 / centre 6,846 / right 7,584 pixels above the threshold).
  Their corrected glyphs all occupy 24×22 bounds and moving the cursor
  leaves every pixel outside the two glyph rectangles identical. The
  hover/click probe still opens Options, with 25 identical lines. Backpack
  render: pixel-identical; backpack text: 113 identical lines. Full suite
  not run for this pass. Logs: `/tmp/cp06-cursor.log`,
  `/tmp/cp06-inventory.log`, `out/regress/`. CP14's broader live input
  checks remain open. Stop here for this pass.

- **2026-10-13 — CP04 claimed.** Starting commit `91dfa988`. Trace the
  pause background and pointer capture/release. Keep CP05 audio separate;
  focused pause/menu renders and input checks for this small pass.

- **2026-10-13 — CP04 fixed.** `0x10006550` and `0x101AFAD0` use the
  in-session flag for the shipped background. `BasicGlobal`'s font binding
  (`0x1018DE10` / `0x1018DF00`) was absent, leaving direct-play pause cursors
  without glyph sources. It now selects its reflected `m_Fonts` material.
  The host releases relative mouse mode in flow state `0x15`; the user
  confirmed free pointer movement and the background. Three focused renders
  cover root, Options and the visible cursor. Root/Options change 903,682 /
  903,674 pixels against main `91dfa988` (the background plus the cursor).
  The navigation log differs only in seven background arguments; resume and
  subsequent walking are unchanged. The title-menu cursor render remains
  pixel-identical. No new inference; direct kit loading remains T10 and
  transient strings remain T118. Full suite not run, as requested.

- **2026-10-13 — CP05 claimed.** Follow up the user's missing pause/Options
  navigation and close sounds. Trace the shared sound-bank router and cue
  calls; keep any unresolved snapshot/fade behavior explicitly open.

- **2026-10-13 — CP05 cues fixed.** Pause omitted its cue calls, and
  Options routed only to OutgameManager. Both now use the DLL's session-bit
  bank choice. Esc resumes with the Back cue; selecting Resume uses Select.
  The pause/Options sound check adds eight expected cue lines, preserving
  every previous line; recorded stereo output is `/tmp/cp05-pause-cues.wav`.
  Front-end Options and mouse probes match their baselines. The three pause
  renders still show CP04's expected background/cursor changes. No new `[I]`
  behavior. The world-audio fade report is explicitly still open; no guessed
  fade or mixer change was made. Focused checks only, as requested.

- **2026-10-14 — Claude pass claimed (CP10–CP13, CP16, CP20–CP25).** Starting
  commit `b9cc4189`. Death, rebirth and the cinematics around them, from the
  user's live reports (gameplay under the rebirth video, the missing wake-up and
  survivor introduction, the floating bug-out bag, the darker heads) and two
  read-only audits. Menus, pause and the pause flag `0x10` stay with the menu
  agent; this pass reaches GameFlow `+0x84` only through its flags accessor.

- **2026-10-14 — CP20 fixed.** `0x10022B80` / `0x10022E90` write
  `[DAT_10379E8C+0x10CC]+0x84`, the same word as the loading bit read by
  `0x10022880`. The flag now lives in `zd_GameFlow` (`kFlagCinematicCamera`,
  set through `flagsSet`); the unread `zd_Player::cinematicFlags` is gone.
  Text checks `video_front_end*`, `flow_area*`, `survivor_look`,
  `inventory_rebirth`, `ui_pause*` and `video_event*` are identical.
  **Correction (same day):** the commit said nothing reads the bit; the scan
  missed `test dword ptr [reg+0x84], 0x200`. `Exec_Dialog_Play` (`0x1017A800`)
  and `Test_IsDialogFinished` (`0x10030CC0`) hold dialogues while it is set
  during missions `0x12`/`0x13`, and the port's
  `DialogManager::flowHoldsDialogues` already tested GF `0x200`. That gate now
  works during a script's cinematic camera (the bunker injection, the
  evacuation ending); no checked path reaches it.

- **2026-10-14 — CP21 fixed.** The start test `0x1014DBF0` (`0x1014DC18`), the
  session's enter/exit `0x1014DA20` / `0x1014DAD0` and the event's enter/exit
  `0x1014E230` / `0x1014E330` reach the player manager's current cinematic only
  for a nonzero kind that is not the flow's loading cinematic while flow bit 2
  (outgame) is clear; kind-0 events still join the background list. The port
  skipped only the loading-cinematic case. One helper now applies the DLL's
  common test. Same text checks as CP20: identical (no shipped front-end path in
  the checks starts a nonzero-kind event outside the loading slot).

- **2026-10-14 — CP24 fixed.** The darker, glossier heads are a renderer bug.
  The head materials (survivor 2's `05D19E0B`, Sondra's `C5001EC3`) set
  `USE_UV2DETAILS` (`0x800`), so their AO map is read with the second UV. The
  skinned heads have no second UV (vertex format `0x487B`); retail
  `CommonReg.fxh` sets `VERTEX_HAS_UV2 0` under `USE_GEOM0/1` and `basic.fx`
  copies `f2_TexCoord0.xyxy`. The port's skinned vertex functions forwarded
  the absent (zero) UV, so the whole head took the AO map's corner (about 0.52
  instead of the face's 0.81–0.86): ambient/SH about 0.6× retail with specular
  unchanged. The gamecode path (`0x10278FD0`, `0x10279880`, `0x1027A0C0`,
  `0x102794E0`) is the same for head and body. `GM_vs_Main_Skinning` and
  `FW_vs_Main_Skinning` now pass the first UV. Renders (shader-only build,
  all 138 against the starting build): only `zombie_screamer_cry` (38,269
  pixels, the Screamer's material has the same flag) and `zombie_stuck_reach`
  (783) change; every other case is identical.

- **2026-10-14 — CP10 fixed.** The wake-up after the rebirth film is
  `CineEVT_RTC_Rebirth` (switched on by the film's frame-633 cue): the
  cinematic survivor sleeps and wakes under `CineCam_Rebirth`, then at frame
  270 `Exec_Teleporter(Teleport_PJ_Rebirth)` and `Exec_StartPlayerAction(0,
  500)`. The action method was unregistered, so the player stayed in the
  bed. It now starts behaviour `0x23` (`0x1000E040`, vtable `0x1031A89C`):
  weapon put away, action 500 on the puppet, weapon raised with behaviour
  `0x48` at its end. In a headless death the feet go from the bed
  (−83.43, −7.14) to (−83.14, −5.44) and walking resumes when the event
  unlocks the inputs (wake frame 519). `Exec_StartPlayersound` (`0x10022D90`)
  is registered for the same list. The survivor was missing from the
  wake-up because `OBJ_DestroyRequest` deleted placed objects (b518516b).
  Viewer frames 1250/1470/1620 of the death replay show the second survivor
  asleep in the bed, the first-person get-up and the standing view.
  `Exec_MiniMap_VisibilitySet` stays unregistered (the GamePad minimap,
  `rabbids::MiniMap`, isn't mirrored). Awards (action 500's award 6) [I].

- **2026-10-14 — CP16 and CP22 fixed.** The floating bug-out bag: M01's
  `CineEVT_RTC_SafeHouse_M01_BOB` (start test `Test_IsItemInInventory` item 1)
  resurrects `CinePj_Survivor` and `CineBackPack_SafeHouse_BOB.obj`, animates
  the survivor with `MC1_ACT_STD_PickBag` for 278 frames and destroy-requests
  both. The survivor had been deleted by the first survival's destroy cue
  (b518516b), so only the bag was left. The preview `0x102D9470` is now
  complete: the earlier copies removed first (vt+`0xAC`, `0x631100`, the
  copies `0x631CF0` flags `0x10`), the voice kits (class `0x16` ID 0/1 from
  the characters manager's sound bank object, `0x102BCE30`) at 3 and 4,
  `OBJ_ControlOldPosSet(1)`, `RenderControlChange_CB` (`0x102788D0` →
  `0x1027B090` → `0x10278EB0`) on `0x17FFFF`/`0x16FFFF`, which the AI
  modifier's vt+`0xA0` (`0x7030C0`) now runs, the saved backpack's size
  (`0x101BCCE0` → `0x10210B00` → `0x102DCDC0`) and `+0xF1`. The cinematics'
  refresh (`0x10288AD0`) and the quest items' slot update (`0x10211BA0`) show
  or hide the survivor's backpack (`m_DisplayBackpackInCine`, `+0x30`). The
  ActivatorEvent destructor (`0x1014D890`) no longer runs its states' exits,
  which crashed some shutdowns (T131). T102 now covers only the copy's source.
  `check_rebirth_wake.py` (new, CP25): the survivor keeps one object across a
  rebirth, takes classes 6,7,`0x45`,`0x16`,`0x16` and the second survivor's
  head (10519), and the head follows the body through the wake-up; in the bag
  cinematic the survivor stands at John Doe's shutter (−43.95, −10.14) and its
  head moves. Viewer frames 640/740 show the survivor picking up the bag.
  Renders: the sleeping survivor in the Safe House direct starts now has its
  head (`zombie_super`, `inventory_pickup_gone`, `scanner_pad_tv`,
  `safehouse_locked_message`).

- **2026-10-14 — CP11 fixed.** The survivor's introduction is
  `Exec_DisplayRebirthMessage` (`0x1001B5E0` → `0x1001F7A0`), cued `{1, 12.0}`
  at frame 50 of every wake-up list (after a death, continue, first survival,
  church, shelters). It was unregistered and the HUD's state-1 branch
  (`0x10130020` → `0x1012FD00`, `SetRebirthLogEvent` to FIRe player 4) wasn't
  mirrored. The identity was never drawn either, so every survivor had table
  entry 0's name, job 0 and age 0: `0x102DA4C0` (first name, last name, job,
  age from `DAT_1035C010`) now runs at the player manager's start for a new
  character and `0x101BFCC0` writes it; the age and job getters
  (`0x102DA650`, `0x102DA720`) are added. `0x101BE380` restores the play
  time, kills and score always (the health only without a new character), so
  the reborn survivor's alive time starts from zero instead of the dead one's.
  `check_rebirth_wake.py`: a headless death sends
  `SetRebirthLogEvent("Laila STEVENS", …, "33", …, "Design Engineer", …,
  "00:00:10")` at the wake-up's frame 50; the first survivor's is Oliver
  SMITH, Student. `subway_grab` now renders the first survivor's
  introduction. Text cases with `--hud` print the event (frame 41 in the
  Safe House direct starts). T132: the host reads the save's DNA rather than
  the game player's `+0x3D0` copy.

- **2026-10-14 — CP13 fixed.** The death state's enter (`0x1019EB40`) was
  missing four steps: the HUD's active text slots emptied (`0x1012DF20`), the
  flow's `+0x84` losing `0x4000` and taking `0x2000` unless `+0xD8`, the DRC
  manager's sound item 10 with rule bit 6 (`0x102ABFE0(10)`: its `+0x468`
  helper; the doc called it the score's update) and the inventory's hotkeys
  reset after the bookkeeping (`0x101F3E20`, which the bookkeeping
  `0x101A03E0` also calls with rule bit 0; the doc called that "the backpack
  closed"). The recap's arguments (`0x1019EB40` → `0x101A3D30`: the score
  against `U+0xC70`, or `U+0x3B4` in Survival, the record flag, the kind from
  vt+`0x154`, the play time and kills) match the port's; the delay, confirm,
  rebirth, no-save (`gameover`) and Survival paths are `check_death.py`'s,
  which passes. `check_rebirth_wake.py` checks the sound
  (`HUD_DRC_Mng_Inventory_Out` at the death screen's frame 123). No
  retail capture of the screen was available.

- **2026-10-14 — CP12 traced; partly fixed.** Retail does not hold the
  sequencer (`0x10251910` → `0x102488C0`), the MissionManager's steps
  (`0x102E8B50`: only `GF+0x84` `0x20` set, `0x40`/`0x18` clear) or the
  DialogManager (`0x102992D0`: only bit `0x10`, the pause/menu bit, which no
  ActivatorEvent or PlayerManager path writes) under the rebirth film, and
  `SMX_CINE.smx` leaves the dialogue bus 36 alone. The film's own list plays a
  Prepper line (`Exec_PlayDialog`, frame 565). A headless death replay with
  `--dialogs --missions` shows the same in the port: under the film only that
  line (`AI_PREP_DEATH_01_01`, play frame 1073) and a tutorial window, which
  FIRe's mask `0x240` hides as in retail. What retail holds that the port
  doesn't: **every player action** (`0x10288D60`, about 200 callers; the port
  locks only move and look, T133, deferred because the M01 first-survival
  wake-up locks the inputs for about 590 frames in every Safe House
  direct-start tool run and about 100 regression cases act in that window:
  the likely source of things happening under the film when keys are
  pressed); the zombies' game-active test and steering (`0x10254310`,
  `0x1027FB50`); the pause key (`0x10288D00`, in
  `game_flow_session.cpp`, the menu pass's file, T117); the mission reminder's
  deferral (`0x102E72C0`) and the objective voice (`0x102E60A0`), neither
  mirrored; `cinematicRefresh`'s minimap (`0x101E85B0`) and skip-prompt
  reset; the in-session skip (`0x10289910`, `GameManager::update` stub). The
  film and the wake-ups can't be skipped (`m_UserCanSkip` 0). The world reinit
  `0x618D10` is now one hook (`scr::zd_WorldReinit`): the STR store reset and
  the main-actor slots (T134). `flow_area_nightmare` now runs 752 frames and
  reaches mission 19 objective 1 (frame 713) (CP25).

- **2026-10-14 — CP23 fixed.** `0x10279D90` and `0x10279880` put the garment
  and the skin on the sub-materials each part definition's `m_SubTab` names
  (`rabbids::ObjectSubId` {`m_SubEnum`, `m_SubIndex`}, read by `0x1027AA10`):
  the garment on entry 1's, none without one; the skin on entry 0's, 0
  without one. The port hard-coded 1 and 0. In the shipped data the male
  trader zombies' lower bodies give the garment entry 0 (and have no skin
  entry), so their trousers now take the garment material on sub-material 0
  (the garment comes first and the first instance stays); most survivors'
  third-person definitions have no entries, so their picked garment materials
  aren't applied (the living trader's stained vest in death.md). `0x1027A0C0`
  gives a first-person upper body whose skin set's head material is 11 (the
  police survivor) RGBA(0x89, 0x79, 0x75, 0xFF) instead of the skin colour;
  the five-death run shows his arms at `FF757989` (was `FFCCCCCC`).
  `0x1027A270`'s kind-1 calls repeat `0x102794E0`'s tint (no change).
  `0x10279F80` (`MATANIM_DeclareNeededMaterial`, the kept list) isn't
  mirrored (T20). `--outfits` prints the subs; `check_zombie_outfits.py`
  expects materials by them and passes its per-outfit checks (its required
  families list still fails, as on main: `BeefEater_Z_Red`,
  `ChGen_Cook_Third_Z`, `Z_M_Father_Generic`, `Ch_Gen_Rav_Z_F_Reg_Third`
  don't spawn in its nine states). Only `Trader_Third_Z_M_Reg_Test`'s lower
  material changes among the Safe House outfits.

- **2026-10-14 — CP25 fixed.** `tools/regress.sh` runs `death_rebirth`
  (`check_death.py`), `zombie_outfit_materials` (`check_zombie_outfits.py`) and
  `rebirth_wake` (`check_rebirth_wake.py`, new) with the build's headless mode,
  `zd_sound` and `zd_dump`; the checks make their own settings folders as
  well as save folders. `check_rebirth_wake.py` covers the cases asked for:
  the cinematic camera bit (a flow note at `0x10022B80`/`0x10022E90`, on and
  off around the wake-up), the bag in a cinematic (the survivor at John Doe's
  shutter, animating), the CinePj preview's voice kits and head, and the
  death screen's DRC sound; the first-person colour is CP23's.
  `flow_area_nightmare` runs 752 frames and now reaches mission 19
  objective 1 (frame 713). `check_zombie_outfits.py`
  fails on main as here: four of its twelve required families don't spawn
  in its nine states (`BeefEater_Z_Red`, `ChGen_Cook_Third_Z`,
  `Z_M_Father_Generic`, `Ch_Gen_Rav_Z_F_Reg_Third`); its baseline will
  hold that failure until its world list is revisited.
  `check_survivor_look.py` also fails on main before its five-death part
  ("the enemy manager never entered Stress").

- **2026-10-14 — CP26 fixed (the lead's second round).** Since the opening
  work, every Safe House tool run started a new game, so M01's
  `LD_MissionObj_SEQ_M01` sequence 16 ('cine rebirth', `Test_AlwaysTrue`)
  moved the player start and switched `CineEVT_RTC_Rebirth_FirstSurvival` on,
  whose frame 193 teleported the player into the bed, whatever `--start`
  said (`pistol_body` fired from the bed). The event has no `m_Save`; the
  wake-up is decided by that sequence, which a save made after it records
  (`details` bit 1, `0x101C0190` / `0x10248CA0`; a port bed save after the
  opening holds sequences 0 and 16 of `DAD02311`). Tool runs now begin with
  the new profile holding that record for map 1 (and `loadedMapId` 1, under
  which the objects read their records before `MapOverwriter` publishes the
  map), plus `CineEVT_RTC_SafeHouse_M01_BOB` done (`m_Save`; the tools hand
  out the Browning without John Doe, and its start test is that item).
  `--opening` / `--play-opening` keep the opening: the Nightmare cases,
  `flow_session`, `flow_seq_safehouse`, the Safe House dialogues,
  `video_intro_text` and the two runs of `check_rebirth_wake.py`. Results
  over the 182 headless Safe House cases (109 with `--start`): none puts
  the player in the bed against its script any more (the current base: 119
  do). Against the pre-Codex baselines (`out/regress/base-20261009`) the
  feet rows are identical in 81 of the 109 `--start` cases and in all 70
  other non-opening ones; the 28 that differ have a zombie reaching the
  player (pushes, grabs, the finishing blows: at most 2.8 m in
  `zombie_fight`, 7 to 17 cm in the pistol-critical and scope cases), whose
  AI changed since; the shot/hit/paf line counts match but in 11 of those
  (one to three lines, `zombie_fight` 86 against 59). `pistol_body` fires
  its 5 shots from (3.99, 6.47) with the old views; all hit the roamer, its
  spread draws differing. `check_death.py`'s "zombie sounds over the Bink" window now
  starts at the rebirth's play state: the dead body no longer leaves the
  subway, and the zombies there may sound during the death screen, which
  doesn't pause the world.

- **2026-10-14 — CP29 fixed.** Found while fixing `check_survivor_look.py`:
  continuing a slot saved at a death in M01 played the rebirth film's
  wake-up and then the first survivor's wake-up again
  (`CineEVT_RTC_Rebirth_FirstSurvival`). Two causes, both in the sequencer
  records. (1) `Sequencer_LD::saveRecord` wrote a sequence's bit only when it
  was complete *and validated* (`+0x55`); `0x10248D30` tests `m_Save`
  (`+0x56`) and `m_SequenceComplete` (`+0x54`) alone, so a sequence
  `0x10248CA0` had restored complete lost its bit at the next save. (2) The
  save manager's in-memory nodes for byte arrays (`SequencerLD.details`,
  `PlayerManagerSave.characters`) had no element size, so the reflection
  view read them back as zeros: the rebirth's `treeRead` after the death's
  snapshot zeroed every sequence record (and the used-survivor list) before
  the save was written. A continue now plays only the film and its wake-up;
  the fall save holds `DAD02311`'s sequences 5, 16 and 17.

- **2026-10-14 — CP28 fixed.** No failing check sits in a baseline.
  `check_zombie_outfits.py`: a spawner makes its zombie only once the player
  is near it, so the nine whole-level states no longer reach the rare
  families. Four runs start next to spawners whose `m_FamilySet` (read from
  their reflected values) gives them: the Tower's `LD_SPW_Prison_001`
  (BeefEater only: `BeefEater_Z_Red`), the revisited Palace's
  `SPW_Zombi_Cuisine_Crawl($AFD)_0/_1` (Cook only), the Tower's
  `LD_SPW_Sleeper_Grille` (`Ch_Gen_Rav_Z_F_Reg_Third`) and Spitalfields'
  `CinePNJ_FATHER` (Father only). All twelve required families spawn and
  the per-outfit checks pass. `check_survivor_look.py`: the slot it
  continues was saved at a death, so the continue plays the rebirth film
  and its wake-up (zombies locked, the survivor walked out of the bed)
  before the chase; the chase step now moves the player before the roamer
  once the wake-up has put her in the bed and waits for the lock to end
  (Stress and the selected bank's anxious voice, both survivors). Two other
  expectations followed the traced behaviour: the infected corpse's part
  definitions name no garment sub-material (CP23, `cloth 00000000`), and
  the cinematic survivor keeps its own linked copy of the new survivor's
  head (`0x102D9470`, CP22), which the live-head counts now leave out. Both
  checks pass in full.

- **2026-10-14 — CP27 fixed (T133).** The DLL reads a player action through
  `0x10006980` (or its inline copies, `0x10197080`'s), whose check argument
  every caller passes as 1 (`0x100F3092`, `0x101615DE`…`0x10161A3F`, the
  wrapper `0x10007220`); with it the read returns nothing unless
  `0x10288D60` allows input. The port's action queries (`held`, `pressed`,
  `released`, `changed`, the set-1 `menuHeld` / `menuChanged` /
  `menuPressed` and `menuStick`) now all return nothing while a cinematic
  locks the inputs, so the weapon controller, the interactions, the torch,
  the scanner and the GamePad applications stop with the move and look.
  Check: a death and confirm, then F, Tab, LMB and R during the rebirth film
  and F again after the wake-up: before, the film's F switched the torch off
  (play frame 660); now the torch stays as it was through the film, and in
  both runs the F after the wake-up switches it on (frame 1980).

- **2026-10-14 — Claude: CP05's fade, CP07, CP14 and CP15 claimed** from main `b9cc4189`, with the
  menu audit's items (the shared input `0x10009A60`, the user's mouse, value-strip, banner and
  difficulty reports, the pause's flag `0x10`, the options' CREDITS row, the quit popup's pad Start,
  the start screen, the boot's tools-ABI uses). Spec: [gameplay/flow/front_end.md](gameplay/flow/front_end.md).
- **2026-10-14 — the menus follow the DLL's machine and input.** `rabbids/flow/main_menu/`: the
  menu object's two machines (`0x101A16C0`, `0x101A38E0`) with their states' handlers, one input
  (`0x10009A60` and its readers), one list builder (`0x100060C0` … `0x10006550`) and one popup
  event for every page. Checked with the `ui_menu_*` cases (wrap and clamp, held repeat, hover and
  value strip, scroll clicks, the pointer's flag); details in the commit.
- **2026-10-14 — CP14.** Retested on the `ui_menu_*` traces: the 0.7 s transition frame before
  each page change, the row and zone hit regions (`ui_menu_hover_value`), the brightness row's
  description (rank `0x46`, `0x101A9B00`) and the empty strip on Back (`0x10008740(-1)`, sent
  before the options list returns) match the DLL. Reproduced and fixed: `0x1018E490`'s display
  category clears `+0x1C`/`+0x1D` (antialiasing, VSync) while ours set VSync and wrote
  `antialiasing` as an integer; a new global (`-1`, all six categories) starts with VSync off and
  `PS4PrepperOnController` on (`ui_menu_display_default`). Not checked: the saved fullscreen in a
  windowed launch (the presentation call is traced, T115; the host window wasn't run).
- **2026-10-14 — CP07.** Reproduced headlessly: a `--wog` session's pause → QUIT → Yes crashed
  the headless mode (its rows read the gone player's DYN, a tool bug), and after the fix opened the start
  screen instead of the top list (the direct start, `0x1019CF30`, didn't run the menu's reset that
  spends its first one). The return's teardown also differed from `0x1019F710` / `0x1019F7F0`: no
  deferred pause, no dialogue end (`0x10298CC0`), the menu not closed and the menu's players set
  instead of all off; the HUD's reset (`0x1012DAD0`) stays T125. The retail boot's path (start
  screen → CAMPAIGN → new game → skip → Esc → QUIT → Yes → the top list → QUIT → Yes) reaches
  the display's quit (`ui_pause_quit_menu`, frame 733). The viewer's window wasn't run.
- **2026-10-14 — CP15.** On the traces (`video_front_end_start_music`, `ui_menu_slots_banner`,
  `ui_menu_credits_music`): the menu's start screen (state 5, `0x101AEB30`) shows "Press <8> to
  start" (rank `0x9D`) and starts `Mus_Gen_Menu_Screen_Start_Lp` at 6 (`0x101AF840`, item
  0); Enter plays `Menu_Butt_Start_Game` with the list's select cue at 30 (`0x101AF180`'s cue 1); a
  new game's confirm plays the loading bank's item 10 (`0xF` for Chicken: `0x10191F50`), heard as
  `Menu_Butt_Start_Campain` for both, and the music's stop ends it 17 frames later; CREDITS
  plays `Mus_Credits` and Back restores the loop. The game flow's own start screen with its
  "Ver. ----" line is unreachable on PC (known-bugs #130). What the original report's “doesn't
  prompt” meant wasn't stated; nothing further is invented for it.
- **2026-10-14 — CP05's fade traced.** The world's pause (`0x601720`) pauses SLib's level 0
  (`DAT_00D9CCAC` vt+`0x2C` → `0x5C4070`): default.cfg's `SND_FadeOutCurve[Pauselevel0]`
  (`0xB0D04267`) fades the non-exempt instances out, then they're held (`0x5C4440`, `0x5C3A00`…);
  sounds started meanwhile start held (`0x5C3860`); the unpause fades them back in over
  `SND_FadeInCurve[Pauselevel0]` (`0xB0D04268`, `0x5C4230`). Exempt: the resources whose flags have
  bit `0x8` (sets' `us_Flags`, scene mixes' tag 12). The engine doesn't pause SLib at all (world
  sounds go on under `Pause.smx`), which is the reported difference; building it needs the site
  where the level's fade (`+0x7C`) reaches the voices, not found in the set instance's update.

- **2026-10-14 — CP30 fixed.** The play update (`0x1019EFF0`) reads the
  pause keys and the focus-loss pause only when the player manager's
  `0x10288D00` allows it: in multiplayer always, else with no cinematic
  locking the players (`0x10288DF0`) or the inputs (`0x10288D60`) and none
  playing (`+0x518`'s `+0xF5`). The port admitted Esc whenever the play state
  ran (T117, now narrowed to `0x102AA5C0`). Check: a death and confirm, Esc
  twice under the rebirth film (play frames 702, 803) does nothing; Esc after
  the wake-up pauses (event `0xD` at 2105). `ui_pause_navigation` and
  `ui_pause_sounds` are identical with and without the gate.

- **2026-10-14 — `flow_nightmare_run` rescheduled (tools).** Since CP10
  registered `Exec_StartPlayerAction`, reaching the shaft's top (teleport 7,
  frame 420) starts the scripted action 505 (behaviour `0x23`, frames
  422–1058; the weapon raise `0x48` to 1155; the fall cinematic's cue, see
  the next entry: an earlier version of this entry said 504, which is
  `SEQ_AnimBegin`'s, at the intro's end). Its root motion carries the
  player down the shaft (feet z 0.7 → −29.75 by frame 560). The case's
  teleport 8 at frame 480 put the player at the bottom while the action still
  ran, and he fell through the floor (z −46.4 at 540). The route now waits for
  the action and goes on from teleport 8 at 20 s; E and the title's stand-in
  move 12 s later with it. Checked against main's base: every teleport point
  is the same (0.000 m apart). The sequences, missions and level change are
  the same; at arrival there are two new lines, the camera bit and the player
  zombie, which `flow_area_nightmare` also has. M01's first dialogue is reached
  (900 frames after E, was 700). The exit now runs as in
  `flow_area_nightmare`: fade 281 frames after E, level change 243 after the
  switch, where the old schedule had 63 (not traced).
- **2026-10-15 — CP07 in the live window.** The user's live test (play → pause → QUIT) froze the
  camera on the game's spot over the menu, and the menu's QUIT did nothing. Reproduced offscreen
  with the window's own update (`ZOMBI --front-end-play`, new): in `--play` the viewer took its
  camera only from a live player, keeping the last one after the return to the front end, and only
  the plain boot's branch honoured the display's quit (`0x6D8DD0`). Both branches now show the views
  manager's camera when there's no player (the outgame's) and quit on the display's request
  (`ui_pause_quit_play`). The plain boot's path was already right on the same harness.

- **2026-10-14 — the Nightmare's shaft fall: `Exec_ForcePlayerDyn`.** The fall
  is `CineEVT_RTC_MNm__M01_Nightmare_Fall` (kind 1, priority 2, m_LockInputs,
  m_HideHUD, m_HideCrosshair). Its start test is the player's pivot in
  `LD_entre_teleport`; its start exec is `Exec_ForcePlayerDyn(0)` and its stop
  exec `Exec_ForcePlayerDyn(1)`. The `.tre`'s trigger cues are:
  - frame 0: `Exec_Teleporter(Cine_Teleport_in)` (with orientation, zero
    speed), `Exec_StartPlayerAction(0, 505)` and
    `Exec_TeleportObjectToPlayerBone(CINEVFX_Falling_Dust)`;
  - frame 615: `Exec_Teleporter(Cine_Teleport_out)`;
  - track 0 ends at 619.

  `Exec_ForcePlayerDyn` (`0x1001B6D0` → `0x1001FE40`) wasn't registered, so the
  player's DYN stayed on under the scripted fall. It is now. It takes player
  0's puppet (`+0xBC`, vt+`0x94(0)`) and that puppet's steering (vt+`0xD4`,
  `0x1007EF50`: `+0x304`), then sets control bit 0 (`+0x1AC`) for
  m_ForceTo 0 and clears it otherwise. Any control bit switches the DYN's
  apply off and moves the object by the steering's velocity
  (`0x1027FB50`), as the ladder's bit 2 does. So during the fall only action
  505's root motion and the two teleports place the player, wherever the fall
  began. `Exec_TeleportObjectToPlayerBone` (the dust) stays unregistered.

  Check: `check_nightmare_shaft.py` (regress `nightmare_shaft`) runs two
  approaches with no teleport near the shaft:
  - the ladder, CROUCH IN, forward into the drop;
  - from the duct's platform, forward and right.

  Each run has one action from `Cine_Teleport_in` and ends standing at
  `Cine_Teleport_out` (−2.61, −25.75, −29.40), walking again, with no death.
  The ladder run then takes the route to the airlock, and E opens it.

  The user's two live outcomes weren't reproduced headlessly. Main's build
  ends standing at the bottom at 10, 20, 30, 60 and 144 fps, with the DYN on
  as well.
  - The door that wouldn't open is the New Game path. There the M00 objects
    are taken in before the session kit (`_kit_interne`'s AI manager and
    entity manager, T10): a door's `Entity::zd_Init` (`0x1025CAA0`) finds no
    entity manager, so it never queues its spawn and never applies, updates
    or lists itself. `--front-end-opening-probe` shows no doors and no EXIT
    prompt at the airlock, on main too.
- **2026-10-15 — the world pause built (CP05, and the live report's loading sounds).** The user: after
  New Game and a skipped intro, M00's horde scream had already played (during the video, with the
  worker's load) and the survivor was silent. The silence was the host's kit taking (a5e8cfa8). The
  scream: the loading pauses the world, which in the exe holds what the commit starts and the end of
  loading's reinit releases it (0x601720 -> 0xC31AA0 -> 0x5C4070 / 0x5C3860, 0x601880 -> 0x5C3E60);
  the engine had no SLib pause. Built (snd::System::worldPause / worldReinit); checked by
  video_loading_sounds, skip and natural end.
- **2026-10-15 — CP02 checked (Claude, polish pass).** Starting commit `2e5e421a`. The darkness is
  data: `CineEVT_M01_LumOff` (`SafeHouse_M01_GenOn_CINE.wor`, kind 0, not saved) starts while
  `GPE_Generator`'s custom bits are 0 and its SCR tracks clear `OBJ_ControlRenderSet` on its
  targets (lights, neons, flares); `CineEVT_M01_GenOn` turns them back on after the generator. A render-control trace
  (the headless mode) showed the same targets switched off on the direct start, M00's airlock (`--opening`)
  and the fresh New Game (`--front-end-opening-probe`), nothing switching them back before the
  generator, the Pad's pickup switching only `LD_OMNI_PrepperPAD` off, and the generator turning them
  on; the viewer's live loop through M00's airlock (synchronous and `--front-end-play-async`) renders
  the room as the direct start does. A view at the retail
  reference's place before the survival kit (`references/reference-photos/safehouse.png`) matches it;
  without `LumOff` (`--play-obj-apply CineEVT_M01_LumOff,0`) the restroom sign, the monitors and the
  workbench's light show. Not reproduced, so nothing mirrored. The opening probe had gone stale: the
  wake-up's input lock (`0x10288D60`, CP27) runs to about frame 10180, so its Pad press at 10030 did
  nothing; it presses at 10200 now, then uses the generator once its objective is active and checks
  the lights before and 600 frames after. New cases `front_opening_generator`,
  `safehouse_generator_off`; each identical on a second run. "Workbench exit" and the fast-travel door
  weren't named more precisely in the report: the workbench's pickup changes only the Pad's own light,
  and the travel advertising's glows (`VFX_Advertising_Travel`) are among `LumOff`'s targets.
- **2026-10-15 — CP02 fixed (Claude, polish pass).** The user's retail screenshots of the arrival from
  the Nightmare (`safehouse_arrival_wake_retail.webp`, `…_workbench_retail.webp`) show the room pitch
  dark before the generator, the torch's beam the only light; the reference checked before
  (`safehouse.png`) is of a later state. Reproduced on the New Game path (M00's airlock through the
  live loop, `--front-end-play`): the room's lightmaps lit. Traced: `CineEVT_M01_LumOff.tre` has two
  type-7 parameter tracks besides its SCR tracks, on the event's object 0 (`rdp_MSafeHouseRo.obj`),
  modifier class 40 rank 0, params `0x6E` and `0x71` at 0 (`0x83C3F0` → `0x6FE970` → vt+`0x80`,
  the RDP's `0x7AA910`: the settings' `+0xB0` and `+0xBC`); those are the precomputed light's factors
  for lightmap groups 0 and 3 (`0x48A200`), which the view's settings blend with the colours
  (`0x6AA330`, `0x6A98B0`), which `0x529FF0` hands each render instance by its group (the `.vii`'s
  `+0x10D`, or its SH cloud's) and `0x5AF630` multiplies its lightmap's scale and offset or SH by.
  The engine had no parameter tracks, no object RDP modifiers and skipped the four floats. Mirrored
  (T170); the arrival now renders dark with the torch lighting the room, as the screenshots. New case
  `safehouse_arrival_dark`; the Safe House renders before the generator go dark.
- **2026-10-15 — CP08 (Claude, polish pass).** The M00 exit's video is `CineEvt_TITRE` (`REBIRTH_Total.wor`,
  kind 1, locks, hides the HUD), applied by `LD_SEQ_Mission_00` 1 when the airlock door opens; its stop
  switches the door's `SynchroLoading` on, which loads M01 in mode 6 a second later. Its tracks:
  `TITRE_ZombiU.PC.bik` (139 frames at 30 fps, **no audio track**), the `SMX_CINE.smx` snapshot, two
  trigger tracks (`Exec_SetGameInPause` on at frame 0 and off at 283; `Exec_StartFade` way 2, 0.2 s,
  black, at 264) and two script tracks. So the world is paused under the title (the world's sounds
  held: CP05's SLib world pause) and the screen goes black at its end. The black wasn't drawn:
  `Exec_StartFade` was a note, the engine had no render-parameter world modifiers to switch and no
  timed cross-fades. Built (`b857693d`: the RDP blocks and the cross-fades; then the SFX manager's
  fade `0x1028E960`, its reset's black `0x1028E7F0`, the start state's fade in `0x1019D320`, the
  death exit's `0x1019EE40`, the activators' fades, FadeBlack off at the menu's start screen
  `0x101AEB30`): the title fades to black over 0.2 s with the `Map_FadeOut_Standard_ 2S` snapshot,
  stays black through the airlock's load (the SFX reset's black for mode 6), and M01's start
  fades in over 2 s into the first-survival wake-up (`fade_title_airlock`, the headless mode
  `--render-params`). The title's audio is the escape music: `SND_Music_Escape_Part2_Outro`
  (`rabbids::MusicPlayer`, started by `Test_PlayerTryToOpen` on the airlock door); no music player
  is built, so it's silent (handed to another agent). The "Loading" text over the black is the
  flow update's loading text (`0x101A0D00` → `0x101A4420`, the menu movie's
  `displayLoadingScreenEvent`), not mirrored yet (polish item 7).
- **2026-10-15 — the menu's start screen label after Pause → Quit (Claude, polish pass): not
  reproduced.** Seen earlier in a menu agent's own harness run (`--play`, worker loading), before the
  harness moved to the engine clock and the session kit came at the loading's request. On main
  `aa7697c4`: `ZOMBI --wog M01M02_SafeHouseRoomSASS --play --front-end-play` (Esc, QUIT, Yes),
  synchronous and `--front-end-play-async`, with the window's wall-clock frame times
  (`--front-end-play-wall-dt`), a render every frame and the pointer over the start screen's button.
  Every run sends `displayStartScreenEvent` show then hide in the same frame (`--front-end-play-fire`);
  that is the DLL's own order (the menu's reset `0x101AFF50` starts its machine, whose start screen
  `0x101AEB30` always sends the show, then dispatches 6, which hides it). "Press [ENTER] to start" fades
  out over about 15 frames and the top menu is clean (`ui_pause_quit_play`; `zd_fire --run HUD_MENU`
  with both events in one frame ends with nothing drawn). Nothing changed; a live screenshot would
  reopen it.
- **2026-10-15 — the loading text (Claude, polish item 7).** The game flow's update now sends its
  loading, saving and debug pages' screens to the menu movie (`0x101A0D00`'s text part, `0x101A4420`,
  `0x101A48B0`, `0x101A6BC0`): the M00 exit's airlock load gets `displayLoadingScreenEvent(1, 0,
  "Loading...", 0)` at its loading's end and the full-screen variant 1.5 s later, then the hide once
  the set-up starts (ZOMBI's `--front-end-play-fire`). The movie's title sits under an empty mask
  sprite, which the engine's FIRe draws as hiding it, so it isn't seen yet; that and the full screen's
  view switch are deviation T168. The fades around the load were CP08's.
