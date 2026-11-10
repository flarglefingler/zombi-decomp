# The game flow: the campaign's structure

Part 1 of [../flow.md](../flow.md) (conventions there). The boot, the gamecode's game flow, a new game, the missions in order with the level states and maps they use, and the end.

## 1. The boot [V `0x45B830`]

The exe builds its own command line, `/linfsz Data /nocpp` (so the SCR scripts run interpreted, scripts.md 6), opens the BigFile, reads `default.cfg` (`E11B27E3`: `AI_UniverseData = 0x5ad000c9`, the universe's `.ai`; `SCR_GlobalLibrary = 0x60003b66`, `Global Library.grp`; `ProjectID = RABBIDS`), creates the renderer, loads the AI libraries (`rabbids_Library_start`, [../../recon.md](../../recon.md)) and processes the config, which makes the universe's AI model ("Universe script model is invalid." if not). It loads a level state only when one was given (`DAT_00D9D408`, "Loading wog/wol %#x...", `0x610FA0`); retail gives none, so **everything after the boot is the gamecode's**.

The universe (`rabbids::Universe`, registration `0x1018F890`, 0x113C bytes; constructor `0x1018F370`, vtable `0x103351E8`) is the one AI model of the whole session. Its values (`rabbids_Universe.reflx`) are the save manager's default profiles (saves.md 2), the loading manager's rebirth states (death.md 3), `m_IntroCine` (`CineEVT_INTRO.obj` `9CD00C15`), `m_LoadingCine` (`CineEVT_BK_Loading.obj` `87D13618`), `m_MinimumSavingDisplayDuration` 1.5 s, the cheats (all off), and the debug mission list (`m_missionList`, 26 `{m_wogKey, m_wogName}`, and `m_missionListKey` = `Missions.txt` `0C000725`, the same 26 states as text: a developer's level select, not reached in retail [I: no caller traced]). Its init (vt+`0x14`, `0x1018F740`) starts the save manager (`0x101BCE60`) and the game flow (`0x101A0870`); its update (vt+`0x1C`, `0x1018F770`), every frame, runs the game flow (`0x101A0D00`), the loading manager (`0x101B24C0`) and the save manager (`0x101C0280`), in that order.

## 2. The game flow (`GF`, `0x1019B040`) [V]

A hierarchical state machine (the gamecode's, as the zombies' controllers: `0x10013D80` adds a state {id, parent, enter, exit, update}, `0x10013F00` a transition {state, target, event, guard}; `0x100144C0` posts an event, `0x100144F0` dispatches it at once, `0x10014800` updates). States and roles; a role in plain text is read from its handlers, "[I]" from its place in the machine only:

| State | Parent | Enter / exit / update | Role |
|---|---|---|---|
| 4 | – | | the root |
| 5 | 4 | `0x1019E540` / `0x1019E550` / – | outgame (the front end) |
| 6 | 5 | – | the boot screens [I] |
| 7 | 6 | – / – / `0x1019D290` | after the EXE's BootSequence, posts event 6 → 8 unless `GF+0x84` bit `0x400` holds it |
| 8 | 6 | `0x1019D6B0` / – / `0x1019D6A0` | loads the outgame state (`LM` request of `_kit_outgame.wog` `44D02A7F`, the loading manager's `m_OutgameWog`, mode 1); event 7 → 9 |
| 9 | 6 | `0x1019D2F0` / – / `0x1019D2B0` | its entry posts the save manager's event 6 (`0x101BCAC0`: its machine 5 → 6, the profiles' listing); waits for the boot sequence (`bootEnvironment::Interface` vt+`0x38`) and the save manager (`0x101BD0E0` not busy), then event `0x19`: → `0xB` while the save manager's machine is in its state 6 (`0x1019F660` → `0x101BD090`, its normal course on PC: the menu's own start screen follows, [front_end.md](front_end.md)), else → `0xA` |
| `0xA` | 6 | `0x1019F530` / `0x1019F610` / `0x1019F440` | the game flow's start screen (`displayStartScreenEvent`, the version line "Ver. ----" (ai::EngineInterface vt+`0x70`), "Save disabled…" on the debug display); its input passes a zero timer, so it never posts `0x19` ([../../known-bugs.md](../../known-bugs.md) #130); event `0x19` → `0xB` |

The menu object (`GF+0xCC`) runs its own machine: its start screen (state 5), top menu, options, save slots and pause list ([front_end.md](front_end.md)).
| `0xB` | 5 | `0x1019E270` / `0x1019E290` / `0x1019E0E0` | the main menu (`0x101A16C0`'s menu object at `GF+0xCC`, its pages `0x101A79A0`…): a choice sets `GF+0xDC` (0 new game, 1 continue, 2 a dead survivor's continue: `1 + 0x101BD1A0`), `GF+0xB0` (the state to load, the menu's `+0xA8`) and posts 9 |
| `0xC` | 4 | `0x1019E490` / `0x1019E4A0` / – | a session's set-up [I] |
| `0xD` | `0xC` | `0x1019E040` / `0x1019E0B0` / `0x1019DB90` | **loading**: the world paused (`WOR_PauseApply`), the state `GF+0xB0` preloaded then requested with the session's extra kits (the survivor's character and voice kits, streaming.md 4) once the loader is free; done when loaded and the save manager is idle; event `0xA` → `0x10` |
| `0xE` | `0xD` | `0x1019D7B0` / `0x1019D7F0` / `0x1019D710` | loading **under a cinematic** (from the main menu with the guard `0x1019D150`: not multiplayer, not the menu's `+0xB4` (only the developers' level list sets it, `0x101AC930` → `0x101AFEE0`), and a new game or a save without a new character (`SM+0xB00`, `0x101BD1A0`), else the menu goes to `0xD` with no cinematic (`0x1019B040`'s next transition); the action `0x1019D8D0`: `m_IntroCine` for a new game, else `m_LoadingCine`; from a session (guard `0x1019D0D0`: modes 3–5, player 0 alive) the action `0x1019D830`: the game manager's `m_EllipseList`, streaming.md 4); its object applied, "press to continue" when loaded and the cinematic's `m_UserCanSkip`; a press or the cinematic's end posts `0x19` → `0xF` The cinematic starts in the same frame as the load: the transition enters `0xD` (`0x1019E040`: the state's preload asked of the loader) then `0xE` (`0x1019D7B0`: the cinematic applied), and the loader works on its own thread, so the video plays while the state loads (the live window's worker likewise, T80) |
| `0xF` | `0xD` | `0x1019DAE0` / `0x1019DB40` / `0x1019DA00` | the end of loading: "LOADING..." (debug text), then the save's restore (`0x101BE4F0`), event `0xA`, `WOR_Reinit` |
| `0x10` | `0xC` | `0x1019E370` / `0x1019E470` / `0x1019E2A0` | set-up: the rebirth rule (`GF+0xE0`: 4 when `GF+0xDC` is 7, `0x44` in Survival mode), the players' controls, the HUD (`0x1012F690`, [../../formats/fire.md](../../formats/fire.md) 7.1); after 1 s event `0xB` → `0x13` |
| `0x11` | `0xC` | `0x1019CF30` / – / `0x1019CEC0` | the direct start (a state given at boot): FIRe's players off, a new game's profile (`0x101BB750`), the main menu's reset without its start (`0x101AFF50(0)`, which spends its first reset: a later return to the menu opens the top list) and close, the loaded state as `GF+0xB0`, event 9 → `0xD` |
| `0x12` | 4 | `0x1019D1A0` / `0x1019D1C0` / – | in session |
| `0x13` | `0x12` | `0x1019D320` / – / `0x1019D310` | the start: each player placed at the level manager's player spawn (the state's `MapOverwriter_PlayerStart`, streaming.md 5), its name copied, a 2 s fade in from black (the SFX manager's, [../../formats/postprocess.md](../../formats/postprocess.md), The fades) in multiplayer or for any load but a new game's; event `0xC` → `0x14` |
| `0x14` | `0x12` | `0x1019F280` / – / `0x1019EFF0` | **play** (`GF+0x84` bit 5 set; the HUD's update, the menu's overlays, the pause on Esc, pad Start or focus loss: [front_end.md](front_end.md) 6) |
| `0x15` | `0x12` | `0x1019EF20` / `0x1019EF80` / `0x1019EEE0` | pause menu: Esc or pad Start from play (`0x1019EFF0`) saves the FIRe mask, shows players 7/8, sets `GF+0x84` bit 4 (the dialogue manager's gate, `0x102992D0`; `0x101A0370` clears it) and pauses the world; the menu state `0x1F` (`0x101ACF90` / `0x101ACFF0` / `0x101ACF40`) lists Resume, Options and Quit (`0x101B03E0`). `0x101A0290` plays item 5 of the game manager's `m_IngameMenuSoundBank` (`+0x3FC`, helper `+0x470`); unless its tracked list is playing it then starts tracked item 10, the shipped `Pause.smx` snapshot. `0x101A0370` stops that tracked list on resume. A Safe House `--sound` probe prints `Menu_Butt_PressPause.set` and `snapshot Pause.smx` at pause frame 62. Menu cues use the in-session bank via `0x100099F0`; `0x101AD0E0` plays item 0 for navigation, 2 for selection/Resume and 3 for Esc. The abrupt world-audio fade comparison remains open ([../../formats/video.md](../../formats/video.md), Pause/Options cues). Resume posts `0x13`; confirmed Quit posts `0x14` and loads `_kit_outgame.wog` through `0x1E`. The cinematic availability gate remains [I] (T117). |
| `0x16` | `0x12` | `0x1019D010` / `0x1019D060` / `0x1019CFE0` | the backpack / GamePad pause [I] (its exit unpauses the world) |
| `0x17` | `0x12` | `0x1019CFC0` / `0x1019CFD0` / `0x1019CFA0` | another in-game menu [I] |
| `0x18` | `0x12` | – / – / `0x1019F890` | [I] |
| `0x19` | `0x12` | `0x1019F6C0` / `0x1019F6F0` / `0x1019F680` | the online / system overlay [I] (`UbiServicesInterface`) |
| `0x1A` | `0x12` | – / `0x1019E860` / – | the end of a life |
| `0x1B` | `0x1A` | `0x1019EB40` / `0x1019EE40` / `0x1019E870` | **the death screen** (death.md 1) |
| `0x1C` | `0x1A` | `0x1019E6B0` / `0x1019E7F0` / `0x1019E560` | **the credits** (`displayCreditsEvent`, 4) |
| `0x1D` | `0x12` | `0x1019E500` / – / `0x1019E4B0` | multiplayer's end of round [I] |
| `0x1E` | 4 | `0x1019F710` / `0x1019F7F0` / `0x1019D6A0` | back to the front end: the loading flag and texts, the world paused, `_kit_outgame.wog` requested (mode 1, which unloads the session), the dialogues ended (`0x10298CC0`); done when loaded and the save manager is idle (`0x1019F950`), event 7 → `0xB`; its exit closes the menu (`0x101A6B30`), resets the game manager's HUD (`0x1012DAD0`, T125), unpauses the world and turns every FIRe player off (`0x1019F8E0`) for the main menu's reset to turn its own on |
| `0x1F` | 4 | – | none: a step out of `0x11` so that it can be entered again [I] |

Transitions (state, event → target, guard): (4, `0x16` → `0x11`), (4, `0x17` → `0x1F`), (7, 6 → 8), (8, 7 → 9), (9, `0x19` → `0xB` if `0x1019F660`, else → `0xA`), (`0xA`, `0x19` → `0xB`), (`0xB`, 9 → `0xE` if `0x1019D150`: single player, else → `0xD`), (`0xB`, `0x12` → `0x19`), (`0xC`, `0x18` → 8), (`0xD`, `0xA` → `0x10`), (`0xE`, `0x19` → `0xF`), (`0x10`, `0xB` → `0x13`), (`0x11`, 9 → `0xD`), (`0x12`, 9 → `0xE` if `0x1019D830`, else → `0xD`), (`0x12`, `0x18` → 8 if `0x1019F3C0`), (`0x12`, `0x1B` → `0x1C`), (`0x12`, `0x15` → `0x1B`), (`0x12`, `0x11` → `0x18`), (`0x13`, `0xC` → `0x14`), (`0x14`, `0xD` / `0xE` / `0xF` / `0x12` → `0x15` / `0x16` / `0x17` / `0x19`), (`0x15`, `0x13` → `0x14`), (`0x15`, `0xE` → `0x16`), (`0x15`, `0x12` → `0x19`), (`0x16`, `0x13` → `0x14`), (`0x17`, `0x10` → `0x14`), (`0x19`, `0x13` → `0x14`), (`0x19`, `0x1C` → `0xB`), (`0x19`, `0xD` → `0x15`), (`0x1A`, `0x1A` → `0x1D`), (`0x14` / `0x15` / `0x16` / `0x17` / `0x18` / `0x1A` / `0x1D`, `0x14` → `0x1E` if `0x1019F3C0`), (`0x1E`, 7 → `0xB`).

The events the rest of the game posts: **9** a level change (`0x101A0C00(state, map, mode, post)`: `GF+0xDC` = mode, `GF+0xB0` = the state, `GF+0xA8` = the map; called by `SynchroLoading` `0x101B46E0` with mode 5, or 6 when its `m_NoEllipseCine` is set, the GamePad map's travel through a shortcut (`rabbids::APPMacroMap`'s update `0x10217C30`) with mode 3 and `Exec_ReloadWorldBeforeDying` `0x10021DE0` with mode 4; `0x101A0C70` for the rebirth, mode 2); **`0x15`** death (`Exec_GameOver` `0x1019F8B0` posts it; the player's death reaches state `0x1B` the same way); **`0x1B`** the credits (`Exec_LaunchCredits` `0x10020F00`, which also sets `GF+0x84` bit `0x8000`); **`0x14`** back to the front end (`0x101A0760`, after `Exec_SaveAndGoToMainMenu` `0x10022080` or a game over). **`0x16`, the direct start**, is posted by the reset of `_kit_interne`'s AI manager (`rabbids::AIManager` vt+`0x10`, `0x10285070` → the universe's `0x1018F7E0` → `0x1019CAC0`): when its world loads without the game flow having asked (`GF+0x84` bit 8, set by the loading states, clear), the loading manager takes the exe's current state (`0x101B1E50`, `loading::Interface` vt+`0x20`) and the flow posts `0x17` (out of `0x11` if it's active) then `0x16` (into `0x11`). So a state loaded at boot (or by a tool's `--wog`) starts a session by itself. The initial state of a retail boot isn't read [I: the root's first child, 5, so the logos 7].

**In the engine** ([plan.md](plan.md) 2, package 1): the machine as built here, with a single-player session's handlers (`0xC`, `0xD`, `0xF`, `0x10`, `0x11`, `0x12`, `0x13`, `0x14`); a tool's `--wog` boot goes through the direct start. The no-state probe follows 7 → 8 → 9 → B: state 7 posts event 6 at `0x1019D290`, state 8 clears the session kits and requests the reflected `m_OutgameWog` in mode 1 at `0x1019D6B0`, then `0x1019D6A0` → `0x1019F950` posts event 7 when the load and save requests are idle. State 9's `0x1019D2B0` waits on the EXE boot-sequence interface's vt+`0x38` (`0xB95950`) and the save manager, then posts `0x19`, which the save manager's state-6 guard sends to B (T123): B's entry resets and starts the menu, whose first start is its start screen (state 5, `0x101AEB30`: `displayStartScreenEvent` on players 8 and 7 with the menu bank's rank `0x9D`, "Press <8> to start", and the menu music); its input (`0x101AE920`) leaves it on Return, a click or the pad's Start or A. `ZOMBI --headless <Data> --front-end-probe` loads `_kit_outgame.wog`, reaches B's start screen and the top menu on Return. State A (the game flow's own start screen, `0x1019F530` / `0x1019F440`) is reached only without that guard and can't be left (#130). The B menu controller, save operation and live viewer handoff now use this path (deviations.md T74).

The `--front-end-opening-probe` follows the same path through New Game, the intro, the M00 exit, the Safe House workbench and the generator (regress `front_opening_generator`). It uses isolated save data and no sound. The M00 door requested `M01M02_SafeHouseRoomSASS` at frame 9529, and the first Safe House objective activated at frame 9936. The wake-up's activator locks the actions (`0x10288D60`) until about frame 10180, so the probe picks the workbench's item 521 at frame 10200: Pad level 2 at frame 10201; the Prepper Pad became available, the objective validated, and the Prepper's explanation and the generator objective (frame 10628) followed. The probe then uses `GPE_Generator` (frame 10688; the objective validated at 10690) and checks three of the lights the generator's events switch (`OMNI($680)`, `selfIllum($680)`, `LT_Ceiling_off`): off (the unlit ceiling shown) from the arrival until the generator, as `CineEVT_M01_LumOff` leaves them, and on 600 frames after it, as `CineEVT_M01_GenOn` does ([scripts.md](scripts.md) 4). This distinguishes the opening's streaming path from the Pad-level omission in `0x10249EC0` ([../inventory.md](../inventory.md)).

The live menu now uses this path. The menu's ready-state entry (`0x101AC6CC`) calls `0x1019CDE0` to make the player before posting event 9; without it the M00 load could not leave state `0x10`. The outgame-to-M00 host commit retains `MAP_kit`'s `_kit_fixe` managers and releases the old cinematic camera before unloading its owner (T116). A full, unskipped headless new game went 7 → 8 → 9 → A → B → E → F → 10 → 13 → 14 (now 9 → B) and reaches M00 play at frame 8917 (60 Hz; intro track 0 runs for about 146 s). The menu transition sends `displaySoloMultiEvent` with its transition flag, then waits the DLL's 0.7 s (`0x101ADD70`, `0x101AFAD0`) before drawing the selected page; `0x101A9BF0` switches the brightness illustration only on its selected row and clears the scrollbar event on return.

`GF` fields used here: `+0x14` a life has ended (set by the death's bookkeeping, `0x101A03E0`), `+0x84` flags (bit 3 the outro, bit 4, bit 5 in play, bit 6 multiplayer, bit 8 loading, bit `0x8000` the credits after the ending), `+0xA8` / `+0xAC` the current map (an enum ref of the map ids, streaming.md 5), `+0xB0` the state to load, `+0xB4` the rebirth map override, `+0xBC` its states by mission, `+0xD8` a flag of the load, `+0xDC` the load's mode (0 a new game, 1 continue, 2 rebirth, 3 a shortcut, 4 a reload before dying, 5 an airlock, 6 an airlock without the "ellipse" cinematic, 7 the post-credits M17), `+0xE0` the rebirth rule (death.md 2), `+0xE8` / `+0xEC` the death's trigger list (`SpecificRebirthRule`'s `m_ExecutionTriggers`), `+0xCC` the menu.

## 3. A new game and the missions in order

**New game** [V `0x101A79A0`]: the main menu's popup confirms, the menu sets the state to load to `M00_Nightmare.wog` (`ADD199BF`, the menu's `0x101AFEE0(key, 0x68…)`), picks the save slot (`0x101BCAD0`) and posts 9; `0xB` → `0xE` loads it under `m_IntroCine` with `GF+0xDC` = 0. The profile is the universe's `m_DefaultProfile` (`0x101BB750`: no weapon, the torch; John Doe's zombie in the Safe House, [../firearms.md](../firearms.md) 2.3).

