# The game flow: status and retail checks

Part 6 of [../flow.md](../flow.md) (conventions there). The roadmap is
[../../roadmap.md](../../roadmap.md); this page indexes the flow specifications
and the retail observations still needed.

## 1. Current status

The flow, streaming, missions, death/rebirth, native saves, front end and Bink
playback are implemented. Weather and Front Gates thunder run through the
shipped data and SCR rules. The maintainer reports campaign play through **M13,
Save the Girl** (2026-11-06); this is live progression, not a complete-game
verification claim. Remaining host differences and unreached paths are in
[../../deviations.md](../../deviations.md).

## 2. Packages and specifications

| Package | Implemented path | Specification / remaining scope |
|---|---|---|
| 1. Universe and play flow | Universe update (`0x1018F770`), loading/setup/play states, world pause/reinit | [campaign.md](campaign.md), [streaming.md](streaming.md); T74/T80 document host loading representations |
| 2. Triggers and sequencers | Method binding (`0x102FE760`), execution (`0x102FE8D0`), sequencer machine (`0x102488C0`) and bypass replay | [scripts.md](scripts.md) §§2–3; unknown methods remain unbound |
| 3. Missions and objectives | Activation/validation/chaining, inventory predicates, HUD recap (`0x102E8B50`, `0x102E71B0`) | [scripts.md](scripts.md) §4, [../mission_recap.md](../mission_recap.md) |
| 4. Area changes | SynchroLoading (`0x101B46E0`), shortcuts (`0x10217C30`), snapshots and loading cinematics | [streaming.md](streaming.md) §4, [macro_map.md](macro_map.md) §5 |
| 5. Area streaming | DynLoading (`0x101B13F0`), retained-world set, sectors/nav/sound sources and waiting doors | [streaming.md](streaming.md) §3, [../../gpe/doors.md](../../gpe/doors.md); prefetch remains a host gap |
| 6. Mission methods | Shipped reached methods are registered by their owning classes | [scripts.md](scripts.md), [dialogues.md](dialogues.md), [tutorials.md](tutorials.md); the first-time item lines are mirrored ([dialogues.md](dialogues.md) 8.3); M14 confiscation/recovery is implemented ([../inventory.md](../inventory.md) §13) |
| 7. Death and rebirth | Death screen, bookkeeping (`0x101A03E0`), next DNA (`0x102D8FB0`), wake-up, former-survivor zombie/loot and identity | [death.md](death.md); retained limitations are T88/T100 and the specific later entries |
| 8. Saves | SaveManager snapshots (`0x101C0020`), registered PC reflection streams, world records, asynchronous native file jobs and restore hooks | [saves.md](saves.md); T86 retired, native transport/migration differences are T276 |
| 9. Front end | Boot/menu, save selection, options, pause and return to menu | [campaign.md](campaign.md) §2, [../../formats/video.md](../../formats/video.md); remaining presentation/retail comparisons stay there |
| 10. Cinematics | ActivatorEvent, EVE/RTC tracks and the exe's Bink call layer backed by a pinned minimal FFmpeg build | [../../formats/video.md](../../formats/video.md); video data is decoded at runtime, never committed |
| 11. Later mission methods | Movers, Sondra, helicopter, C4 walls, mounted weapons, letters, jammer and scanner interactions are implemented for traced paths | [scripts.md](scripts.md); later-mission end-to-end coverage is incomplete |
| 12. SCR | All 159 opcode words found in shipped streams have evaluator cases; raw-stock natives, EFF and reached 2D STR paths run | [scripts.md](scripts.md) §6; T107–T109 retain host aliasing/class lookup, wrap/3D/other viewport text and retail coverage gaps |
| 13. End game | Ending/credits/M17 flow and Survival rule paths | [campaign.md](campaign.md) §4, [death.md](death.md) §7; retail end-to-end checks remain below |

## 3. Retail checks

Code/data establish the paths above. These observations still need a matching
retail run; do not infer them from a host fixture:

- **End game:** both endings with/without item 522 (code and data say: the film's
  stop list snapshots, marks the profile finished and goes to the main menu, whose slot then reads
  "Game completed" or, with the death video, "game is over"; no credits follow, [campaign](campaign.md) 4);
  the credits' end (by the movie's `CreditsFinished` plus the clock countdown or Return / keypad
  Enter / pad A, nothing else, [campaign](campaign.md) 4): in retail press Esc on the credits and
  see that, as the code says, only Return or A leaves; the Tower helicopter in M17 (does it appear when the
  player leaves the sewer, with its rotor sound at the same moment, or is it already parked in view on
  arrival and silent for a while: note the place, and whether you came by a new game's route or a
  Continue; the host shows it parked at (−193, −60, 1.7) with its rotor kit within a second of an
  airlock load that keeps the Tower's worlds, because the world's reinit gives the objects their file's
  flags back while the retained script keeps its place, [campaign](campaign.md) 4: take such an airlock
  in M10 or M17 and look at that roof from the beach); death after the credits and the M14 arena's church wake-up (checked by `circus_campaign`; the stale teleport track is disabled, retired #205).
- **Saving/loading:** quit just after an airlock without sleeping, continue from
  a bed or death, and compare loading/ellipse/rebirth films and prompts. A retail
  STMF header/payload sample would check cross-reader compatibility; no game
  save belongs in the repository.
- **Survivors:** compare the first six lives' outfits, names and voices and the
  former survivor's body/loot, including deaths in prohibited water/zones.
- **Opening:** objective/banner lifetime before and after acquiring the bag;
  Safe House objective lights; the two possibly lost Prepper lines (#101) and
  tutorials that remain visible (#105).
- **Shortcuts:** first-use presentation from either side and the PC E-mashing
  gauge's decay speed. E is confirmed by the maintainer and traced through action
  `0x103`; its binding is not an open question.
- **Shelter wake-up:** Prepper dialogue after sleeping/continuing at Front Gates,
  bunker and Gas Station shelters (original bug #204).
- **Pause and menus:** Esc with the backpack open (the code says it closes the backpack and
  does not pause; the next press pauses, T117); in the menus, whether keys other than Return, Esc, the
  arrows and Delete (W/S/A/D, Space, Q, E) move or confirm (T122: the controller's keyboard
  bindings are untraced); the saving screen's look at a bed save (1.5 s, "Saving...", T168).
- **SCR:** Front Gates flash/sound timing and exit/re-entry against retail,
  plus reached scripts in later missions beyond the live progression above.

## 4. Open trace questions

- Unreached SCR/native paths and remaining host representations (T107–T109).
- ~~Sequencer bypass replay details at `0x10248610`, `0x1024E330`, `0x1014D960`~~
  traced (disassembly of `0x10248CA0`, 2026-11-11, [scripts.md](scripts.md) §3) and checked on a
  sequence's own `m_Skip` (`sequencer_bypass`).
- Unused checkpoint/reload paths (`Exec_ReloadWorldBeforeDying`) and credits'
  countdown against `GF+0x94`, as marked in the respective specifications.
- Exact retail save interoperability and platform storage/service behavior
  beyond the native host's traced record producers (T276).
