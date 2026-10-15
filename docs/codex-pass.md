# Codex pass: front end and playable opening

Temporary checklist, started 2026-10-13 from main `ed7c1f30`. Owner: Codex; the front end and pause items (CP05's fade, CP07, CP14, CP15) handed to Claude on 2026-10-14 while Codex is offline.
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
| CP02 | Open | **Safe House starts lit:** fresh New Game through M00→M01; verify initial generator/light state, generator activation, workbench exit and fast-travel door lighting. |
| CP03 | Open | **John Doe missing/misplaced:** trace initialization, placed transform, animation and activation; verify he stays wedged in the shutter, wakes for the bat and is hittable. |
| CP04 | **Fixed — Codex, 2026-10-13** | **Pause mouse capture/background:** in-session FIRe background flag, released host pointer and `BasicGlobal` font initialization (`0x1018DF00`). User confirms background and pointer movement; the plus glyph is verified in the pause render. Resume restores capture. |
| CP05 | **Cues fixed — Codex; fade traced, not built — Claude (2026-10-14)** | **Pause/options audio:** shared in-session bank routing and navigation/confirm/adjust/back/unpause calls are restored (`0x100099F0`, `0x101AD0E0`). Snapshot entry/exit remains wired. The world's pause fade is SLib's level-0 pause (the curves `0xB0D04267` / `0xB0D04268`, the non-exempt instances held at its end): traced in [formats/sound.md](formats/sound.md), The world's pause; not in the engine (where the fade level is applied isn't found yet). |
| CP06 | **Fixed — Codex, 2026-10-13** | **Cursor distortion:** 2D STR now follows the EXE's final batch flush after post/FIRe (`0x48E0D0` / `0x48DF00` / `0x47F5E0`). Left/centre/right glyph geometry is stable; mouse hover/click and backpack regressions are unchanged. Broader live hit accuracy remains CP14. See [formats/video.md](formats/video.md#decoder-and-render-paths). |
| CP07 | **Fixed — Claude, 2026-10-14** (the windowed viewer not run) | **Quit to menu breaks menu/Quit:** the return (`0x1E`, `0x1019F710` / `0x1019F7F0`) now ends the dialogues, closes the menu and turns FIRe's players off as the DLL does; the direct start spends the menu's first reset (`0x1019CF30`), so its return opens the top list; zd_player no longer crashes on the rows after the player is gone. Play → menu → Quit: `ui_pause_quit_menu`. See the log. |
| CP08 | Open | **M00 exit video audio/loading:** trace separate sound tracks, world sound gating, black/loading text and M01 handoff. |
| CP09 | **Fixed — Codex, 2026-10-13** | **Area door camera softlock:** instantiate the kit's loading cinematic (`0x1019D830`) and rewind retained EVE tracks (`0x6DFF10` → `0x6FF5E0`). Both Safe House/Brick Lane directions play and skip, a return trip restarts the movie, natural completion works, and walking moves the player camera afterward. See [gameplay/flow/streaming.md](gameplay/flow/streaming.md#area-door-cinematic-verification-cp09-2026-10-13). Kit loading remains T10; the cancel call site remains T121. |
| CP10 | Open | **Bed wake-up:** trace camera, skeleton/root motion and visibility; complete sleep/wake must end outside the bed with movement restored. |
| CP11 | Open | **Survivor introduction:** trace name/time-alive presentation and show it at the original wake/rebirth point. |
| CP12 | Open | **Gameplay beneath loading/rebirth video:** verify world, actor and sound gates on Continue and death-screen confirm through video end/skip. Intro-specific skip does not close this. |
| CP13 | Open — verify implementation | **Death screen:** check recap delay, numbers, confirmation, rebirth and no-save/Survival paths against DLL/data; capture actual presentation. |
| CP14 | **Fixed — Claude, 2026-10-14** (live window check of the launch presentation left) | **Settings/menu details:** the selection's transition before a page change (`+0x21C`/`+0x220`, 0.7 s, `0x101AFAD0`), the rows' hit regions (`0x10006CC0`) and the brightness row's text (rank `0x46`, as `0x101A9B00`) follow the DLL; Back empties the value strip (`0x10008740(-1)`); the display's DEFAULT and a new global's defaults now clear vsync and antialiasing (`0x1018E490` category 2; antialiasing was written as an integer into its bool). The launch's saved fullscreen goes through the universe's presentation (T115). See the log. |
| CP15 | **Verified — Claude, 2026-10-14** (the unspecified prompt left as reported) | **Start/menu audio and prompts:** the boot now reaches the menu's own start screen (state 5): its music at once, its "Press <8> to start" prompt (rank `0x9D`), its Enter cue; a slot's start plays the loading bank's item 10 (`0xF` for Chicken); the credits swap the music. Original report ended at “Menu also doesn't prompt”; exact missing prompt was unspecified. See the log. |
| CP16 | Open | **John Doe backpack cinematic:** verify survivor/bag visibility and animation for the full handover, beyond the inventory result. |
| CP17 | **Resolved with CP09** | **General EVE reinit (T121):** the traced reset is required for repeated loading movies. The extended Nightmare check proves mission 19 objective 1 validates after the reset wake-up releases the world (frame 713, previously 431), then mission 1 objective 1 activates. The earlier short check mistook a delay for suppression. This closes the reinit portion of T121; its cancel call-site inference stays open. |
| CP18 | Open — original task | **Remaining packages 9–10:** finish unverified cinematic consumers and end-to-end video routes, Uplay Rewards and credits animation in [roadmap.md](roadmap.md) and the video spec. |
| CP19 | Open — original task | **One ZOMBI executable:** viewer/play app plus headless mode, separate dev tools, migrated regression/editor commands/docs; identical output required (roadmap item). |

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
  zd_player (its rows read the gone player's DYN, a tool bug), and after the fix opened the start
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