**The missions** are the mission manager's (`Mng_Mission.obj` `m_missions`, 22 entries; scripts.md 5). The order is the scripts': each mission's sequencers activate and validate its objectives, and a validated mission whose `m_nextMissionEnumID` is set activates that one (scripts.md 5.2). The table is in play order; "states" are the level-state families (`.wog` name prefix, count) the mission's streaming and airlock entries pick (streaming.md 2), "maps" the map ids (1 Safe House, 2 Buckingham front, 3 Nursery, 4 Gas station, 5 Brick Lane market, 6 Church, 7 Ravens Flat, 8 Buckingham bunker, 9 Palace, 10 Tower; from the worlds' `MapOverwriter`s), objectives counted from the data [V data]:

| # | Mission (`m_name`) | States | Maps | Objectives | Next | Driven by (main sequencers) |
|---|---|---|---|---|---|---|
| 19 | Intro | `M00_Nightmare` (1) | (its own) | 1 (reach the door) | – | `LD_SEQ_Mission_00` (`MNightmare_N01_EscapePursuers_LD`); its airlock (`GPE_DoorSAS_Loading`, `SynchroLoading` with an always-true test) loads `M01M02_SafeHouseRoomSASS` |
| 1 | Get Prepared | `M01M02_…` (8) | 1 | 8 (the survivor kit, the generator, the brief, the previous tenant, the bat, the infected, the bug-out bag, back to the room) | 2 | `LD_MissionObj_SEQ_M01` (`MSafeHouseRo_M01a_ActivateLights_LD`), `SEQ_Walkthrough_Mission_01` |
| 2 | HACK CCTV | `M02_…` (9), back to `M03M04_…` | 5, 1 | 11 | 3 | `LD_MissionObj_SEQ_M02` and `…_M02_LATER` (Safe House), 7 sequencers of `MBrkLnSM_M02_HackSMcams_LD` |
| 3 | Defend Safehouse | `M03M04_…` (10) | 1 | 2 (the brief, the horde) | – | `LD_MISSION_OBJECTIF_SEQ_M03_ALTER` (`MSafeHouseRo_M03_ResistHorde_LD`), which also starts mission 4 |
| 4 | Breach Bunker | `M04M05_…` (19) | 2, 8 | 7 | 5 | `SEQ_Ld_Scripte_Mission_Manager` (`MBukPa_M04M05_LD`); SCR `SCR_MBukF_M04_Rules` |
| 5 | Scavenge Bunker | `M05_…` (16) | 8 | 1 | 6 | `SEQ_M05` (`MBukPaBH_M05_BreachBunkerToLoot_LD`) |
| 6 | Meet Doc | `M06_…` (26) | 8, 9 | 8 | – | `SEQ_Mission_06` (Palace), `SEQ_M06_Retour_Labo` (bunker); SCR `DialogDocM06` |
| 8 | Find Book 2 | `M08_…` (43) | 5, 7, 8 | 6 | – | `MBrkLnRF_M08_RavensFlat_LD`'s and `MBrkLnSM_M08_RavensFlat_LD`'s sequencers, `SEQ_M08` (bunker); SCR lift (`SCR_Elevator_Rules`) |
| 18 | Collect 7 Letters | `M09_…` (10: the Safe House) | 1, then everywhere | 10 | – | `LD_Mission_SEQ_M99_M09` (`MSafeHouseSu_M09_FindAmmo_LD`), `LD_Seq_COmmon` (Safe House), `SEQSAV_M99` (bunker); started 76 s after mission 8's last objective (`SEQSAV_M99`, the doctor in the bunker); the letters lie in every area, so it runs alongside the rest |
| 9 | Raid Camp | `M09M10_…` (21) | 2 | 5 | 10 | `LD_SEQ_Mission_Manager` (`MBukPa_M09_M10_LD`), `LD_Mission_SEQ_M99_M09` |
| 10 | Call for Evac | `M10_…` (10) | 10 | 12 | – | `SEQ_Mission` (`MThaTo_M10_CallForEvac_LD`); SCR `M10_Evac`, `M10_Dialog`, `M10_Labyrinth`, `M10_Traitor`, `M10_Persistance` |
| 11 | Refuel Generator | `M11_…` (38) | 1, 5, 4 | 7 | – | `LD_MISSION_M11_OBJECTIF_SEQ_*` (Safe House), `SEQ_Mission11_13` (gas station), `MBrkLnSM_M11_BringFuel_LD`'s |
| 12 | Find Medecine | `M12_…` (7) | 3 | 4 | – | `SEQ_Mission_Nursery` (`M12_LD`); SCR `SCR_Mission01_B2`, `SCR_Checkpoint`, thunder |
| 13 | Save the girl | `M13_…` (11) | 1, 6 | 3 | 14 | `LD_MISSION_OBJECTIF_SEQ` (`MSafeHouseSu_M13_SaveTheGirl_LD`) |
| 14 | Survive arena | `M14_…` (10) | 6 | 2 | – | `SEQ_Mission_14`, `SEQ_Validate_M14_Obj01` (`MBrkLnCh_M14_SaveYourArse_LD`) |
| 15 | Retrieve Panacea | `M15_…` (62) | 1, 2, 9, 8 | 8 | 16 | `LD_SEQ_Mission_Manager` (`MBukPa_M15_ChaseTheDoc_LD`), `SEQ_Mission_15` (Palace), `SEQSAV_M15` (bunker); SCR `Jammer Random`, `DialDocRecorder` |
| 16 | Load out | `M16_…` (12) | 1 | 2 (collect the gear, escape) | 17 | `LD_MissionObj_SEQ` (`MSafeHouseSu_M16_EscapeHome_LD`), `SEQ_LD_Mission16_SAS1..3` |
| 17 | Evacuate London | `M17_…` (10) | 10 | 2 (the tower, the helicopter) | – | `MThaTo_M17_RunToEvac_LD`'s (`SEQ_Dialog_Final`, `SEQ_Dialog_Death`); SCR `SCR_M17_Dialog`, `SCR_M17_Evac_Final` |

Between missions the areas load their **`REVISIT_…` states** (169: `REVISIT_` 35, `REVISIT_DAY_` 58, `REVISIT_NIGHT_` 76): the same areas without a mission, the day versions up to mission 11's third objective and the night versions from there on (the entries' missions, streaming.md 2). 323 states are mission states (`M00` 1, `M01M02` 8, `M02` 9, `M03M04` 10, `M04M05` 19, `M05` 16, `M06` 26, `M08` 43, `M09` 10, `M09M10` 21, `M10` 10, `M11` 38, `M12` 7, `M13` 11, `M14` 10, `M15` 62, `M16` 12, `M17` 10).

