# Data censuses: what the shipped files use

Status: 2026-11-11 (audit batches B10, B10b and the world and loader rows, §7). The censuses answer, from the game's own data, which parts of the formats and which gamecode classes a level can reach. Every number below is printed by a program (`tools/level_scripts.py`, `tools/data_census.py`, `ZOMBI --headless --script-methods` / `--script-classes`, `zd_dump --check-edge-weights`), and `tools/check_data_census.py` (regress case `data_census`) asserts them, so a change to the data reading, the registrations or the engine's reading of the files that moves one fails the case until this page is updated.

```
python tools/level_scripts.py <Data> --methods --registered methods.txt --bindings --classes --registered-classes classes.txt
python tools/data_census.py <Data> animation modifiers zones fields movers skips scr
ZOMBI --headless <Data> --wog M00_Nightmare --script-methods > methods.txt      # the gamecode's registered methods
ZOMBI --headless <Data> --wog M00_Nightmare --script-classes > classes.txt      # ... and classes
```

## 1. Script methods and bindings

A trigger (`ai::Trigger`, [scripts](../gameplay/flow/scripts.md) 2) names a method by hash and a class (`m_classId`), and an object (`m_obj`, 0: the instance's own). The loader's lookup (`0x6DBA50`) finds the target's first AI modifier of that class, and the class registrator the method (`0x102FE760`). A trigger with no method is unbound (−2, never true and not counted by a sequencer's activation test).

| What | Count |
|---|---|
| Methods the data calls (AI instances' triggers and the event lists' type-21/22 cues) | **169**, in **6,600** calls (298 of them in event lists, 29 methods) |
| Methods the gamecode registers (`--script-methods`) | 225 (the two `AI_Mover` methods nothing calls, `Test_IsAtHalfCycle` and `Exec_HideObjectMover`, are registered since B10b, and the six pad methods nothing calls since 2026-11-11, 2.3) |
| **Called methods with no registration** | **0** (the 22 methods, 62 calls, of the 2026-11-10 audit are all registered now: scripts.md 3, Methods registered late) |
| Triggers whose target has an AI instance of exactly the trigger's class | 6,295 (AI instances) + 298 (event lists) |
| Triggers whose target is an instance of a class *derived* from the trigger's class (the registry's missing base-class walk, `0x6DADA0`, T108) | **0** |
| Triggers whose target has no AI instance at all | **7** |

