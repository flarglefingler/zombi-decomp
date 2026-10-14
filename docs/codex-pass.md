# Codex pass: front end and playable opening

Temporary checklist, started 2026-10-13 from main `ed7c1f30`. Owner: Codex.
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
| [x] | Shipped cross cursor (`cdb43b01`) and PC row hit regions (`ba99b454`). | Cursor exists; distortion and live hit accuracy remain open. |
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
| CP04 | Open | **Pause mouse capture/background:** trace PC presentation; release cursor for navigation, draw the background, restore capture on resume. |
| CP05 | Open | **Pause/options audio:** verify options and unpause/back cues, snapshots and fades. The user hears an abrupt stop; change only what binary/data evidence establishes. |
| CP06 | Open | **Cursor distortion:** trace draw order versus refraction/chromatic aberration; verify pointer and hover/click targets remain aligned in menus and inventory. |
| CP07 | Open | **Quit to menu breaks menu/Quit:** trace session teardown/outgame reload; verify play → menu → desktop. |
| CP08 | Open | **M00 exit video audio/loading:** trace separate sound tracks, world sound gating, black/loading text and M01 handoff. |
| CP09 | **In progress — Codex** | **Area door camera softlock:** trace loading cinematic, skip prompt, completion and skip; verify Safe House→Brick Lane reaches controllable play. |
| CP10 | Open | **Bed wake-up:** trace camera, skeleton/root motion and visibility; complete sleep/wake must end outside the bed with movement restored. |
| CP11 | Open | **Survivor introduction:** trace name/time-alive presentation and show it at the original wake/rebirth point. |
| CP12 | Open | **Gameplay beneath loading/rebirth video:** verify world, actor and sound gates on Continue and death-screen confirm through video end/skip. Intro-specific skip does not close this. |
| CP13 | Open — verify implementation | **Death screen:** check recap delay, numbers, confirmation, rebirth and no-save/Survival paths against DLL/data; capture actual presentation. |
| CP14 | Open — verify implementation | **Settings/menu details:** retest selection fade before panel change, hit regions, brightness helper text, stale percentage after Back, saved fullscreen at launch and vsync. Split any reproduced failures in this log. |
| CP15 | Open — verify implementation | **Start/menu audio and prompts:** immediate music, Enter cue, start/continue zombie cue and required prompts. Original report ended at “Menu also doesn't prompt”; exact missing prompt was unspecified. |
| CP16 | Open | **John Doe backpack cinematic:** verify survivor/bag visibility and animation for the full handover, beyond the inventory result. |
| CP17 | Open | **General EVE reinit (T121):** trace reset versus Nightmare mission-trigger ordering. Event-wide reset suppressed mission 19 objective 1 and was removed from the intro fix. |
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