**Mission 7** ("Secure safehouse": rush home, close three shutters, kill everything) has no level state and nothing activates it: four "mission manager" sequencers (M04–M05, M09–M10, M15, the gas station's revisit debug one) validate it in silence along with 19, 3 and 4 [V data]. A cut mission; the `M07` name prefix doesn't exist. **Missions 20–22** ("Explore Buckingham", "Find medicine for Vikram", "Escape the Palace": demo builds' missions, objective texts 3–11 and 420–423) have no script reference [V data]. The mission manager's three other lists (`13C091F8`: "FPP", "Nintendo 2 : Nursery", "E3 2012") are earlier builds' missions, unread [I: no reader traced].

## 4. The end [V data, code]

- **M16** (Load out): leaving the Safe House by one of the subway's airlock exits with objective 1 done validates objective 2 and applies `CineEVT_BK_PrepperEnd` (`SEQ_LD_Mission16_SAS1..3`, `MSafeHouseSu_TopoSAS1..3_LD`). That `rabbids::ActivatorEvent` (in `CineBK_PrepperEnd.wor`, nested in every Safe House state through `SafeHouse_Common.wog`) plays the Prepper's ending and, when it stops, runs `Exec_LaunchCredits`: `GF+0x84` |= `0x8000`, event `0x1B` → state `0x1C`, **the credits**.
- **The credits** (`0x1019E6B0`): `displayCreditsEvent` to FIRe's players 7 and 8, the world paused. Their update (`0x1019E560`) ends on a confirm, or by itself once the movie has sent its `CreditsFinished` fscommand and a countdown has run out (500 minus `GF+0x94`, which is the flow's clock since the session began, not since the credits: the port preserves that clock subtraction); then, with `0x8000`: the save's snapshot (`0x101C0020`), `GF+0xDC` = 7, and **`M17_TowerSAS1.wog`** (`ADD19E04`, map 10) loaded through event 9. Without it (credits from elsewhere) back to the front end (`0x101A0760`).

Credits are implemented in `game_flow_credits.cpp`: `0x1019E6B0` shows players 7/8, switches
music (`0x101AB600`) and pauses world level 0; `0x1019E7F0` hides both, restores music and
unpauses. `Exec_LaunchCredits` (`0x1001B8E0` → `0x10020F00`) is registered and sets the ending
flag before posting 0x1B. `credits_campaign` runs both shipped language branches to their own
completion, checks Survival confirm-to-menu, then plays the Prepper ending through its stop
trigger and confirms credits into `ADD19E04`, map 10, mode 7. Visual retail comparison remains open.

**The credits' skip [V `0x1019E560`, `0x101A13A0`].** The state reads exactly three inputs and nothing else: the menu's confirm on any connected pad that is in use (`0x101A13A0(1)`: io vt+`0x2C`, `+0x64`, `+0xA4(pad, 1)`, which is A), keyboard slot `0x65` (Return) and slot `99` (`0x63`, the keypad's Enter; the slot table `0x10355000`). Esc, Space and a pad's B or Start do nothing in this state (the menu overlay update after them, `0x101B0190`, reads no input), although the movie's own prompt shows the BACK button (`HUD_MENU.feu`'s `mc_MenuChoose.displayCredits(1, "4", <menu text 0x52>)`, which glyphs `_controls[4]`). A confirm leaves at once, whether or not the roll has finished; without a confirm the state leaves by itself 500 minus `GF+0x94` after `CreditsFinished`. `credits_campaign` checks that Return and a pad's A end it and that Esc, Space, B and Start don't. The roll's labels and logos are attached by `LaunchNextEntry` (a `setInterval` timer) and moved by `FireTween`s whose first value is applied in the update that made them ([../../formats/fire.md](../../formats/fire.md), Tween order in an update); the host had applied it one update late, drawing each new clip for one frame at the container's top (`_y` 0), which is the reported "pop".

- **M17** (Evacuate London) is played with `GF+0xE0` = 4 (set-up `0x1019E370`: `GF+0xDC` 7), whose bit 0 is clear: **no rebirth**, a death there is the end (death.md 2). `SEQ_Dialog_Death` plays the end video `CineEVT_BK_FinalEVAC_EndVideo` when the player's health reaches 0 (`Test_PlayerHealthRatio` `m_HealthRatio` 0, mirrored since 2026-11-10: both of its sequences fire on a death without the panacea, the first alone with it; `script_methods` checks the firing and the film's start) (a dialogue line by whether the inventory holds item 522); at the helicopter `SEQ_Dialog_Final` plays `CineEVT_Outro_EvacFinal` ("Success End" with item 522, "Fail End" without). Both cinematics' stop runs **`Exec_SaveAndGoToMainMenu`** (`0x10022080`: the snapshot, the profile marked over `0x101BFB60(0)`, a save request `0x101BE7D0`, then `0x101A0760`: event `0x14` → state `0x1E` → the main menu). Item 522 is the panacea [I: its name; M15 "Retrieve Panacea"].