The seven (original data faults, unbound in the exe too: a prefab model has no AI, only its placed copies do): `LD_MissionObj_SEQ_M02` (the Safe House's shutter objective: `Exec_UnlockAll` ×2, `Exec_OpenDoor`, `Exec_CloseDoor`, `Test_DoorIsOpened`) names `PFB_GPE_MetalShutterDoor`, whose placed copy is `PFB_GPE_MetalShutterDoor($ADD)`; `SND_Music_TensionChill_02` (`Test_DoorIsUnlocked`) and `SND_RumbleDesactivator` (`Test_DoorIsOpening`) name `PFB_GPE_Door_WoodCardLock_80` ([known bugs](../known-bugs.md) 232).

What this closes: SCR-01's list is empty; **T75's** remaining unbound methods (`Exec_DisplayText`, `Exec_SendPaf`, `Test_LockPickUnlockLevel`, `Test_EnterDoorPicking`, `Exec_SaveAndGoToMainMenu`, `Test_SoundSignal`) are registered; **T84's** unregistered `CallbackPaf`, `BeforeDestroy_InteractiveTemplate_CB`, `BeforeDestroy_CB` and `CB_SpawnedObjDestroyed` are named by no trigger (delegates the DLL wires by itself); **T175's** and **T283's** counts (29 music methods, 32 kit methods, 856 kit triggers) hold; the registry's lookup by exact class has no consumer in the data. The DLL's other methods nothing calls (`Exec_NavLinkEnableSwitch`, `Exec_SwitchLinkDirection`, `Test_IsEnable`, `Test_IsDisable`, `Test_IsNotJapanVersion`, …) stay unregistered and unreachable.

## 2. AI classes and modifier header bits

### 2.1 The AI classes the gamecode doesn't register

169 classes in 8,034 instances (6,493 objects, 553 level states that load the kit). A level object whose AI class the gamecode doesn't register isn't in the engine's world (T22): its visuals and zones are the scene's statics. **43 classes are unregistered** (the gamecode registers 136 classes, 7 more than when the audit began; 15 of them have no object in the data; `AIDirector` was registered 2026-11-12 for the start that reseeds the seeded generator, OT-0388, and `Section_LD` 2026-11-13 for the paths its start picks, OT-1207, and the aiming help manager and its helpers 2026-11-13 for the pad's look assist). Evidence for each: the DLL's registration (`0x1018D910`…), its vtable (the update `vt+0x1C`, the reset, init and start `vt+0x10..0x18`, and the AIRoot update's three calls `vt+0x48..0x50`, which `0x10251910` runs for a class that doesn't override the update), the objects' header apply bit (`0x63EBC0`: an unapplied instance's update never runs), the references to the objects, and the data's calls (§1).

**Registered by this audit** (reachable, with logic):

| Class | Objects (applied at load), level states | What the DLL does | Mirrored in |
|---|---|---|---|
| `rabbids::CheckPoint` | 140 (140), 335 | `0x10286F70`: each frame a game player's actor inside one of its object's applied zones makes the object the level manager's player spawn (`+0x94`; the flow places the players at it at a start, `0x1019D320`). Not a save | `Rabbids/Flow/LevelManager.cpp`; `ZD_CHECKPOINT_TRACE` |
| `rabbids::ProhibitedPlayerZombie` | 98 (98), 510 | its init adds the object to the game manager's list (`+0x4FC`, `0x10289200`), its destructor removes it (`0x10289830`); a death inside one of the zones puts the dead survivor's zombie, and the quest items it loses, at the zone's object (`0x10288EA0`, from the death bookkeeping `0x101A03E0`) | `Rabbids/Bunnies/Spawning/PlayerZombieSpawner.cpp`, `Managers/GameManager.cpp`, `Flow/GameFlow/GameFlowDeath.cpp` |
| `rabbids::SFX_MaterialSetup` | 16 (0), 120 | `0x1011ECE0`: every frame it switches the layers of the `.mat` entries of its object's visuals on or off (`MATANIM_SetInt 0x10000001`); the eight `Shelter_tapisSol*` rugs, unapplied at load, referenced by the shelters' sleep cinematics' event lists (18 `.eve`) | `Rabbids/Effects/SFXManager.cpp` |
| `rabbids::AIDirector` | 1 (1), 553 | the horde director of the Wii U build: `m_isActive` 0 in the instance and the class defaults, no pattern, no data caller of its `Test_AIDirector_*`, its update `0x1029FF80` returns unless an object is in the engine's list 2 (none of the 41,326 objects has the bit; the DLL never calls `OBJ_ListSet`). Its attach `0x102A05D0` stores it in the AI manager's `+0x60` and its start (vt+`0x48`, `0x1029F3C0`, the AI manager's init) reseeds the seeded generator with `MTH_IntRand(0, 100000)` | `Rabbids/Bunnies/Horde/AI_Horde.cpp` (attach and the reseed; zombies.md 3.4) |
| `rabbids::Section_LD` | 62 (62), 193 | a level-design section of the Revisit worlds (`MBrkLnCh_Revisit_DAYNIGHT_LD` 12 sections, `MBrkLnRF_Revisit_DAY_LD` 11, `MThaToBe_Revisit_DAYNIGHT_LD` 10, `MBrkLnSM_Revisit` 7, `Front_Revisit_LD` 6, `MBukPaPa_Revisit_DAYNIGHT_LD` 4, `BrkLnGS_A_Revisit_NIGHT_LD` 3, `BrkLnNur_Revisit_LD` 2) and of three story worlds (`MBrkLnRF_M08_RavensFlat_LD` 3, `MBrkLnCh_M13_SaveTheGirl_LD` 2, `MThaTo_M10_CallForEvac_LD` 2). Hash `0xC363BD6E`, size `0x150`, registration `0x10247710`, vtable `0x10344618` (the start `0x10247250` and the update `0x10247260` are code Ghidra's function list lacks: a jump to `0x10246DE0` and a body of its own). Its fields `Choice` (+0x30, class default 1), `Path_Forced_Id` (+0x34, 0), `m_Path_Display_DBG` (+0x38, 0) and `m_ListOfLD_Path` (+0x3C, `LD_Path` of 0x48 bytes: `m_Name`, `m_Mission_Autorised` (ids), `m_Objects`, `m_TrigExec`, `m_RandomObjects` of `LD_RandomObjects`: `m_MinMax` (two `ParamRandoms`, `m_NbMin` / `m_NbMax`, one per map type) and `m_ObjectsList`); `+0x4C` the chosen path and `+0x50` on a counter per path. **The start (`0x10246DE0`, OT-1207)**: with at least one path, `Choice` 1 picks at random (`MTH_IntRandSeed(0, n)`, the seeded generator the AI director reseeds) among the paths whose id list holds the AI director's dataset id (its `+0x418`, or `+0x41C` when the byte `+0x424` is set), `Choice` 3 takes `Path_Forced_Id` at most the last path, the other values (the two M10 sections' 2) none; the path applied (`0x10246F10`, with 1 for `Choice` 1, 0 for `Choice` 3) switches each of its `m_Objects` on (`OBJ_ControlApplySet` then `OBJ_ControlRenderSet`), runs each `m_TrigExec` trigger that has a method (`0x102FE8D0`), and for each random list draws how many of its objects to switch (the gamecode's 17-bit generator: `m_NbMin` + a draw modulo the span, for the pair of the game manager's `+0x34` map type, when `0 <= min <= max <= the list's size` and `0 < max`) and which (a draw each, the next place when taken, wrapping at that count, not at the list's size: known-bugs 251) and switches those. The dataset id is the highest-priority MapOverwriter's `m_Mission_Forced2` (-1 unless a world says otherwise: four of the 74 set 0), which its init gives the director (`0x1029F730`); all 55 sections with ids list `-1` (the Revisit worlds' 55; one path each), the other 7 an empty list (the story worlds'), so those choose nothing. The update `0x10247260` is the path display's debug (`m_Path_Display_DBG`: 0 in all 62). A section starts when its object applies: 48 of the 62 are on at the load (control flags `0xC55`), the 14 others (the story worlds' 7, `LD_Section_Revisit_Circus*` 4, `LD_Section_Revisit_Labyrinth` and `_Nurse`, `LD_Section_Speciaux`: `0xC51` / `0x20C51`) wait for a script, which is not traced here (a headless run applies them with `--obj-apply`). Measured with `ZD_SECTION_TRACE` (`tools/check_section_ld.py`): the supermarket's Revisit state starts 5 sections (7 objects switched on, all of them off before), the Gas Station's (map type 1) 3 (15 objects); the three story worlds' sections, applied by hand, choose nothing. All 193 states (the 14 that wait applied by hand): 927 starts, the dataset id -1 at every one, 826 chose a path and switched 1,729 objects on. Its one method, `Test_Section_LD_PathChosen` (`0x10246BE0`), is named by no trigger and not mirrored | `Rabbids/Gameplay/Traversal/` (`ZD_SECTION_TRACE`; `section_ld`, `tools/check_section_ld.py`); the director's dataset id `Rabbids/Bunnies/Horde/AI_Horde.cpp`, the map type `Managers/GameManager.h` |
| `rabbids::AimingHelper`, `rabbids::AimingHelpManager` | 4 (4), 1 (1), 553 | the aim assist's targets and manager ([firearms](../gameplay/firearms.md) 7.4, T64) | `Rabbids/Weapons/` (registered 2026-11-13 with the pad's look assist, [firearms](../gameplay/firearms.md) 7.4; the keyboard's strafe tracking acts on PC) |

**Not registered, and why that doesn't matter** (the 43):

| Class | Objects (applied), states | Evidence | Verdict |
|---|---|---|---|
| `AutoTestPathNode` | 21 (21), 3 | inert (no logic slot): the Nightmare's autotest nodes | developer data |
| `TextDisplayer` | 10 (2), 553 | update `0x1014FF10`: 3D or screen text (`m_Text`: "11 - presentation de Sondra"); eight are unapplied cinematic labels, the other two are `_textDisplayer.obj` (`BasicGlobal.m_TextDisplayer`) and M03's `LD_TextDisplayer($DAD)` | developer labels; retail check below |
| `SoundLimit` | 6 (6), 553 | inert (AIRoot's update; only `m_distance`, zombies.md 7) | no effect [V] |
| `CAM_DebugEntityCamera` | 1 (1), 552 | the debug camera's own update | developer tool |
| `DifficultyManager` | 1 (1), 553 | curves only; its consumers are the AI director | nothing in the campaign (zombies.md 7.5) |
| `ChillManager`, `CoverManager`, `TrapManager`, `ProjectilesEffectsManager`, `ZombiFriendManager` | 1 (1) each, 553 | managers of the kit: the chill sounds' (`SND_Chill_*` are kit sequencers), cover and trap systems of the Wii U build, friend zombies (`allowFriendZombies` is read by nothing offline, T93) | no data reader; the chill manager and its `Chill_Effect` are traced (sound audit SA-018, [sound_audit/dll-map.md](../sound_audit/dll-map.md)) and work only over the engine's object list 4, which no object is in; the rest has no data reader [I] |
| `RumbleManager` | 1 (1), 553 | the pad's rumble queue (`0x102BE6B0`), implemented under the player (`Rabbids/Player/PadRumble.h`, player.md The pad) | covered elsewhere |
| `Message`, `MessageManager` | 1 (1) each, 553 | the online message system | unreachable offline |
| `NetworkManager`, `OnlineNotificationManager`, `AsyncDownloadManager`, `LeaderboardManager`, `ScoreboardManager`, `TrackingManager`, `TrackingGlobalManager` | 1 (1) each, 553 | network, downloads, leaderboards, analytics | unreachable offline |
| `AppDRC`, `AppFPS`, `AppRadar`, `APPDefend`, `APPDoorHacking`, `APPOnline`, `APPPaintSpray`, `BonjourMadame`, `ControlTuner`, `DoorInteraction` | 1 (1) each, 552 | the Wii U GamePad's applications in `_kit_PC_weapons.wor`; the PC build's DRC manager opens the applications the engine mirrors (inventory, scanner, minimap, …); `DRC_AppDoorInteraction` is the one the door code asks for and the table's init never fills (`DoorBlocker.cpp`) | not opened by any shipped caller [I: the DRC manager's app table not enumerated] |
| `RTSPickableObject`, `Crystal`, `CrystalPuppet`, `CrateItem`, `EnergyItem`, `PlayerItemMineActor`, `PlayerItemMinePuppet`, `PlayerItemTurret`, `PlayerItemTurretPuppet`, `Puppet`, `Projectile_Fluide`, `REDGlobalManager`, `AI_Spawner_Multiple` | 35 (all applied), 552 | the real-time-strategy mode's objects (`_kit_RTS_Objects.wor`, `_kit_projectiles_effects.wor`, `GST_Spawner` in the kit): templates; nothing in a campaign level places a copy | unreachable [I: no data names them] |

**Objects of the unregistered classes** (marker sweep M032, 2026-11-24, `tools/level_scripts.py --inert`): 73 objects have only classes the gamecode does not register (38 classes; the other objects of these classes also carry a registered one and run). 57 of the 73 are named by nothing that can act on an object, 16 by reflected fields only (RTS, online and crystal classes that are never run, the four DRC applications by `Mng_DRC`, `LD_TextDisplayer($DAD)`, `_textDisplayer`, and the Safe House core actor by three trash-container callbacks). Seven carry a visual, a collision, a motion or a zone, all RTS puppets and crates. So no shipped script shows or moves an object the engine does not run; the world's selective loading (T22) stays as it is.

The remaining open row is the **retail check** for the `TextDisplayer` labels (are any shown in retail? the two applied ones are developer text), and the aim assist (B1).

### 2.2 The modifiers' initial apply and render bits

Every component class's init starts with `0x63EBC0` (37 callers in the exe, 7 vtables holding it as their init): the modifier's apply flag (`+0xC & 2`) from the header's bit 0 and its render flag (`& 8`) from bit 2. The census reads the header of every component file an object lists (`data_census.py modifiers`): the classes with files lacking a bit —

| Class | Files | No apply bit | No render bit | The engine |
|---|---|---|---|---|
| VII visual | 27,446 | 0 | 506 | reads bit 2 (scene.cpp, VisualModifier.cpp) |
| LIG light | 3,792 | 0 | 55 | reads bit 2 |
| PAR particles | 763 | 22 | 18 | reads both (Particles/ParticleModifier.cpp) |
| EVE events | 250 | 5 | 0 | reads both |
| ANI animation | 18 | 11 | 0 | reads bit 0 |
| COI collision | 2,029 | 8 | 0 | reads bit 0 (CollisionObject/CollisionModifier.cpp) |
| SKM sound kit | 2,023 | 1,291 | 3 | reads bit 0 (Sound/Snk) |
| RDP render parameters | 338 | 6 | 0 | reads bit 0 |
| LNS lens flare | 493 | 0 | 2 | reads bit 2 |
| AI | 8,034 | 202 | 0 | reads bit 0 |
| **ZDE zone** | 2,607 | **208** (the resource spawners' 203 zones, four hand-to-hand weapons', one lift's) | 0 | **read now**: the zone is active only when applied (`0x75DB20`) |
| **MTN motion** | 18,780 | **28** (22 zombie and survivor hats, the third-person capsules of three puppets, a chair, two ladders) | 0 | **read now**: the bodies' apply is off (`0x7503F0`) until the gamecode turns it on (the helmet's `OBJ_ControlApplySet`, `BunnyPuppet.cpp`) |
| **TRG trail** | 4 | **2** (`Projectile_Bullet.trg`, `Projectile_BulletShotGun.trg`: header `0x20`) | 2 | **read now**: the pistol's and shotgun's bullet trails are neither applied nor rendered (`0x761E10`: the item joins the update list only while the modifier applies); the M2 machine gun's and the Molotov's (`0x25`) are |
| Classes with every file applied and rendered | | 0 | 0 | SKL, TBL, NET, TXT, TSR, GFX, ACI, DYN, SNF, OCC, SNL, CAM, FIR, NMO, SSG, IGR |

Before this audit the engine started every ZDE, MTN and TRG modifier applied and rendered. `0x63EBC0` also hands a change to the modifier's `vt+0x9C` when its object applies (`+0x14 & 0x400`) or the modifier has flag `0x40`; the MTN loader ORs the apply and render bits into the header's before the bodies are bound (`0x7C8320`, `0x741160`), so a header without the bit is a change from applied that clears the bodies' apply at the init when the object applies.

**The zones' modifier IDs** (the header's `mu16_ID`, which `OBJ_MDFGetByID` asks, `0x633930`): 0 in 2,435 files, 4 in 8, 11 in 8, 13 in 45, 14 in 91 and 15 in 20; **none is 5**, the ID of the zones `rabbids::SoundManager` collects (`0x102A4C00`) for its fade of global sound parameter 0, so its list is empty in every level and the fade never leaves 0 (M003 of the marker sweep, 2026-11-24; asserted by `check_data_census.py`).

A zone's other two bytes (`+0x34` flags, `+0x35`, which `0x75CB80` copies into `+0x34` at the init): the 2,607 zones have `+0x35` 1 (2,580) or 0 (27); bits 1 and 2 are clear in both bytes of every file, so the engine's use of the first byte's is the init's; the first byte's bit 8 (set in 2,058 zones) is replaced at the init by the modifier-and-object rule.

### 2.3 The GamePad (DRC) applications table

The DRC manager (`Mng_DRC.obj`, `rabbids::DRCManager`, registration `0x102AFF70`, [inventory](../gameplay/inventory.md) 2.3) reads one list, `m_AvailableApplications` (24 entries {`m_Object`, `m_Type`, `m_Group`}); the object's other list (15 older entries, a field the DLL's class does not register) is never read. Its init (`0x102AB360`) fills a table of `0x21` entries of `0x1C` bytes from `+0x54` for 21 types (`0x102AA660`: the first listed object of the type; its AI instance, `OBJ_MDFGet(object, 0x45, 0)`), and from then on **every present entry's update (`vt+0x1C`) runs every frame** (`0x102AD010`), the others' `vt+0x70(0)` when not current. The applications' callers are the type constants the DLL pushes to `0x102AAB80` / `0x102AABF0` / `0x102ABD10` / `0x102AC4B0` (a scan of every call site, 2026-11-11). `tools/check_drc_apps.py` (regress case `drc_apps`) asserts the table below against the data and the engine's registrations.

| Type | Listed object, class (group) | Table | Engine | Who opens it |
|---|---|---|---|---|
| 7 | `DRC_AppSniper`, `APPAim` (0); `DRC_AppBinocular`, `APPAim` (0) lists 7 again and is never the first of its type | filled | mirrored | the aim behaviours (`0x100FA8F0`, `0x100E5BC0`, `0x100F1A90`...) |
| 11 | `DRC_AppMiniMap`, `MiniMap` (2) | filled | mirrored | the scanner's close (`0x101D3900`), the manager |
| 12 | `DRC_AppInventory`, `AppInventory` (1) | filled | mirrored | Tab, the manager's carousel |
| 16, 17 | `DRC_AppSlider`, `AppSlider` (0); `DRC_AppDoorPicking`, `AppDoorPicking` (0) | filled | mirrored | the door locks' use (`0x1016D960`) |
| 18 | `DRC_AppScanner`, `APPAim` (0) | filled | mirrored | behaviour `0x47` (`0x10102830`) |
| 19 | `DRC_AppMountedWeapon`, `AppMountedWeapon` (0) | filled | mirrored | the mounted weapons (`0x100F7C50`, `0x1015B2D0`) |
| 20 to 25 | quest items, mission recap, character ID, weapon level, macro map, notebook (group 1) | filled | mirrored | the carousel, the manager's asks |
| 26, 27, 29, 30, 32 | workbench, CCTV, digicode, mashing, game manual | filled | mirrored | their objects' uses |
| **28** | `DRC_AppPaintSpray`, `APPPaintSpray` (0) | filled | **no class** | only the player behaviour `0x54` (`0x10103BB0`, exit `0x100FA380`), which no code starts ([player](../player.md), unreachable behaviours) |
| **31** | `DRC_AppOnline`, `APPOnline` (0) | filled | **no class** | only the player behaviour `0x5E` (`0x100FD740`), unreachable likewise |
| **6** | `DRC_AppDefend`, `APPDefend` (0) | **empty** | no class | a door lock of type 1 (`0x1016D960`; no shipped lock has type 1, [doors](../gpe/doors.md) 11.1) and `Exec_ActivatorEventDRCUnlockDoorPlaceholder` (`0x1001EA30`; no shipped object names it) |
| **14** | `DRC_AppDoorInteraction`, `DoorInteraction` (0) | **empty** | no class | the door lock's update reads entry 14 first (`0x1016C0C0`), finds none and falls back to the lock's own (`DoorBlocker.cpp`) |
| **15** | `DRC_AppRadar`, `AppRadar` (0) | **empty** | no class | nothing: no constant 15 reaches a table function |
| 10 | none listed (`8FFC9320`, in the unread list, is no object of the data) | filled with nothing | not made | the inventory's key `0x130` (`0x101F8B30`, `tenOpen`) needs the entry: never present |
| 4, 9, 13 | not in `m_AvailableApplications` (`Apps_FPS` is in the unread list; `DRC_AppDoorHacking` has no entry) | empty | no class | nothing |

Five DRC objects no list names (`DRC_AppBM` `BonjourMadame`, `DRC_AppControlTuner`, `DRC_AppDoorHacking` `APPDoorHacking`, `DRC_Apps_DRC` `AppDRC`, `DRC_Apps_FPS` `AppFPS`) are never reached from the manager.

**Verdict.** The 18 listed types the table fills and the engine mirrors are the ones the campaign reaches (each has its own spec and checks). The three empty entries (6, 14, 15) are unreachable in the shipped data (a lock of type 1 has no object; the placeholder no caller; 15 no call at all), and 14's read is mirrored in the door code. 28 and 31 are the two with an instance in the DLL that the engine lacks, and their per-frame update runs in the DLL, so what it does while the application is off matters. `APPPaintSpray`'s update (`0x1022BB00`) is gated by its on flag (`+0xA4`, false while nothing opens it) after the base's prelude (`0x101CF790`, which keeps a timer only while on); `APPOnline`'s (`0x10231170`) first step is its one-time initialisation (`0x10230860`: it asks the Rendezvous interface, whose `vt+0x1C` is true on PC, `0x6278E0`, creates its sub-objects and FIRe player 5's `dps_app_*` elements (`HUD_ONLINE_DRC`, 854×480 on the GamePad screen), sends it `InitAppEvent`, and idles in state 3, which only an open, never made, leaves). Neither is mirrored (deviations.md T321): the observable effect would be FIRe player 5's elements existing, which nothing draws on PC (a retail check).

## 3. Animation features

`data_census.py animation` over the 1,542 track lists with an Edge animation and the 1,695 actions:

| Feature (T15 (3), ANI-02) | In the data | Reachable? |
|---|---|---|
| Per-joint weights (EA05 `+0x28`) | **2** animations: `MC1_FGH_W01_STD_Select_In` (`AF000D40`: weights 255 / 0 / 51 / 153 / 204; the pistols' and pickaxe's take-in, action 49 of `HumanThirdActionKit_Pistol` and `_Melee`) and `MC1_FGH_W02_STD_Select_In` (`1A200E97`, the shotguns') | yes, the third-person puppets' take-in: **implemented** |
| Bit-packed channels (EA05 `+0x26`) | 0 | no |
| User channels (constant / animated) | 0 / 0 | no |
| Stored poses (leaf flags `0x6`), command 4 (`0x1`), relative blends (branch operations 1–6) | the ACT's builders emit none: the anim node's leaf `0x781D20` has flags 0, the mix node's branch (`0x77E9D0`) and the blend node's (`0x780920`) operation 0, flags 0; the tree reaches the job only through `0x6E8F70` and the whole-pose sample `0x6E3AA0` | no |
| Node types 7, 9, 10 and the speed mix (8) | 0 nodes in any file; the gamecode adds only action nodes at run time (`ACT_NodeAdd` type 2); the kit's nodes are types 2–6 | no |
| Mix modes 1 and 2, mix flags, a mix's lead | all 212 mixes are mode 0, flags 0, lead −1 | no |
| `ES03` fields `+0x14`, `+0x1C`, `+0x24`–`+0x2C`; `EA05` `+0x14`, `+0x30`; action byte `+3`; item byte `+0x13` | `EA05 +0x14` 8192 and `+0x30` 0 in every file; action byte `+3` 0 and item byte `+0x13` 0 in every file; the `ES03` words are offsets and sizes that vary with each of the 54 skeletons; item byte `+0x10` 0 (938), 255 (871) or 1 (6) | no shipped value tells the meaning |
| The animation component `.ani` (class 14) | 18 files, none with an event list, none with the rotation flag `0x20000` (flags `0x4`, `0x5`, `0x25`, `0x10025`); the engine mirrors everything they use (`Animation/AnimationModifier.cpp`) | done |

**Per-joint weights** (`0xC34750`, `0xC35410`, `0xC2E3A0`; `EdgeAnimation/AnimationTrackList.cpp`): a leaf whose animation has weights copies the bytes raw into its pose, one per joint of the skeleton, and flags it; a blend (always flagged afterwards) reads a missing weight as 255 and rescales α by the two poses' weights, `α' = (fA < fB ? fA·α + fB − fA : fB·α) / max(fA, fB)` with f = byte/255 (`rcpps` and a Newton step), per joint: both weigh, the slerp and lerp by α' and the new weight `int((α'·fB + (1 − α')·fA) × 255)`; only one weighs, that pose's joint and weight; neither, the identity pose and weight 0. The joint matrices (`0xC2E3A0`) take a joint weighed 255 as it is, 0 as the skeleton's bind pose and any other as the pose towards the bind pose by weight/255 (the C library's `acosf` and `sinf`, the bind pose's coefficient first; the normalisation multiplies the Newton term by the component first there). Without weights nothing changes: 255 × (1/255) is exactly 1 and the new weight of two unweighted poses is 255 for every α. `zd_dump --check-edge-weights` checks it in double precision on the two animations: alone (the 16 weight-0 joints are the bind pose, the 82 weight-255 ones the animation's, the 3 between the formula's) and blended with an unweighted animation. The effect is on the third-person puppet's pose while it takes a pistol, shotgun or pickaxe in (the player's shadow, the survivors); no regress render shows it.

## 4. Zone queries (`ZDE_Overlap*`)

The gamecode's callers (`grep ZDE_Overlap` in `engine/src/Rabbids`): 13 sites of `ZDE_OverlapSnPBvBvGetAllObj` / `…GetAllMdf` / `…SnPBvPosGetAllObj` and 8 of `ZDE_OverlapBvPos` (the DLL's own call sites, counted in [physics](physics.md) 5.1: 12, 8 and 15 for the Obj, Mdf and BvPos functions, include inlined copies of these).

| Caller | Query | Maximum | Filters queued |
|---|---|---|---|
| Doors (`Door.cpp`, `DoorStates.cpp` ×2) | objects | 8 | modifier class 0x13 (`0x10001`), ID 0xD (`0x90001`) |
| `ZonePaf` | objects | 20 | `0x10001` 0x13, `0x90001` 0xD |
| The explosion (`Effect_Explosion.cpp`) | objects | 16 | `0x10001` 0x13, `0x90001` 0xD |
| The hand-to-hand weapons (strike, front strike) | objects | 5 | object `0x10000` class 0x13, `0x90001` 0xD, object `0xA0000` (the weapon's object and the owner puppet's) |
| The mines (`Traps.cpp` ×2) | objects, modifiers | 4 | object `0x90000` (its own object) |
| Soft collision, the actor push, the crawl zone (`SoftCol.cpp`, `BunnyActor.cpp`, `BunnyPuppet.cpp`) | modifiers | 10, `kMaxZones`, 4 | `0x10001` 0x13, `0x90001` the soft-collision zone's ID / 0xE |
| `Exec_SendPaf` mode 2 | objects | the target count | none |
| `Test_PivotInBV`-style tests (`TriggerTestObjects.cpp`) | objects whose position the zone holds | 30 | none |
| 8 point tests (`ZDE_OverlapBvPos`: crouch, slide and low-obstacle areas, the crouched behaviour, the enemy manager's zones, the minimap, the pivot test, the crawl zone) | one position | – | – |

**Pair types.** `0x7752E0` walks the zone body's overlap reports (`+0x6C`, count `+0x70`: 16-byte `OverlapReport`s of the physics library, [motion](motion.md) 4.8) and skips those whose state (`+4`) is 3, "the zone's body was deactivated"; 0 (began), 1 (still) and 2 (parted, kept until the post-frame remakes the list, `0x799780`) all count. The Zde world holds only the `.zde` bodies (2,549 boxes, 58 spheres; layers 1: 763, 2: 628, 3: 101, 4: 1,115, which pairs with nothing), so every pair is a zone with a zone: the filtered callers can only meet zones (class 0x13), the two unfiltered ones too. Neither a COB nor a DYN is in the list (they have no body in the library's worlds, [physics](physics.md) 2.4 and 3.3). Resolved: type 3 is "deactivated"; **no pair type is missing**. **Mirrored 2026-11-11** (T26 (5) closed): the zones are bodies of the physics library's Zde world, not boxes the engine compares at the query ([physics](physics.md) 3.3, [motion](motion.md) 4.8): each zone is a keyframed phantom rigid body with its sphere or box, carried to its object by the world's pre-frame (`0x75E4E0`) and paired by the library's broadphase and narrow phase in the step, and the queries walk the reports the step left, in the library's order. So the corner a sphere or a rotated box shares with a zone's bounding box is no pair, a zone that moved is seen by the object pass one frame late and a zone that has just entered the world has no pairs until its first step. `tools/check_zone_pairs.py` (case `zone_pairs`) pins it on the Safe House door's zone against the player's sphere: 36 grid points, 24 of them where the bounding boxes overlap and the shapes do not, all agree with the exact sphere-box test. The order of a query's results is the library's report order (the ring of the zone's records, [motion library](motion_library.md) 8.5, as the library port makes it) [I: no shipped caller depends on it; the first-hit callers take a count or a presence].

The **object filters** (`0x63CDB0`) the callers queue (`0x10000`, `0x90000`, `0xA0000`) are implemented now (`World/WorldNatives.cpp`): the strike's zone no longer meets the weapon's own object or its owner's puppet, the mines their own. (They were logged as "not implemented (it passes)" in the zombie and melee runs.)

## 5. Other numbers

- `AI_Mover` (SCR-04, [mover](../gpe/mover.md)): 104 instances; reach type 1 (translation) 90, 0 (object reach) 14; cycles 0 (61), −1 endless (41), 1 (2); continuous rotation 39; automatic start 60; seven combinations of (reach, cycles, continuous rotation, automatic start): (1, −1, 1, 1) 39, (1, 0, 0, 0) 33, (1, 0, 0, 1) 16, (0, 0, 0, 0) 11, (0, 1, 0, 1) 2, (1, −1, 0, 1) 2, (0, 0, 0, 1) 1. The data calls `Exec_Move` (46 triggers, 3 stops) and `Test_IsOver` (3); `Test_IsMoving`, `Test_IsAtHalfCycle` and `Exec_HideObjectMover` have no caller. `tools/check_movers.py` (case `movers`) drives one real instance of each combination in its level and holds it to a single-precision model of the DLL's update (the leg's end, the point toggle and wait, the stop, `Test_IsOver`): `Elice02` (M00_Nightmare), the Ravens Flat lift, `AI_Mover_Door_Left_AscLeft`, the hidden door, `AI_Mover_Door_ExtRight_AscRight_Reclose`, Front Gates' `Container_DoorB_1`, `WP_Finish_1`'s two movers.
- The bypass (SCR-06, [scripts](../gameplay/flow/scripts.md) 3, `data_census.py skips`): 797 `Sequencer_LD` instances with 1,614 sequences; **92 sequencers** hold a whole-sequencer bypass (`m_SkipActivate` 25 objects in 13, `m_SkipDeactivate` 50 in 34, `m_SkipTriggers` 116 execs in 57), and the sequences' **own `m_Skip` hold entries**: 80 objects to apply, 39 to hide, 374 execs (the audit's earlier "none" was wrong; those are the mission sequences, `m_Save`). Both replay on a restore (`sequencer_bypass`).
- SCR waits (SCR-03, `data_census.py scr`): the 149 library procedures of the 18 `.efg` / `.efl` files hold **no wait opcode** (`0x08190000`, the meta wait, and `0x081C0000`, the timed wait), so no shipped wait is nested in a call: only 3 of the 6 script functions and 52 of the 85 rules wait. The host's retained nested frames (T108) are never reached by the shipped scripts.
- `ZDE` pair order and shapes: §4 (the library's). Modifier flags: §2.2.

## 6. Where each of the batches' rows stands

| Row | Status |
|---|---|
| SCR-01 | **Done** (B10): §1 (0 unregistered, 0 base-class walks, 7 unbound by data), the tool options and the check |
| SCR-02 | **Retail** (B10b): the live SCR runtime outside the verified paths (zone entry and exit against the flash and the sound, `Snipe_Update`'s render, the 159 opcodes' gameplay paths) needs the maintainer's retail run; what the data settles is in §5 (the waits, no nested frame) and in scripts.md 6 (the 21 methods the shipped rules reach, the 159 handlers) |
| SCR-03 | **Unreachable / permanent** (B10b): no wait is nested (§5: 149 library procedures, none holds a wait opcode), no trigger needs a base-class walk (§1), the world reinit's `SF_`, `PHOTO` and call-link parts are used by no script or DLL call (T134), the guard limits (T143) and the 64-bit token and key mappings (T108) are host representations; only T289's first-apply frame stays a retail check |
| SCR-04 | **Done** (B10b): the mover mirrors the DLL's state machine ([mover](../gpe/mover.md)) and each of §5's seven combinations has a live run on its real object (`tools/check_movers.py`, case `movers`); `Test_IsAtHalfCycle` and `Exec_HideObjectMover`, which nothing calls, are registered; T278 retired |
| SCR-05, SCR-08 | original behaviours reproduced; unchanged |
| SCR-06 | **Done** (B10b): the bypass's per-sequence argument is read from the disassembly (the sequence's own `m_Skip`), both paths are used by the data (§5, 92 sequencers and 1,614 sequences) and both are checked live (`sequencer_bypass`); T119's binding time is traced as far as the exe's hook, the loader's order is a retail check |
| WLD-01 | **Done**: §2.1; `CheckPoint`, `ProhibitedPlayerZombie` and `SFX_MaterialSetup` registered; the rest unreachable or other batches' (aim assist: B1); the GamePad applications table enumerated (§2.3: 18 mirrored, 3 empty entries, 2 dormant) |
| WLD-02 | **Done**: §4: object filters implemented; pair types resolved; the pairs are the library's (T26 (5) closed) |
| WLD-03 | **Done**: §2.2; ZDE, MTN and TRG read the header |
| WLD-04 | §7.1: SwapRef has no input (0 `.swp`); the deletion queue is traced (count 1, always ready, 5 ms wall-clock budget) and not applied; the paf listeners' list is emptied at the reinit (**done**, `world_loader`) |
| WLD-06 | §7.2: eleven classes give a volume; the lens flare's, the occluders', the particle systems' and the effects' are **done**; FIRe's (one template object) and the trails' (none masked) are traced and not built |
| WLD-07 | §7.3: hierarchy and scale reach two lights, the render ranks are unobservable; no output depends on the host forms |
| WLD-08 | §7.4: the format guesses resolved from the exe (`MOTI`, `.coi`, `.igr`, the reference flags); the material-less mesh skip needs no code |
| WLD-09 | §7.5: the registrator's lookup is the engine's walk; callbacks and the registry are structure |
| WLD-10 | §7.6: the SKL global offset is the constant zero; `OBJ_RenderRankSet` is the preparation's order, unobservable |
| WLD-11 | §7.7: the weather's lists are static level objects; the message manager's list belongs to the online system |
| WLD-12 | §7.8: the sound component's transfer and the followed zombie are deliberate host forms |
| ANI-02 | **Done**: §3: weights implemented, the rest unreachable |
| ANI-06, ANI-08, ANI-09 | unchanged; ANI-09's `.ani` census (§3) shows nothing unmirrored is used |
| ANI-07 | **Done**: §3, no shipped value tells the unknown fields' meaning |
| DOR-01 | the unregistered door and spawner callbacks are named by no trigger (§1); the others stay open |
| DOR-03 | **Done** (B10b): the door's save record is written and read (T83 (4) was stale: `saves`, `save_records`); `DoorBlocker::saveUnlocked` and its restore re-read against `0x1016DE20` / `0x1016D600` (known-bugs 148); the nailed planks' loss over a save stays a retail check |
| FLW-11 | **Traced** (B10b): every writer of the game flow's word and the test `0x10288E70` are mirrored; reading the real bit moves only the tools' pre-session frames (three zombie cases), so the test stays taken as set (T151, a main-session call) |
| KBG-01 | **Checked** (B10b): #111 (76 indices of 29 waves, none outside the list) and #34 (both type 3 ladders have both parts) are data-unreachable (`data_census.py hordes ladders`); #148 above; #104, #35 and #141 are retail or untraceable and unchanged |
| REN-16 | §7.9: the retail look checks gathered, each with the spec that holds its procedure; no trace settles them |
| TLS-01 | **Traced** (B10b): the DLL's `m_CheatMode_God` (`Universe+0x106B`, read through `0x101242B0` at nine gameplay sites) and `m_CheatMode_Buddha` (`+0x106C`) are off in the data and gated by the debug menu's object; `m_CheatMode_Invisible` (`+0x106D`) has no reader outside the menu, so a `notarget` has no DLL counterpart. The flags are now switched by `ZD_CHEATS` and the DLL's own developer menus ([../debug_features.md](../debug_features.md)) |
| TLS-02 | **Permanent platform adaptations** (B10b): T124 (the overlay has no counterpart and the application's `+8` has no writer in the exe), T126 (SDL's relative mode for `SetCursorPos`), T276 (the native save worker) |

**Retail checks** raised: the pistol and shotgun muzzle have no bullet trail (the `.trg` header says so, the engine drew none that a view shows); the `TextDisplayer` labels (§2.1); a death inside an `AI_NoRespawn` zone (the Safe House's subway, `LD_ZDE_NoPlayersZombies*`): the survivor's zombie waits at the zone's object, not where the survivor fell.

## 7. The world manager, the loader and the retail looks (audit rows WLD-04, WLD-06 to WLD-12, REN-16)

`data_census.py world` prints the numbers; `tools/check_world_loader.py` (regress case `world_loader`) asserts them and the run-time changes. The addresses are in the deviations named in each item.

### 7.1 The loader (WLD-04)

- **The key swap** (`0xB88910`, T260 (5)): the resource types hold `.swp` (`SWP_`, the SwapRef) and the queue reads its pairs; the 213,235 shipped resources hold **none**. Unreachable.
- **The deletion queue** (`0x6014C0`, T27 (1)): `OBJ_DestroyRequest` queues an object with a count of 1 (`0x632A60`; `OBJ_DestroyWithDelay` has no call site in the DLL), the frame deletes it at its second visit once every modifier agrees (vt+`0xC`: all 50 modifier vtables answer 1), and stops after a deletion when 5 ms of wall clock have passed. Every destroy reaches it; **not applied**: the engine deletes before the frame renders, one frame earlier, and moving every destroyed object's callbacks by a frame needs the full suite. The 5 ms budget is host timing.
- **The paf listeners at the reinit** (T94): event 4 empties the gamecode's list (`0x10010BC0`), event 8 follows (no listener). **Done**: a map mine had one more record at every reinit (2 after the load's, so a shot ran its callback twice); now 1.
- The world pause and the sliced commit's order are mirrored ([world.md](world.md)) and need no further data.

### 7.2 Object volumes and sector placement (WLD-06)

Of the 50 modifier vtables only eleven give a volume at vt+`0x4C` (T34): the visual, table, light, class 53, particles, effect (18), trail (39), occluder (35), FIRe (56), class 82 and the lens flare (83). Of the 39,268 objects with a sector mask, by class: visual 26,081, light 3,516, table 399, **lens flare 491**, **particles 737**, occluder 11, effect 2, FIRe 1. The objects whose only volume is from a class the scene lacked: 489 flares, 620 particle systems, 9 occluders, 2 flare effects, 1 FIRe manager.

- **Lens flare: done.** The box `0x8342A0` reads (min and max vec3) is the object's volume: the Circus's 15 flare objects now place by their box (the `ZD_FIND` log), none straddles a sector border (the same sector lists as by position), so no render moves; the other 476 flare objects of the data can change where one does.
- **Occluder: done** (`K3D/Occluder/`, 2026-11-12). The 11 `.occ` files (all OCC version 2: the modifier header, a u8 count and that many vec3, 3 or 4 points; 8 quads and 3 triangles) are 11 objects (control flag `0x10` clear on `Occluder_SECTO_Beach` alone). Their volume (`0x7607B0`: the box of the welded object-space polygon) places them by `ObjectVolume`. `zd_scene ZD_OCCLUDERS=1` lists what a world places: `MThaTower_SECTO` 9 (`Occluder_SECTO_Beach`: not registered, not rendered; `_0` and `_3`: triangles, never registered; `Beach_00`, `($E42)`, `_1`, `_2` registered in the sectors `SCT_003`, `SCT_004` (and `SCT_008`) and `SCT_005`; `_4` and `_5` registered but in no sector, so in sector 0, which gathers none), `BrkLnGS_Topo_A_LA` 1 (`PGOpenContainer`, registered in sector 0 only: it hides nothing), `PloHelicoCrashed` (rendered quad). So at most five polygons in sectors can hide anything in the shipped game: the beach's four and the helicopter wreck's.
- **Particle systems: done** (2026-11-13, `LyN/Particles/ParticleVolume.cpp`, `ParticleVolume.h`, [vfx.md](vfx.md), The volume). The 737 masked objects with a system (`tools/data_census.py particles`): 430 + 55 applied with a `.par` that applies (485: the object pass prepares the system and the flush places the object by the item's box, the union of its emitters' `.pam` boxes through the elements' transforms, in the object's space), 231 not applied (186 + 43 templates, 2 rendered ones) and 21 whose `.par` doesn't apply (placed as the volume object was made, a point at the object's position); no `.par` has no slot. `zd_scene` with `ZD_PARTICLE_VOLUMES=1` over the 162 (world, sector world) pairs of the 66 worlds that hold them: 125 placements of prepared objects reach more sectors by the box than by the position (the smokes, flies and cockroach spreads of the Tower, the Palace, the Safe House, Brick Lane; `CineVFX_FireLine01`, in no sector by its position, is in six by its box), 0 differ otherwise; the Safe House's VFX world has 19 rendered objects with a system, 19 of them with the item's box at the first placement as the synchronous walk leaves them (`zd_scene`, the views without a player) and 8 as the asynchronous walk does (`ZD_AS_LOADED=1`: those in sector 0 by their position or with control `0x20000`; the others are prepared once the player's landing activates their sectors); the deviation is T350.
- **Effect: done as made** (`k3d::EffectModifier::volume`): the effect item hands its volume its box in the render's update (`0x4DB480`), after the object's first placement, so the 2 objects (`LensFlare_Snipe`, `($E42)`: an effect and a lens flare each, not rendered) are placed by their flare's box and a point at their origin. **Not built**: the trails' (+0xF0; no masked object has one) and FIRe's (`+0x2C`'s `+0x60`; `FireGlobalMng` is in `_kit_fixe.wor`, a template the host doesn't place).
- The classes that give none (texts, collision, sound field, render parameters, camera, SSG, group, events, ...) no longer reset a run-time object's volume: it is built from its visual and light, as `0x63DB30` does. No regress case moved (door, loot, fire, flare, pickup, barrel, c4, lockpick and player-door families, compared with and without the change).

### 7.3 Hierarchy and transforms (WLD-07)

218 objects have a father (87 distinct), 3,471 carry a scale block (2,071 non-uniform), 31 have both; only **two** children have a scaled father (`VFX_VaultSmall_LightGreen` and `_LightRed` under `GPE_VaultSmallDoor`, scale (1, 1, 1.8)): the exe's composition (`0x62EC80`) and the engine's affine matrices could differ there, and a light's orientation and scale show nowhere. T104 (scene-only children), T281, T39 and T140 stay host forms with this evidence. The render ranks (`ApplyAlwaysPrio`): 32 for 39,857 objects, 30 for 1,112, 50 for 304 (the camera rank), a few others; the preparation walks them in rank order (`0x63B9C0`), the engine in load order. Only the action kit, the table and the render-parameter modifiers prepare, the render-parameter objects all have rank 32 and the others touch their own object (T26 (4)).

### 7.4 Format guesses (WLD-08)

- `.mtn` is `MOTI`, the MOTION component (class 68), not a mesh binding; `.coi` is `COB` v27 (class 20), `.igr` `GRP` v2 (class 4): [world.md](world.md) no longer calls them guesses.
- The reference flag `0x10000000` (`0x10000001`): `big::RefSerializer` (`0x47A570`) sets a ref record's flags to `0x10000000` and reads the 4-byte key from the stream; the table entry's role is that key's byte offset in section 1. They are serialised key fields (the editor links `mh_Prefab_Grp` and `mh_Prefab_OriginalObj`, the father), not "cross-world links"; the two that land are fathers in the Safe House subway world.
- The material-less meshes (130 `LD_Col*` / `COL_*` / rain-shape meshes) have no draw to submit; the engine skips them with the same result.
- The reflection reader is the gamecode's (T9); the 111 hashes `PC_Actor.reflx` holds that its class no longer registers are ignored by it.

### 7.5 The engine / gamecode interface (WLD-09)

`0x1001AE70` is `instanceOf`: the first AI modifier of the object whose class derives from a hash. The gamecode's template walks the same modifiers with `dynamic_cast`; 1,062 objects hold two to five AI components, so the order matters, and it is the same. Callbacks by hash, the registry class and the interface registry's entry are structure (T9, T11) with no data input.

### 7.6 The natives' edges (WLD-10)

`DAT_00DB932C` (the SKL global offset) is the constant 0.0 vector (`0xC5A650`). `OBJ_RenderRankSet` sets the preparation's order (7.3). `OBJ_OldPosGet` reads the transform block selected by control flags `0x100` / `0x80` (`0x633B20`), as T25 (1) does. The null and out-of-range arguments are the exe's own crashes; no shipped script passes one.

### 7.7 The weather's bridges (WLD-11)

List 5 (puddles, 92 objects), list 6 (rain-view volumes, 29) and list 7 (flash zones, 9) hold placed level objects that nothing copies or destroys: the host's read at each commit gives the members the exe's live lists hold. The message manager's list (`0x102BFD80`) is the online system's. T159's difference comes from our load timing (T22).

### 7.8 The retained sound component and the followed zombie (WLD-12)

T105 (object and component keys in place of the retail pointer) and T178 (the followed zombie held by reference, not by address) are deliberate host forms: the retail behaviour depends on the allocator.

### 7.9 Retail look checks (REN-16)

All the maintainer's: the Front Gates tree cards ([material.md](material.md): the blended cards of `BUCK_Background01` draw in list order), the special zombies' hair and visors, the hairlines and the eyes, the heads at doorways and the first-person arms in the dark ([visual.md](visual.md), Retail checks 1 to 4), and the Circus arena lamps' flares ([postprocess.md](postprocess.md), lens dirt). No trace settles them.

**Retail checks** raised (zones and the GamePad): the GamePad `Online` and `PaintSpray` applications' dormant updates (§2.3: whether HUD_ONLINE_DRC, FIRe player 5, ever shows on PC); a trigger or door zone entered at speed (the pair is the shapes' at the last step: a fast body that skims a zone's corner between steps is no longer paired by its bounding box); the pistol and shotgun muzzle have no bullet trail (the `.trg` header says so, the engine drew none that a view shows); the `TextDisplayer` labels (§2.1); a death inside an `AI_NoRespawn` zone (the Safe House's subway, `LD_ZDE_NoPlayersZombies*`): the survivor's zombie waits at the zone's object, not where the survivor fell.