**The order of the ending [V code, data].** The credits come **before** M17, not after the helicopter: M16's Prepper film stops, `Exec_LaunchCredits` (credits, `GF+0x84` bit `0x8000`), the credits' end or confirm snapshots and loads `M17_TowerSAS1` in mode 7 (`0x1019E560`), M17 is played with no rebirth, and at the helicopter `SEQ_Dialog_Final` applies `CineEVT_Outro_EvacFinal` (or, on death, `SEQ_Dialog_Death` applies `CineEVT_BK_FinalEVAC_EndVideo`). Each of those event lists plays the same Bink (`FinalEvac.PC.bik`, [../../formats/video.md](../../formats/video.md)) and, when it stops, runs `Exec_SaveAndGoToMainMenu` (`0x1001BBB0` → `0x10022080`). Nothing after that posts `0x1B` (the credits state) or sets bit `0x8000`: the end of the film is **save, then the main menu**, and the credits don't follow. In `0x10022080`:

1. if no life has ended (`GF+0x14` clear, the success ending and a death-less fail ending): the snapshot (`0x101C0020`), the profile marked over (`0x101BFB60(0)`: `SM+0xAFC`, the profile's `gameover`; unlike the death's `(1)` it counts no death and leaves the health, so the slot is not `dead`) and the save request (`0x101BE7D0`, `SM+0xEC8`). With a life ended (rule 4's death, whose bookkeeping `0x101A03E0` already did all three) it does none of these;
2. the statistics for the local players that have an actor (`0x102DB660`): `0x1019A960(1)` unless Easy (the Rendezvous leaderboard and notification, only while the UbiServices session is connected, `DAT_10396E44 +0x34 == 1`) and `0x1019A780(1)`, whose body (`0x1000FC80`) is a bare return, so the "Uplay end-game state" is a no-op on PC. Not delivered here (T128);
3. `0x101A0760`: event `0x14` → state `0x1E` (the front end's load; [front_end.md](front_end.md)) → state `0xB`, the main menu, whose reset opens the top list.

The menu then reads the slot's `ProfileInfo` (`0x101BF100`): `gameover` is set and `dead` is whether the saved health is 0 (`main_menu_slots.cpp`), so choosing the slot asks "This game has been completed" (`0x103`) after a success or fail ending reached with health, and "This game is over" (`0x106`) after the death ending; either asks whether to erase it for a new game. There is no continue. The engine mirrors this in `game_flow_ending.cpp` (`zd_GameFlow::saveAndGoToMainMenu`) and `trigger_exec_events.cpp`; `credits_campaign` and `ending_campaign` check it ([ending checks](#the-ending-checks)). Retail check: plan.md 3, item 1.

### The ending checks

`ending_campaign` (`tools/check_ending.py`) applies each ending cinematic in `M17_TowerCastleInteriortoTowerEXT` at 1 s and runs it out: `CineEVT_Outro_EvacFinal` saves at frame 2471 (the 41 s film), `CineEVT_BK_FinalEVAC_EndVideo` at 1500; each logs the snapshot, `ending: profile marked game over`, event `0x14`, state `0x1E` and the main menu (`0xB`), never state `0x1C`, and leaves `ZombiU_info_0` and `ZombiU_data_0` with `gameover` 1, `dead` 0 and no death counted. The front end started on that save folder shows slot 0 as "Game completed" and asks "This game has been completed. Do you want to delete the previous save and start a new game?". It also checks the Tower helicopter below. `credits_campaign` runs the other half of the route headless: M16's Prepper film, the credits, a confirm, and the load of `M17_TowerSAS1` in mode 7 (rule 4).

**The helicopter [V host trace, retail open].** In every M10 and M17 Tower state the init track hides the aircraft and its parts (`Helico`, `Helice`, `Helico_RotorRear`, `LD_Helico_Light`, the four `VFX_SpotHelico_*`: applied 0, rendered 0 from frame 30; its ambient rotor kit is listed only at frame 0 while the track runs), also after the credits' mode-7 load. In M17 it shows when the player enters `LD_ZDE_Helico_M17` (−279, −79, −16): the rotor kit `GPE_Helicopter_Lp.set` starts the next frame and the aircraft is applied and rendered by the next 0.5 s sample (the check's 30-frame step), then it flies the `NET_Helico_xx` route (`Mission_Helico_Script`, `E42008F6`) from the sewer exit. The report that it is already there on arrival and silent for a long while was not reproduced; the script's own route timing and the kit's audibility are a retail check (plan.md 3).

**Open: an M17 level change crashes headless fixtures.** `--area-change` from any `M17_…` state, and so any airlock load after the credits' mode-7 load, stops in `rabbids::Entity::spawnCallback` (`entity.cpp:99`: the requesting entity's object is null when the entity manager runs the request's callback after the old world went) in every fixture tried (5 s and 95 s after the load, with and without the credits route); the same change in M10's states does not. The live route has reached the ending, so this is probably a fixture's mission state (M17 not active, pending spawner requests); it is not traced.

## 5. What a session loads besides the level states

Every state nests its region's Common group, which pulls `MAP_kit.wog` and about 30 `_kit_*` template worlds ([../../formats/world.md](../../formats/world.md), World groups); `_kit_interne` holds the managers (`Mng_Mission`, `Mng_Entity`, `Mng_Enemy`, `PlayerZombieSpawner`…) and `Dominapse_TrigTest` / `Dominapse_TrigExec`, `_kit_fixe` the player manager and `Triggers.obj` (`60006592`): the objects the `sharedLib::TriggerTest` / `TriggerExec` triggers name (`Triggers` in 3,144 of the sequencers' triggers, the `Dominapse_` ones in 338). The loading state adds the survivor's kits (streaming.md 4). `_kit_outgame.wog` (`44D02A7F`: 6 worlds in slot 0, 23 prefetched) is the front end's; going back to it drops the session's worlds.