### 7.10 What the physics, world and object natives never reach (open-traces A1, Round 3)

Censuses (`tools/data_census.py dynamics groups controls worldmods orphans`, asserted by `check_data_census.py` but for the last) that settle open traces, with the code facts beside them:

- **DYN** (`.dyn`): 11 files, 16 shapes, all spheres, every centre on the object's vertical axis (x = y = 0), so the contact's turn for a shape off the axis (OT-0052) has no input. The files carry no flags (`Dyn::load` reads none) and the DLL's two `DYN_FlagsSet` sites (`0x1027FD46`, `0x1027FF3D`) set `0x40` and `0x200`: flag 2 (local frame) is never set (OT-0051). `OBJ_PosSetCut` (`0x6D0730`) sets `+0x308 |= 8` on the object's first DYN and nothing in `BasicApply` (`0x7BEC80`) clears it, so a placed puppet (the player's and every zombie's, `Puppet::placeObject` places it each frame) keeps it: its resting and tiny-move shortcuts never run (done, OT-0065; `tools/check_dyn_cut.py`).
- **Collision normals** (`zd_physics --cob-census`): 832 collision meshes, 68,514 face normals, 22,597 components strictly between 0 and 1e-5 in 662 of the meshes. `0x7BA650` snaps a triangle's normal in place at its first test, so the mesh reaper's read of a neighbour sees the file's value until then: mirrored (`Geometry::normalSnapped`, OT-0002).
- **Groups**: 804 objects carry a group component (role 4) and none has an AI instance, so the aim scan's group exclusion (OT-0037, `GRP_ObjGetCount` / `GRP_ObjGetByRank`) always finds an empty group.
- **Control flags**: bit 26 (`0x4000000`) of `obj+0x14` is in 0 of 41,326 objects (OT-0025: `0x633320`, the copy, sets it before the copy's initialisation, which then keeps the pause bits it copied from the model); the header bit 6 (modifier flag `0x40`) is set in 38 sound-kit files and 87 class-273 files, and the exe sets it itself on a world's own modifiers at the world's init (`0x6A2C40`, whose owner becomes the world). The ApplyOn / ApplyOff callbacks that `vt+0x9C` runs are registered by 8 gamecode classes, all object components (OT-0022); the world's callbacks the DLL registers are event 1 (3 sites: `Entity`, `BunnyPuppet`, `GPE_Raven`) and event 7 (`OnSectoReinit`, `0x100E1020`; the host's `sectorRefresh_` does its work): events 2, 3, 4 and 6 have no registrant (OT-0005).
- **Frame order** (OT-0059): of the 10 objects with a DYN and an AI instance, 6 list the AI first; the object pass applies the modifiers in the list's order, so the AI tick is before the DYN's by data ([physics](physics.md) 8).
- **Worlds' own modifiers** (their `MDF_` lists): RDP 141, AI 111, NAV_ 120, LML 52, SCR 23, NET 3 (`WOR_MDFGetByID` asks the DLL for class `0x28`, the RDP, by ID: OT-0035). `WOR_CountGet` counts the worlds passed to `loadWorldModifiers`, every world the state loads (OT-0045).
- **Unlisted objects** (`orphans`): 41,326 objects, 5,244 listed by no world, none named by no other resource (OT-0076: they are the prefab-group members and other objects a listed one reaches).
- **Rotations of scaled objects** (OT-0042): no object with an event modifier has a scale block; of the 101 mover-class objects (`AI_Mover`, `GPE_Lift`, `Door`) the only scaled one is `GPE_VaultSmallDoor` (scale 1, 1, 1.8), which no mover turns.

## 8. Player, GamePad and UI paths without a shipped user (open-traces A4, 2026-11-11)

`tools/check_player_ui.py` (regress case `player_ui_census`) states three counts over the Data; a part that finds a user moves its item out of category B ([open-traces/a-player-ui.md](../open-traces/a-player-ui.md)):

- **Scanner messages** (OT-0270): the 14 `rabbids::ScannerPickable` of type `0x4B` all have `m_messageLdType` 2 (`0x101DAD30`'s four-digit code); the branch for 1 (the menu bank's file 4, entry `m_Text_Oasis_ID`) is mirrored in `APPAim::messageCode` and nothing reaches it. The one pickable with ldType 1 is type `0x4D`, which has its own path.
- **Calibration curves** (OT-0238, OT-0261): the only `rabbids::PlayableActor` (`PC_Actor.obj`) holds 0 in all nine `CalibrationCurve` fields (its move, rotation and view tweaks), so `0x100E3290` / `0x100E33B0` multiply by 1 and are not needed.
- **Power-ups** (OT-0311): no loot list (`m_itemsToLoot`) names inventory type 209, 210 or 214 (`0xD1`, `0xD2`, `0xD6`), and their prefabs (`PFB_Pick_Power_Speedup`, `PFB_Pick_Power_Lockdown`) exist only in the kit world `_kit_PC_Pickable.wor`, placed in no level.

## 9. Material layer classes (OT-0144, 2026-11-13)

`tools/data_census.py materials` (asserted by `tools/check_material_classes.py`, regress case `material_classes`) follows each of the classes the engine used not to decode from its `.mta` files through the `.mat` lists, `.geo` meshes, `.vii` visuals and `.obj` objects to the worlds, and `zd_dump --check-materials` counts the layers: PostProcessMask 68 layers (68 materials; 31 `.mat` lists, 231 objects in 42 worlds), SimpleSprite 17 (all `FONTS.mat`: `Fonts.PC.geo`, `_fonts.obj`, `_kit_fixe.wor`), LDRBloom 4 (2 lists, 17 objects in 3 worlds: the Shelter lamp and the church's string lights), PixelLitTransparency 2 (3 lists, 63 objects in 25 worlds, level-design parts), CastShadowOnly 1 (3 nurse cinematic parts, no world), and the one layer named `SpecularEnvLight` (`PLoPuddle.mta`, no class in the exe). No particle, trail or sprite pack names any of the classes ([material.md](material.md#material-layer-classes-ot-0144)).