## 6. Circus progression verification

[V DLL/data] `MBrkLnCh_M14_SaveYourArse_LD` drives M14's arena. `SEQ_Zone1_1ereVague`
confiscates inventory through `Exec_InventorySetNaked` (`0x101F6480`; [inventory](../inventory.md) §13).
`SEQ_Mission_14` sets special rebirth rule 1 (`0x10022910`), map 6 and
`M14_ChurchCircustoChurchCatacombs`; recovering the backpack cancels it (`0x1019CB80`).

The bus-side gate does not wait on Boris's dialogue. `ACT_LiftDoor_Stage2` waits for
Church_5 (`53D06101`), Church_7, Church_8 and Church_Explosif_1 to report dead/gone
(`Test_SpawnerTemplateStatusGet`, `0x1023D8F0`). It activates the closing dialogue and,
three seconds later, starts `AI_Mover_ExitZone1` (`0x101482A0`) and the next three spawners.
The mover raises `CG_FenceTowardsArena2` 4.5 metres at 0.5 m/s. The preceding sequencers
are `SEQ_Zone1_2emeVague` and `SEQ_Zone1_3emeVague`; all their authored enemies must die.

**The cages** [V exe/data]. Two systems raise them. `rabbids::AI_Mover` legs (`0x10149370`) move
`CG_FenceTowardsArena2` (+4.5 m), `CG_TheFuckingGrille` (+3), the two `CG_ZombiHauts_PlaqueMetal`
(−4.25), the final `CG_TheFuckingBackDoorGrille` (+4.5 over 15 s to `WP_Pose_FinalCageUp`), and in
the second area `CG_New_ZombiTiteCage` (+4.5) and `CG_Grille_Separative_2` (+3.5); with
`m_TranslationRotationObjToReach_Cycle` 0 they make one leg and stop (the engine already matched).
The zombie cages (`CG_TheCage`, `CG_New_ZombiCage_0/1/2/7`, both `CG_New_ZombiTiteCage`) are raised
4 m by kind-0 events instead (`CineEVT_RTC_Open_CG_*`, switched on by the wave sequencers while
`Exec_Move` stops the older mover): a type-23 track plays a 600-frame CINA on a `CineCage_Father`
and a type-20 snapshot copies it to the cage each frame. The nested list's time (`0x83AF50`) is
`(start / rate + cue time) × rate`, less the list's duration only while it passes it by more than
`0.0001`, then kept within `[0, duration]`; the animation track does the same (`0x841F30`). Until
2026-11-09 both took `fmod`: on a cue's last frame, as long as its list, the time wrapped to 0, the
father went back to its first key and the snapshot left the cage down for good.

**The button** [V DLL/exe/data]. Three seconds after the second area's waves, `SEQ_Zone2_2emeVague`
switches on `CineEVT_RTC_CBrkLnChurch_PrezButton` (kind 1, `m_LockInputs`; 171 frames at 60 a
second). Its trigger track calls `Exec_StartCinematicCamera` / `Exec_StopCinematicCamera` on
`CineCam_CBrkLnChurch_PrezButton`, a `rabbids::CAM_CinematicCamera` (focal 0.6:
[player](../../player.md), The cameras' classes), which its position and Euler tracks hold for 48
frames, move in on the button until frame 137 and hold. As a kind-1 event it applies
`CINE_FX_BackBorder.rdp` (`0x1014DA20`), the black bars ([postprocess](../../formats/postprocess.md),
The border). `m_HideHUD` is 0, so the HUD stays over the top bar. The class wasn't registered and the
border wasn't read or drawn: the view stayed the survivor's, without bars. The same two gaps hid the
camera and bars of the Bunker injection, the Ravens' flat's fall and the ending
(`CineEVT_Outro_EvacFinal`, kind 2, `CineCam_CThaToCI_TOWER_EvacFINAL`).

`circus_campaign` enters the arena, uses its pistol pickup, accelerates only the kills,
checks both areas' waves, measures the gate's full rise, plays Boris's gate-opening line
(`VO_ACT2_M14_FD_24_KINGB_MEG_0009713`), presses the final button and recovers the bag.
A second run without the scripted death checks the ending's voices: the outbreak event's two
`Exec_DialDirectPlay` lines (Tim's and Sarah's screams) overlap its cinematic lines
([dialogues](dialogues.md) 8).
It also checks that the route's eleven gates, plates and cages make their whole move and never come
back, that the view goes to the button's camera (its first and last positions, 36° field of view)
and returns, and the bars' block. `circus_button_presentation`
(`tools/check_circus_presentation.py`) stands in the second area's three trigger volumes for the
cages the route skips, and tests the bars' pixels and the lit button in the window's offscreen
render. Not compared with retail: the bars' exact height on screen and the HUD over the top bar.
Inventory removal/rebirth were missing and are now implemented. No wave condition was bypassed or changed.

**The gate stall (2026-11-09) [V exe/data].** It needs a death in the arena first. The wave zombies of
the raised rooms reach the floor by four one-way drop links that exist only while
`SEQ_ActivateAllNavlinks` has applied them ([zombies](../zombies.md) 6.2). The arena's rebirth keeps the
level state: `WOR_Reinit` unapplies the links' objects and re-initialises every AI modifier, whose init
(`0x7032B0` → `0x63EBC0`) restores its file apply flag, so the completed sequencer runs again. The host
kept the flag off: after the rebirth the links were never applied, `Church_7` and `Church_8` stayed in
their rooms and `ACT_LiftDoor_Stage2` waited for them. `circus_drop_rooms` checks every such spawner
on the first visit and after a rebirth, with no hit on the zombies it follows.

Retail check: die in the arena during the second or third wave, then play it again. Expected: the
cage, the confiscation and the first wave start over, and the zombies of the three raised rooms
drop into the arena as on the first visit.

Nightmare death-to-title and the dark Safe House are checked by `nightmare_death`
([death](death.md), Nightmare death route). Open follow-ups: ladder-knockout and
Nightmare-chute blackout/blur; John Doe returning after Supermarket/save-load. The scanner's retained
green corpse channels are original PC behavior ([known bug 216](../../known-bugs.md)); the
Nursery BOUH scanner presentation still needs a retail comparison ([zombie types](../zombie_types.md)).
