# The game flow: level scripts, missions and objectives

Part 2 of [../flow.md](../flow.md) (conventions there). What runs the level scripts, how missions and objectives are given, tracked and completed, and how much of it there is.

## 1. Three kinds of script

1. **Sequencers** (`rabbids::Sequencer_LD`, 797 objects, the level designers' scripts): lists of "when these tests pass, after these delays, run these execs" (2). They're gamecode objects with an AI modifier like a door, placed in the levels' `_LD` worlds and switched on and off like any object.
2. **Trigger lists on other objects** (3): the same tests and execs, owned by a door (what its locks run), a cinematic event (what it tests to start and runs when it stops), an interactive object, a streaming object, a spawner…
3. **The engine's SCR scripts** (6): LyN's own scripting, compiled rules run by the exe's interpreter, in 17 worlds only.

The tests and execs of 1 and 2 are **`ai::Trigger`s**: calls, by name hash, to the **script methods** the gamecode's classes register. There is no other script language in the gamecode: the DLL is the scripts' native half ("AInative"), the data only names its methods and their parameters.

## 2. `ai::Trigger` and the script methods [V]

**The trigger** (`ai::Trigger`, hash `0x334E832A`, 0x80 bytes; registration `0x102FEB90`; its fields): `m_operationId` (`+0x08`, the method's name hash: `0x72C7C6D4` is `Exec_ActivateMissionObjective`), `m_obj` (`+0x0C`, the object whose instance runs it; `Triggers.obj` `60006592` in `_kit_fixe`, or `Dominapse_TrigTest` / `Dominapse_TrigExec` in `_kit_interne`, for the `sharedLib::` classes, `Mng_DRC`, `DRC_AppInventory`, a door, a spawner…), `m_classId` (`+0x10`, the class hash: `sharedLib::TriggerExec` `0x719E1ED3`, `sharedLib::TriggerTest` `0x71DDC7CA`, `rabbids::Door`…), `m_paramId` (`+0x14`, the parameter struct's class hash) and `m_fileBuffer` (`+0x18`, the parameters: one reflection node tree, the format of [../../formats/reflection.md](../../formats/reflection.md) without its `KUHC` header; object keys inside it resolve through the owning file's reference table at their offset, as any key does) [V data, the 7,324 triggers decode]. A class hook (`+0x38` of the class, `0x102FEE20` → `0x102FE760`) binds a loaded trigger: the object's AI instance (`+0x2C`, through `ai::EngineInterface` vt+`0x2C`) and the method (`+0x28`, the instance's class info vt+`0x20(classId)`, then `ClassRegistratorInterface` vt+`0x48` [I: the lookup by operation hash]). Many instance files carry an unregistered hash `7C81BA8B` (a bool, false in every trigger seen) in the trigger: no reader, dead data.

**Running one** (`0x102FE8D0`): no method bound → −2; the parameters prepared (`+0x60` vt+`0x24` / vt+`0x30`); if they are and the object is bound, `method->vt+0xC(instance + 0x1C, params)` and its result; else −1. A test is true when the result isn't 0 (3). The parameters reach the method as a view (`0x102FE670`: the buffer, 0x80, the class `0x334E832A`); each method reads its own struct from it (`param[2]` `0xA423B612` = already a struct, else decoded, e.g. `0x1001AD80`).

**The methods** are registered per class with `ClassRegistratorInterface` vt+`0x28(classHash, &{name, hash(name), 0, function})` right after the class (e.g. `sharedLib::TriggerExec`'s, `0x10027890`: `Exec_ReInitObject` `0x1001BA90`, `Exec_DestroyObject` `0x1001B520`, `Exec_MdfActive` `0x1001B910`…). Scanning the DLL for the pattern finds **388 methods in 106 classes**; `sharedLib::TriggerExec` 76 and `sharedLib::TriggerTest` 69 (`0x10036F60`) are the generic ones, the rest belong to their classes (`rabbids::Door` 16, `AI_Spawner_Template` 15, `AI_Horde` 8, `APPMacroMap` 7…). A method is `function(instance, params)`; the generic ones mostly forward to a body (`Exec_ActivateMissionObjective` `0x1001B1F0` → `0x1001E570`). The DLL's strings name 271 `Exec_` / `Test_` methods.

**What the data uses: 150 methods**, 6,302 calls (1,022 more triggers are empty: operation 0, no method, so never true and never run), by owning class:

| Class | Methods used | Calls | The most used |
|---|---|---|---|
| `sharedLib::TriggerExec` | 34 | 2,376 | `Exec_GaoControlFlagSet` 1,300 (apply / render an object: how scripts switch spawners, cinematics, lights, objectives on and off), `Exec_MdfActive` 291 (a modifier on or off, by type and rank), `Exec_OBJ_MultipleCustomBitsSet` 120, `Exec_ValidateMissionObjective` 108, `Exec_ValidateMissionInSilence` 84, `Exec_Teleport` 79, `Exec_StartFade` 63, `Exec_ActivateMissionObjective` 53, `Exec_MiniMap_Objective_Set_Floor_ID` 52, `…ObjectiveInSilence` 35, `Exec_Teleporter` 34, `Exec_PlaySnd` 31, `Exec_ShortcutLoadingLocking` 18, `Exec_ForceItemHasBeenSeen` 18, `Exec_InventoryRemoveItem` 11, and 19 more |
| `sharedLib::TriggerTest` | 43 | 2,108 | `Test_PivotInBV` 935 (an actor in a zone), `Test_AlwaysTrue` 292, `Test_IsDialogFinished` 155, `Test_MissionObjectiveIsActive` 150, `…IsValidated` 124, `Test_OBJ_CustomBits` 79, `Test_ObjectIsScannerAnalyzed` 71, `Test_MissionIsActive` 46, `Test_MultiGAOApply` 35, `Test_IsNearEnough` 26, `Test_MultiGAORender` 24, `Test_Timer` 18, `Test_MissionIsValidated` 17, and 30 more |
| `rabbids::AI_Spawner_Template` | 11 | 486 | `Exec_ChangeZombiPerception` 212, `Test_SpawnerTemplateStatusGet` 154, `Exec_RemoveSpawnedZombie` 57, `Exec_WakeUpSleeper` 22, `Test_ZombieHasTarget` 19, `Test_ZombieHealthRatio` 7, `Test_ZombieScanState` 4, `Exec_PlayAnimation` 4, `Test_JammerDeathIsFinsihed` 3, `Exec_Screamer_ForceScream` 3, `Test_JammerHasBeenScanned` 1 |
| `rabbids::Door` | 14 | 412 | `Test_DoorIsOpening` 62, `Test_DoorIsOpened` 57, `Test_DoorIsUnlocked` 53, `Exec_CloseDoor` 52, `Exec_UnlockAll` 51, `Test_DoorIsLocked` 43, `Exec_OpenDoor` 27, `Test_DoorIsClosed` 22, `Exec_RealLock` 20, `Exec_Lock` 11, `Test_PlayerTryToOpen` 7, `Test_DoorUnlockFailed` 5, `Test_DoorIsClosing`, `Exec_Break` |
| `rabbids::Dialog` / `DialogManager` | 2 | 312 | `Exec_Dialog_Play` 267, `Exec_PlayDialog` 45 |
| `rabbids::AppInventory` | 4 | 121 | `Test_IsItemInInventory` 109, `Test_HasWeaponInHand` 10, `Test_HasObjectInHolsters`, `Exec_InventorySetNaked` |
| `rabbids::Sequencer_LD` | 2 | 86 | `Test_SubSeqOver` 82, `Test_SeqOver` 4 |
| `rabbids::APPMacroMap` | 7 | 77 | the map's current place 32, new-area notices 23, links 11, sewers 7, objective 2, a manhole test, a shelter |
| `rabbids::AI_Mover` | 2 | 58 | `Exec_Move` 55, `Test_IsOver` 3 |
| `rabbids::EnemyManager` | 4 | 49 | `EnemiesZombiSeePlayer` 34, `EnemiesZombiLastOneIsDead` 11, `EnemiesZombiGrabPlayer` 3, `Exec_RemoveAllPlayerZombies` 1 |
| `rabbids::TutorialManager` | 1 | 49 | `Exec_DisplayTutorial` |
| `rabbids::AI_Horde` | 4 | 30 | `Test_WaveThreshold` 19, `Test_HordeAllIsDead` 5, `Exec_OnOffWave` 3, `Exec_KillWave` 3 |
| `rabbids::WeatherManager` | 4 | 29 | `Test_IsRaining` 12, `Exec_LightWeather` 8, `Exec_HeavyWeather` 5, `Exec_StopWeather` 4 |
| 14 more classes | 18 | 109 | `TrigExec_ObjectDestroy` 26 (`GPE_Destructible_Gen`), `Exec_DisplayInteractMessageWithDRC` 11 and `Exec_DisplayDRCTutorial` 6 (`DRCManager`), `Exec_CCTV_Apply` 12, `Exec_AddNewNotebookPage` 11, `Exec_RessourcesManager_Reroll` 9, `Test_IsOn` 7 (`InteractiveObjects`), `Exec_NavLinkEnable` 4 / `Exec_ChangeLinkType` 3 (`Crossable_Gen`), `Exec_NoDialogByMission` 5 / `Exec_AddItem` 2, `Test_IsLoaded` 3 / `Test_IsLoading` 1 (`DynLoading`), `Test_IsC4Explosed` 4, `Test_HasUsedSonarSinceLessThanOneSecond` 2, `Test_PaffableOnPaf`, `Exec_ComputeStartStop` (`SND_DistancePlayer`), `Exec_CCTV_UnlockDeeLetters` |

The flow's own methods (`sharedLib::`): `Exec_ActivateMissionObjective` `0x1001B1F0`, `Exec_ValidateMissionObjective` `0x1001BF40`, `Exec_ValidateMissionInSilence` `0x1001BF10`, `Exec_ValidateMissionObjectiveInSilence` `0x1001BF70`, `Exec_ResetMission` `0x1001BB20`, `Test_MissionIsActive` `0x1002E5B0`, `Test_MissionIsValidated` `0x1002E5E0`, `Test_MissionObjectiveIsActive` `0x1002E610`, `…IsValidated` `0x1002E640`, `Exec_GameOver` `0x1001B730`, `Exec_SaveAndGoToMainMenu` `0x1001BBB0`, `Exec_LaunchCredits` `0x1001B8E0`, `Exec_DisplayRebirthMessage` `0x1001B5E0`, `Exec_IntroducePlayerCharacterName` `0x1001B820`, `Exec_ReloadWorldBeforeDying` `0x1001BAC0`, `Test_CanReloadWorldBeforeDying` `0x1002E010`, `Exec_SetSpecificRebirthRule` `0x1001BC40`, `Exec_CancelSpecificRebirthRule` `0x1001B4C0`, `Exec_StartRebirthLoading` `0x1001BD90`, `Exec_ShortcutLoadingLocking` `0x1001BCA0`, `Exec_AddSurvivorScorePoints` `0x1001B460`, `Test_PlayerRebirth` `0x1002E9A0`, `Test_PlayerResumeSavedGame` `0x1002E9D0`, `Test_GameflowOutro` `0x1002E340`, `Test_IsSurvivorMode` `0x1002E550`; `Sequencer_LD`'s `Test_SeqOver` `0x10248540`, `Exec_SeqStart` `0x10248510`, `Test_SubSeqOver` `0x10248570`; `DynLoading`'s `Test_IsLoaded` `0x101B0FC0`, `Exec_Load` `0x101B0F90`; `SynchroLoading`'s `Exec_Load` `0x101B4500`; `EnemyManager`'s `Exec_RemoveAllPlayerZombies` `0x102908A0`.

**Package 6, round 4's methods** [V] (each in the class's file; what isn't mirrored: [../../deviations.md](../../deviations.md) T89):

- `Test_ObjIsOnScreen` (`0x1002E730` → `0x100324B0`) {`m_objToCheck`, `m_margeUpDown`, `m_margeRightLeft`, `m_debug`}: the object's box in viewport 0's view (`OBJ_BVView3Dto2DRect`, 1059, `0x6CCF80`: its bounding box `0x631930`, ±0.2 without one, projected corner by corner through the view `0x48AEA0`, which misses one corner, known-bugs #112; true when a corner is on screen), false when both its x lie within `m_margeRightLeft` of the left edge or of the right, or both its y within `m_margeUpDown` of the top or the bottom; with `m_debug` the corners drawn (`STR_Display_W`). M01's Prepper waits on it for the CCTV monitors (`TargetMission_brief($DAD)`) before his brief.
- `Test_EnemiesNumber` (`0x1002E190` → `0x100308F0`) {`m_Comparison`, `m_Number`, `m_EnemyType`}: the enemy manager's count of the type (`+0x194`) equal to (0), above (1) or below (2) `m_Number`. `Test_IsOnePlayerAlive` (`0x1002E4F0` → `0x10031080`): a player's actor with health above 0.
- `Test_PivotInBV` mode 1 (`0x1002FCC0`): the key type's pivot (0: the first-person puppet's template `Puppet_HM_First.obj` `A8D00496`; 1: the zombies' `Zombie_puppet.obj` `8AD01CA0`; 2: `m_pivot`), none making the test false; then the objects the zone's first ZDE modifier holds by their position (`ZDE_OverlapSnPBvPosGetAllObj`, 2401, `0x80ABF0`: the overlapping pairs' objects whose position the zone holds, at most 30): for 2 one whose rank-0 or rank-1 AI instance is of a class of the pivot's (`0x10031250`), else (`0x10031440`) one with a `rabbids::HumanPuppetFPS` (0) or a `rabbids::BunnyPuppet` (1; a player's zombie, its actor's `+0xE7A`, only with `m_IncludeZombiePlayer`), each with the life type (`0x10031540`: an instance that's a `rabbids::Puppet` with an actor whose health is above 0 for 2, at most 0 for 1). M01's objective 6 ("Kill Infected") waits on a dead zombie in `ZDE_Kill LastZombie_lastsurvivor`; M03's dust waits on live ones.
- `Exec_ForceItemHasBeenSeen` (`0x1001B6A0` → `0x1001FDC0`) {`m_Item`}: game player 0's items seen (`0x10199D90`, without the notice: [../inventory.md](../inventory.md) 13).
- `rabbids::CCTV_Office`'s `Exec_CCTV_Apply` (`0x10183250` → `0x10183370`) {`apply`}: its object applied or not, then the HUD's active text emptied (`0x1012E530(0, "", −1)`).
- `rabbids::DRCManager`'s `Exec_DisplayDRCTutorial` and `Exec_DisplayInteractMessageWithDRC`: [tutorials.md](tutorials.md) 3. `rabbids::APPMacroMap`'s seven: [macro_map.md](macro_map.md).

**Package 6, round 5's methods, the scanner** [V] ([../scanner.md](../scanner.md) 7; what isn't mirrored: T90): `Test_EnterScanner` / `Test_ExitScanner` (`0x1002E220` → `0x10030AD0`, `0x1002E2E0` → `0x10030BE0`: the DRC manager's `+0x6E0` bits 7 and 8, the scanner opened or closed the frame before), `Test_ScanObject` (`0x1002EA60` → `0x10034140`) {`m_ScanType`, `m_ObjectToScan`}: the object's `rabbids::ScannerPickable`'s state, `Test_ObjectIsScannerAnalyzed` (`0x1002E790` → `0x10032A90`) {`m_ObjectToScan`}: analysed (4 or 5); `Exec_ResetScanState` (`0x1001BB80` → `0x10021FD0`) {`m_Object`}: state 0, a candidate again; `Exec_MiniMap_Objective_Set_Floor_ID` (`0x1001B9A0` → `0x10021240`) {`m_miniMap_Objective`, `m_floor_ID`}: the `rabbids::MiniMap_Objective`'s floor (the struct path, param[2] `0xA423B612`, would pass `m_floor_ID != 0`: not taken).

**The fade** (`Exec_StartFade`, `0x1001BD00` → `0x10022C70`) {`m_Way`, `m_Duration`, `m_Color`, `m_SMX_ID`} [V the gamecode; the drawing is the post chain's]: the SFX manager's `0x1028E960` (the AI manager's `+0x4C`). Way 0 only checks the last fade's time (`+0x94C`, cleared once `TIME_Elapsed`). Otherwise it keeps the parameters (`+0x93C..+0x948`) and the time (`TIME_Get`), then walks every loaded world (`WOR_CountGet`, 1798, `0x6B25F0`) and each of its modifiers of class `0x28` (`WOR_MDFGetByIndex`, 1813, `0x755AB0`: the world's render-parameter `.rdp` modifiers) whose ID (`MDF_IDGet`) is 10 for `m_Color` 0 (the black fade) or 11 for 1 (the white): way 1 sets its parameter `0x68` (the fade out) to `m_Duration`; way 2 sets `0x67` (the fade in) to it, and `0x68` to 0.5 when it's 0; then `MDF_ControlApplySet(way == 2)`. So a fade to black applies the black modifier, whose settings (`FadeBlack.rdp`: the fullscreen colour, opaque black) win by priority, and the post chain's **timed cross-fade** (postprocess.md, Timed cross-fades: over the incoming source's fade in, or the outgoing one's fade out) draws it; the fade back removes it over its fade out. Its sound: without `m_SMX_ID` (−1), a fade to black with a duration starts the SFX manager's object's first sound kit item (`OBJ_MDFGet` 0x16, `SND_InstanceRqPlay`, kept at `+0x938`) and a fade back stops it (`SND_InstanceStop`) or plays item 1; with `m_SMX_ID` that item of the manager's list (`0x10039F00`). **Not mirrored yet** (the note in the flow's log stands in): the engine has no run-time world modifiers of class `0x28` (it reads the `.rdp` world modifiers applied at start into the scene's settings, postprocess.md), no `WOR_CountGet` / `WOR_MDFGetByIndex`, `MDF_Setf` for their fade times or `MDF_ControlApplySet` on them, and no timed cross-fades. With those, the gamecode's part is `0x1028E960` as above.

## 3. `rabbids::Sequencer_LD` [V]

**The class** (hash `0x805CBE1E`, 0x80 bytes; registration `0x10249500`, constructor `0x10248740`, vtable `0x103448B0`: reset vt+`0x10` `0x10248F80`, update vt+`0x48` `0x102488C0`). Fields: `m_Sequences` (`+0x30`: data `+0x34`, count `+0x38`), `m_AllSequencesComplete` `+0x40`, `m_Reinit` `+0x41`, `m_DeactivateObjectWhenComplete` `+0x42`, `m_Save` `+0x43`, `m_SkipActivate` `+0x44`, `m_SkipDeactivate` `+0x54`, `m_SkipTriggers` `+0x64`; run time `+0x74` a cursor, `+0x78` "save on change" (`m_Save` or any sequence's `m_Save`, not with `m_Reinit`).

**A sequence** (`rabbids::Sequencer_LD::Sequence`, `0x5EAD0C14`, 0x88 bytes, `0x10249170`): `m_Name` (a wide string, the designer's note), `m_FinishedSequences` (`+0x04`, indices of this sequencer's sequences that must be complete first), `m_ActivationDelay` `+0x14` with `_RandomMin` / `_RandomMax` `+0x18` / `+0x1C` and the current delay `+0x20`, `m_ActivationTriggers_StillTrue` `+0x24`, `m_ActivationTriggers` `+0x28`, `m_LogicalConnector` `+0x38`, `m_ExecutionDelay` `+0x3C` and its current `+0x40`, `m_ExecutionTriggers` `+0x44`, `m_SequenceComplete` `+0x54`, `m_ConditionsValidated` `+0x55`, `m_Save` `+0x56`, `m_Skip` `+0x58` (`rabbids::Bypass_LD`: `m_ToActivate`, `m_ToDeactivate` objects and `m_ExecTriggers`).

**The update** (`0x102488C0`, every frame while the sequencer's AI modifier applies):

```
if every sequence is complete:
    m_Reinit ? 0x10248BA0(no random, re-apply)          // every sequence reset, the object or modifier applied again, saved
             : 0x10248A70(1)                             // m_AllSequencesComplete; saved if +0x78 and m_Save; then switched off:
                                                         // the AI modifier (MDF_ControlApplySet) or, with m_DeactivateObjectWhenComplete,
                                                         // the object (OBJ_ControlApplySet)
    return
for each sequence not complete:
    if one of m_FinishedSequences (a valid index) isn't complete: skip it
    if current activation delay > 0: delay -= dt
    else if not m_ConditionsValidated: m_ConditionsValidated = activation test (0x10248A00)
    else if current execution delay > 0: delay -= dt
    else if not m_ActivationTriggers_StillTrue or the activation test passes again:
        execute (0x10248B10): every execution trigger run in order, the sequence complete,
        and if +0x78 and its m_Save, the sequencer's state saved (0x101C0190)
```

**The activation test** (`0x10248A00`): counts the activation triggers that have a bound method and return non-zero. `m_LogicalConnector` 0 (AND): true when that count equals the list's length, so an AND list with an empty or unbound trigger never passes [V] (4 sequences in the data, [../../known-bugs.md](../../known-bugs.md) #101); 1 (OR): true when the count isn't 0; any other value: false. An empty AND list passes at once. A test runs once per frame while it's evaluated, then the sequence latches `m_ConditionsValidated` and waits out its execution delay without testing again unless `StillTrue` (so a zone entered and left during the delay still fires).

**The reset** (`0x10248F80`, the AI instance's vt+`0x10`): every sequence's delays back to their data values, its flags cleared; the activation delay becomes `|MTH_FloatRand(min, max) + delay|` (min and max swapped when reversed); then all re-armed (`0x10248BA0(1, 0)`). Data quirk: some sequences' random bounds hold the integer 2 in a float (`2.8e-45` s, e.g. `Trigger_ScreamerWhatever`'s dialogue steps) [V data], which adds nothing.

**Its methods**: `Test_SubSeqOver` {`m_Sequence`, `m_ReverseTest`, a one-byte bool} (`0x10248DB0`: a sequence of a named sequencer complete, or not; its index test is `index > 0`, so sequence 0 never reads as complete, [../../known-bugs.md](../../known-bugs.md) #105), `Test_SeqOver` (`0x10248DA0`: all of it), `Exec_SeqStart` (`0x10248B80`: every sequence re-armed with the random delays and the sequencer applied again; 1). **Its save** (`0x101C0190` → the current map's record list `0x18`, keyed by the object, `0x101B7600` → `0x10248D30`): `complete` = `m_AllSequencesComplete`; else `details`, one byte per sequence, bit 0 set for a complete sequence with `m_Save` (saves.md 3). **The restore** is the init (vt+`0x14`, `0x10248F40`: when `+0x78`, `0x101BE640` finds the object's record in the current map's, `0x10248CA0`): a complete sequencer is completed again without saving (`0x10248A70(0)`) and its bypass replayed (`0x10248610(m_SkipActivate, m_SkipDeactivate, m_SkipTriggers)`, then `0x1024E330`, `0x1014D960`); otherwise each sequence whose bit is set is marked complete and its own bypass (`m_Skip`) replayed (`0x1024E330`) [I: the bypass's argument].

**`m_Skip` / `m_SkipActivate` / `m_SkipDeactivate` / `m_SkipTriggers`** (the bypass: objects to apply, objects to un-apply, execs) aren't read by the update: they're how a loaded save puts the world back as a done sequence left it (above), since a done sequence doesn't run its execs again.

**In the engine** (package 2, [plan.md](plan.md) 2): `ai::Trigger` (`rabbids/scripts/trigger.cpp`: the binding, the run, the parameters' view and the decoded state a method keeps in it, `+0x78`), the method table (`rabbids/scripts/methods.cpp` registers a class's records with the class registrator, `ai/class_registrator` keeps them by class and name hash), `rabbids::Sequencer_LD` (`rabbids/scripts/sequencer_ld.cpp`: the update, the activation test with #101, the execution, the completion, the re-arm and the reset with their random delays, the three methods with #105), and the generic methods of `sharedLib::TriggerTest` (`Test_AlwaysTrue` / `False`, `Test_Timer`, `Test_PivotInBV`, `Test_OBJ_CustomBits`, `…MultipleCustomBits`, `Test_MultiGAOApply` / `Render`: `trigger_test_objects.cpp`) and `sharedLib::TriggerExec` (`Exec_GaoControlFlagSet`, `Exec_MdfActive` / `Visible`, `Exec_OBJ_MultipleCustomBitsSet`, `Exec_Teleport` / `TeleportSight` / `Teleporter`, `Exec_DuplicateObj`, `Exec_PlaySnd`, `Exec_StartFade` as a note: `trigger_exec_objects.cpp`). What isn't mirrored (the other methods, the saves, the fade): [../../deviations.md](../../deviations.md) T75. `zd_player --seq` prints each sequence as it completes.

Sizes [V data]: 797 sequencers, 1,614 sequences, 5,423 triggers (4.3 per sequence). The largest: `LD_MissionObj_SEQ_M01` (21 sequences), `SEQ_Walkthrough_Mission_01`.

## 4. The other trigger owners [V data]

| Class | Objects with triggers | Triggers | Lists |
|---|---|---|---|
| `rabbids::Door` | 203 | 736 | the locks' `trig_exec_lock` / `_unlock` and the door's own ([../../gpe/doors.md](../../gpe/doors.md), [../../gpe/commodes.md](../../gpe/commodes.md)) |
| `rabbids::ActivatorEvent` (cinematic events, `CineEVT_*`) | 200 | 260 | `m_Start_TriggerTest` (its start), `m_Start_TriggerExec`, `m_Stop_TriggerExec` (run when it ends: the credits, the main menu, the next sequence), with `m_Start_Fade` / `m_Stop_Fade` |
| `rabbids::MusicPlayer` | 153 | 260 | its start and stop tests |
| `rabbids::GPE_Destructible_Gen` | 28 | 168 | on destruction |
| `rabbids::InteractiveObjects` | 38 | 121 | its panels' (`m_Oneshot_Panel`, `m_Timer_Panel`, `m_On_Panel`, `m_Off_Panel`: `m_TriggersNeeded`, `m_Triggers`) |
| `rabbids::DynLoading` | 92 | 92 | `m_TriggerTest` (streaming.md 3) |
| `rabbids::AI_Spawner_Template` | 68 | 76 | its own triggers |
| `rabbids::AI_Horde` | 25 | 64 | its waves' |
| `rabbids::Sondra` | 2 | 59 | M10's ally |
| `rabbids::SynchroLoading` | 21 | 21 | `m_TriggerTest` (streaming.md 4) |
| `rabbids::PickableObject` | 13 | 14 | on pick-up |
| `AI_Paffable`, `RadarJammer`, `InteractiveBed`, `BunnyActor`, `GFX_LightAnim`, `Ladder`, `Section_LD` | 19 | 25 | |

Every one runs its lists through the same `0x102FE8D0` [V for the sequencer, `DynLoading`, `SynchroLoading` and the death's list; I for the rest]; the owner decides when.

## 5. Missions and objectives [V]

### 5.1 The data

`rabbids::MissionManager` (hash `0x2E5D4D94`, 0x130 bytes; registration `0x102E9D50`, constructor `0x102E5970` setting `DAT_1039602C`, vtable `0x1034F4C0`: init vt+`0x14` `0x102E8A60`, update vt+`0x1C` `0x102E8B50`), one object, `Mng_Mission.obj` in `_kit_interne`. Fields: `m_missions` (`+0x34`: data `+0x38`, count `+0x3C`), `m_ReminderDialogs` `+0x44` (`rabbids::ReminderDialogByMission`, 18 dialogues), `m_genericObjectives` `+0x54`, `m_displayTree` `+0x64`, the HUD's durations `+0x68`…`+0x7C` (mission activation 2 s, validation 3 s, deactivation 0.5 s; objective activation 7 s, validation 2 s, deactivation 0.5 s), `m_nextObjectiveActivationDelay` `+0x80`; run time `+0x90`/`+0x94` the activations to display, `+0xA0`/`+0xA4` the validations, `+0xAC` which shows, `+0xB4` the GamePad's mission recap (the DRC manager's application 21, `DRC_AppMissionRecap.obj`, its slot `+0x2A0`; its `+0x13C` = `0x101` marks a change), `+0xBC`/`+0xC0` the active missions.

- **A mission** (`rabbids::s_mission`, `0x3C` bytes in memory): `m_enumID` (its number), `m_name`, `m_nextMissionEnumID` / `m_nextMissionObjectiveEnumID` (what its completion activates), `m_OasisRank_Name` / `_Description` (its text lines), `m_HasGenericObjective_GetBackLostMissionItems`, `m_objectives` (`+0x2C`/`+0x30`), `m_active`, `m_validated`.
- **An objective** (`rabbids::s_objective`, `0x50` bytes): `m_enumID`, `m_name`, `m_nextObjectiveEnumID` (activated when this one is validated), `m_nextObjectiveActivation_Delay` (−1: the manager's), `m_type` (0 a plain objective, 1 an item to get, `m_itemType`: the survivor kit 520, the bat 6, the badges 523 / 524, the books 527 / 528, the keycard 525, the fuel 531, the medicine 505, the doctor's eye 535, the letters 608–614; 11 in the old lists), `m_genericObjectiveType`, `m_OasisRank_Text` / `_Voice` / `_VoiceRebirth` (the HUD line and the Prepper's voice line, another when reborn), `m_MiniMapObjective`, `m_MacroMapSector` (the map's sector: 0 the Safe House … 20), `m_ScoreReward` (10–500), `m_active`, `m_validated`.
- **The generic objective** (`m_genericObjectives`, one): "Get Back Lost Mission Items" (type 1, item 516, generic type 1): the dead survivor's bag (death.md 4) [I: what activates it].

The 22 missions are listed in [campaign.md](campaign.md) 3 (19 campaign missions, 18 of them played). Objectives per mission: 8, 11, 2, 7, 1, 8, 3 (cut), 6, 5, 12, 7, 4, 3, 2, 8, 2, 2, 10, 1 for missions 1 to 19; 102 in all. The enums' ids are the save's (`rabbids_save::Mission` `missionId`, `Objective` `objectiveId`).

### 5.2 Giving, tracking and completing

- **Activate** (`Exec_ActivateMissionObjective` {`m_mission`, `m_objective`} → `0x1001E570`): the mission and objective found (`0x102E6BB0`); `0x102E7070`: the mission activated if it wasn't (`0x102E5FC0`: `m_active`, a display entry queued `0x102E9A40` with the activation duration, the objective activated `0x102E60A0`, the AI director told `0x102E2950(5, mission)`), the mission added to the active list (`0x102E6190`).
- **Validate** (`Exec_ValidateMissionObjective` → `0x10023F50` → `0x102E71B0`, needs the mission recap `MM+0xB4`; only a plain objective, `m_type` 0, item objectives complete by the inventory's count): the objective's `m_validated` and display flag set (`+0x38` = `0x101`), and if it's the mission's last (its id equals the objective count), the mission's completion `0x102E7C00` (the progression mask of the difficulty in `rabbids_save::Global` — chicken / normal / survival —, the UbiServices progress, the completion percentage); every player gets the objective's `m_ScoreReward` ("Objective reward"). A validated objective can't be validated again.
- **In silence** (`Exec_ValidateMissionInSilence` `0x10023EE0` → `0x102E8650` for a whole mission, `…ObjectiveInSilence` `0x10023FF0` → `0x102E8740`): the same without the HUD or voice. Later missions use it to mark earlier ones done when the player starts there (the "mission manager" sequencers, campaign.md 3).
- **Reset** (`Exec_ResetMission` → `0x102E7560`).
- **The update** (`0x102E8B50`): nothing unless the game flow is in play (`GF+0x84`: bit 5 set, bits 6, 4 and 3 clear); in a continued game (`GF+0xDC` 1 or 2) the mission's reminder (`0x102E72C0`, `m_ReminderDialogs`) after 15 frames, once; for each active mission (`0x102E80D0`): every active objective that's done (`0x102E8240`, with player 0: a plain one validated, an item one when the inventory holds its item) completes (`0x102E83F0`: inactive and validated, its validation banner, its marker off) and activates its `m_nextObjectiveEnumID` after its delay (its own, else the manager's `m_nextObjectiveActivationDelay`; `0x102E60A0`); in mission 18, once the inventory counts 7 of item `0x218` (the letters), objective 9 is activated when it isn't active or validated; a mission whose objectives are all validated leaves the active list, completes (`0x102E82C0`: validated, its banner, the progression mask) and **activates its `m_nextMissionEnumID` / objective** (`0x102E7070`) when both are set. So `Exec_ValidateMissionObjective` only marks an objective (validated and still active): its banner and the next objective come with the update, and only for a mission in the active list. Then the banners (below), once the flow's flag bit 0 has been set for a second.
- **Tests** read `m_active` / `m_validated` (`Test_MissionIsActive`, `…IsValidated`, `Test_MissionObjectiveIsActive`, `…IsValidated`).
- **Saving** (`0x102E7850` into `SM+0xD60`, the profile's `missionProgression`: per mission {`missionId`, `active`, `validated`, `objectives` [{`objectiveId`, `active`, `validated`}]}) and the restore at the init (`0x102E8A60` → `0x101BE270`).

**The banners** (`0x102E7A60`, `0x102E7B90`, `0x102E7E50`, the update's end): an entry (0x24 bytes: kind 0 a mission's, 1 an objective's; phase 1 activated, 0 validated, 2 going off; the mission's and objective's indices; a "superseded" flag; its time, duration and start delay) goes on the missions' queue (`+0x8C`) or the objectives' (`+0x9C`); a validation supersedes the same mission's or objective's activation still queued (its time jumps to 999). Once the flow's bit 0 has been set for a second and the game manager has a HUD, the recap is shown (`displayRecapEvent` "1" … "0", the sound kit's item 1) while either queue holds something and hidden (… "0", item 2) when both are empty; one queue's first entry steps at a time (`+0xAC`: the missions' when set), the other's when it's empty: its events once (`displayRecapObjectiveEvent` for an objective, with item 3 at its "on", and the mission's line with `displayRecapSubEvent`, "on", "validate", then "off" / "offToutNu"; the mission's line not sent "off" when the next entry is the same mission's), its time while the HUD's gauges show, then its going off (the deactivation's duration, 0.5 s) unless it's superseded or (an activation) **while the player has no backpack** (`0x102E6FF0`: the DRC manager without `0x102AC010`'s backpack or multiplayer bit, so an activation's banner stays up until its validation supersedes it); over, it leaves its queue and the turn passes. The lines are the mission texts' file (the player manager's `m_LocalizationMenuBank`'s file 2: the mission's `m_OasisRank_Name`, the objective's `m_OasisRank_Text`, sub-entry 0).

**In the engine** (package 3, [plan.md](plan.md) 2): `rabbids::MissionManager` (`rabbids/missions/`: the data, the init and reset, activate, validate, in silence, reset, the tests, the update's chaining and mission 18's letters, the completion's progression mask in the save manager's stand-in; the banners, `mission_display.cpp`, through the HUD's recap events, `hud/hud_recap.cpp`), the mission methods of `sharedLib::TriggerExec` and `TriggerTest` (`rabbids/scripts/trigger_*_missions.cpp`) and `KeyByMission`'s pick (`0x101B1B70`, `0x101B1F40`, `rabbids/flow/key_by_mission.cpp`). What isn't mirrored (the save, the AI director, the voices, the scores and achievements, the GamePad's recap and map): [../../deviations.md](../../deviations.md) T76. `zd_player --missions` prints the missions' changes and the banners.

**The minimap's objective markers** are separate objects (`rabbids::MiniMap_Objective`, 126, the `LD_MissionObjective_NN` objects): the sequences apply, move (`Exec_Teleport`) and floor them (`Exec_MiniMap_Objective_Set_Floor_ID`) as objectives change.

### 5.3 How they drive the world [V data]

Through the sequencers' execs, never by the mission manager itself: doors (`Exec_UnlockAll` / `Exec_OpenDoor`, e.g. M01's card-lock door opens when the area is secured), spawners (`Exec_GaoControlFlagSet` on an `AI_Spawner_Template`: the subway's roamers when M01's objective activates, the M02 crawlers and the hanged man when the player enters the supermarket), the streaming objects (M02's `Exec_MdfActive` on `AI_DL_SafehouseRoomtoSafehouseSUB`, [../../levels.md](../../levels.md)), cinematics (`CineEVT_*`: M01's rebirth teleport and `CineEVT_RTC_Rebirth_FirstSurvival`), the Prepper's messages (`Exec_PlayDialog`, `Exec_Dialog_Play`, `Exec_DisplayInteractMessageWithDRC`, `Exec_DisplayTutorial`), the HUD and map (`APPMacroMap`, the minimap markers).

**The Safe House's objective lights**: M01's sequences switch `LD_OMNI_PrepperPAD` off once the pad is taken and the card doors' red and green lights (`VFX_DoorCardGrid_LightRed/Green…`) with their locks. No trigger names the objective placeholders (`LD_Place_Holder_CCTV_Objective`, `…_Upgrade_DRC_Objective`, `…_KeyCard_Objective`, [../../levels.md](../../levels.md)); they're `rabbids::InteractiveObjects` whose one-shot panel applies a cinematic (the CCTV placeholder: `CineEVT_CCTVmonitor_M02_HackThe Box`, M02's briefing). What switches their green and red spots stays open (plan.md 3).

### 5.4 What the zombie types wait on [V data]

- **`Exec_Screamer_ForceScream`** (3): M02's `Trigger_ScreamerWhatever` (when the supermarket's exit teleport door opens: `Spawn_Mission2_SuperScream` applied, then forced to scream and given vision capacity 1), M11's `LD_ZDE_SpawnZombi($EFD)` (`Spawn_Mission11Screamer`, on its zone), M17's `SEQ_Screamer` (on `LD_ZDE_Screamer`: `Exec_ChangeZombiPerception` vision 0, no duration, then the scream).
- **The stuck zombie** (`Spawn_Mission_02UnderRideau`): applied at load; M02's `LD_ZDE_CrawlerPerception` switches it off when the player goes through the supermarket's entrance teleport door (with the crawler and the hanged man on and objective 8 validated). Nothing opens a shutter over it.
- **`Exec_ChangeZombiPerception`** (212) is the most used spawner exec: the blind and omniscient set-ups of [../zombies.md](../zombies.md) 5 come from it (known-bugs #43).

## 6. The engine's SCR scripts [V format and frame entry; execution port pending]

LyN's own scripting: a model (`.mdl`, `MDL_` v1, 23) lists its rule files and libraries; a rule file (`.eru`, `ERU_` v3, 36, about 105 KB) holds compiled rules (named entry points, bytecode, the objects and curves it references by key); libraries of shared procedures (`.efg`, `EFG_` v1, 15: `LD_Global_LIB`, `LD_Obj_LIB`, `LD_Trigger_LIB`, `LD_TriggerExec_LIB`, `LD_Text_LIB`, `LD_Zombi_LIB`, `LD_Door_LIB`, `LD_Sound_LIB`, `LD_Mission_LIB`…, 93 KB; `.efc` 6 and `.efl` 3 more, 40 KB, the Tower's helicopter and sniper scripts); an instance (`.ins`, tag `SCR` v1, 23) binds a model to a world with its variables' values (curves, objects), as a world modifier in the world's `.mdf`. The exe interprets them (the `SCR_eval_*` keywords: jumps, calls, fields, arithmetic). `0x45B830` is the boot function that selects `/nocpp`, not the interpreter. The rule-list loader is `0x6F10D0` (`ERU_` resource v3, internal rule-list version 4 in the Front Gates files); `0x6F1AE0` reads a rule's variables and `0x6F22D0` sizes its compiled nodes. Its 0x40-byte rule records carry flags/group/rank, variables, name, three compiled node streams with parallel debug streams, and section-apply. `0x6EDD90` widens the shipped 32-bit nodes before evaluation. `0x6F0210` reads a model's variables, up to five init functions, four 0x80-byte banks and typed references; rule lists have reference role −3. `tools/zombi/scr.py` and the engine's `scr/format.cpp` now parse all shipped `.eru` (36), `.mdl` (23), `.ins` (23), `.efg` (15), `.efl` (3), and `.efc` (6) files. `tools/check_scr.py` and `zd_scr <Data> --check` both validate that inventory. Two pause `.eru` files have only four zero bytes and no rules. The reader preserves each compiled word and its variable descriptor and does not execute a rule yet.

The frame entry is `0x638EC0`, called by `0x638DE0` or `0x638E10` according to the SCR modifier's `0x10000` flag. It advances five active slots, subtracts the frame delta (`DAT_00D93A64`) from pending waits, evaluates runnable input/output/exec sections and maintains the active-rule list. `0x63A5F0` dispatches expressions. `0x657520` registers opcode handlers by number and name: `0x081C0000` is `SCR_eval_KEYWORD_wait`, `0x08220000` is `call`, `0x08230000` is `inprocstack`, `0x08340000` is `jumpfalsesp`. The rules call the library's 29 `LD_*` procedures (`LD_OBJ_Apply`, `LD_Test_ActorPivotInBV`, `LD_Zombi_StatusGet`, `LD_PlayDialog`, `LD_SOUND_Play`, `LD_Door_IsOpen`, `LD_Test_MissionObjectiveIsActive`…), which reach the engine through the AI function table's script wrappers ([../../recon.md](../../recon.md)) [I: the call path].

The engine's `scr::Program::load` now follows the instance's model reference and the model's typed roles: −3 for `.eru`, −2 for `.efg`/`.efl`, −1 for `.efc`; it also reads the five init-function keys. `zd_scr <Data> --check` resolves the complete graphs for all 23 shipped instances. This loader has no gameplay effect: these instances are not inserted into the object pass. `0x6178A0` shows that a model reinit resets the five slots and all rule-state records before evaluating again; `0x638EC0` runs the active slots and selected rules each frame. `0x6F22D0` sizes compiled nodes for `0x6EDD90`'s widening and is not itself the execution loop. [V]

The base type opcode table is registered at `0x618F30`, before the SCR keyword/native table at `0x657520`: scalar literals `0x00140000`, `0x00150000` and object-reference literals `0x00190000` use `0x746EA0`; strings `0x00170000` use `0x700120`, rule literals `0x00340000` use `0x700060`. `0x63A5F0` executes a compiled stream through that registry with an address stack. A first isolated `scr::Evaluator` implements only the traced scalar handlers: local variables (`0x6F9BB0`), four-byte assignment and its stack reset (`0x6F4340` → `0x63A5B0`), integer equality/less/not/negation (`0x6F8A40`, `0x6F8D20`, `0x6F93E0`, `0x6F9350`), float addition/multiplication (`0x6F73B0`, `0x6F7020`), jumps (`0x6F9750`, `0x6F9890`, `0x6F9B40`) and wait (`0x6FCE50`). `zd_scr --vm-check` exercises assignment, a false branch and a 0.5-second wait. The evaluator stops on an unsupported opcode and is intentionally **not connected to live scripts**. Function calls, globals, compound values, the native registry, rule selection and persistence are still required before thunder or any other SCR gameplay can run. [V]

| World (instance) | Rules | What they do |
|---|---|---|
| `MBukPaBF_Topo_GEN` (Buckingham front) | `SCR_thunder`, `SCR_thunder_script`, `SCR_MBukPaBF_Topo_GEN_Rules` | thunder and lightning, a container door |
| `MBukPa_M04M05_LD` | `SCR_MBukF_M04_Rules` | M04: the armored zombie's intro, the door-break spawns, the backpack dialogue |
| `MBukPaBH_M06_FirstSample_LD` | `DialogDocM06` | M06's doctor dialogues |
| `BrickLane_CommonRavensFlat` | `SCR_Elevator_Rules` | **the Ravens Flat lift** (M08) |
| `MThaTo_M10_CallForEvac_LD`, `Thames_Mission_Gen` | `M10_Evac`, `M10_Dialog`, `M10_Labyrinth`, `M10_Traitor`, `M10_Persistance`, `M10_BlackLight`, `M10_Sondra_Cover`, `SCR_Thames_Mission_Gen_Rules`, the helicopter and sniper scripts | **M10's evacuation defence** (spawn waves, Sondra, the failed-evacuation cinematic), its maze and dialogues |
| `M12_LD` (Nursery) | `SCR_Mission01_B2`, `SCR_Checkpoint`, `SCR_Thunder_Scripted`, `SCR_Thunder_LIB`, `SCR_Bloom_Fog` | M12: the jammer, a checkpoint, thunder |
| `MBukPaPa_M15_ChaseTheDoc_LD`, `MBukPaBH_M15_ChaseTheDoc_LD` | `Jammer Random`, `DialDocRecorder` | M15 |
| `MThaTo_M17_RunToEvac_LD` | `SCR_M17_Dialog`, `SCR_M17_Evac_Final` | **M17's ending** (`CINE_EvacFinal`) |
| `MBukPa_M09_M10_LD`, `MBukPaOut_B_Topo_LD`, `BrickLane_CommonSupermarket`, `MThaToBe_Revisit_DAYNIGHT_LD` | small rules, a door, the revisit's dialogue | |
| 9 `…_Pause` instances | `*_Pause_Rules` (`LD_PauseWorldScript`) | pause their world's scripts with the game [I] |

So the first missions (M00–M03) need no SCR; M04, M06, M08, M10, M12, M15 and M17 do. The format and the interpreter are a research package of their own (plan.md 2, package 12).

## 7. Sizes per mission [V data]

Sequencers, their sequences and triggers, all triggers (sequencers' and other owners'), and the distinct methods used, by the worlds that hold them (a world named after one mission counts for it; "Area" the areas' own `_LD` / Topo worlds, used by every mission there; "Common" the regions' Common worlds and the kits):

| Worlds | Sequencers | Sequences | Their triggers | All triggers | Methods | SCR instances |
|---|---|---|---|---|---|---|
| M00 (Nightmare) | 18 | 53 | 164 | 170 | 25 | |
| M01 | 18 | 146 | 624 | 657 | 51 | |
| M02 | 40 | 59 | 202 | 239 | 40 | |
| M03 | 6 | 66 | 294 | 302 | 36 | |
| M04–M05 | 27 | 64 | 234 | 255 | 38 | 2 |
| M05 | 2 | 5 | 19 | 23 | 12 | |
| M06 | 29 | 59 | 175 | 199 | 37 | 2 |
| M08 | 61 | 82 | 261 | 307 | 31 | (the lift, Common) |
| M09 | 5 | 25 | 120 | 126 | 18 | |
| M09–M10 | 7 | 36 | 113 | 135 | 23 | 1 |
| M10 | 43 | 76 | 224 | 261 | 33 | 2 (+ Thames 2) |
| M11 | 18 | 51 | 227 | 251 | 37 | |
| M12 | 37 | 58 | 141 | 160 | 27 | 2 |
| M13 | 34 | 43 | 174 | 197 | 25 | |
| M14 | 34 | 83 | 240 | 258 | 19 | |
| M15 | 32 | 86 | 325 | 351 | 47 | 3 |
| M16 | 4 | 30 | 90 | 101 | 23 | |
| M17 | 17 | 38 | 106 | 114 | 19 | 2 |
| Revisit | 11 | 14 | 55 | 57 | 15 | 1 |
| Area (Topo) | 213 | 305 | 886 | 1,201 | 77 | 3 |
| Common, kits | 141 | 235 | 749 | 938 | 52 | 3 |
| **Total** | **797** | **1,614** | **5,423** | **6,302** | **150** | **23** |

The first playable path (every world any `M00_`, `M01M02_`, `M02_` or `M03M04_` state names in any slot: 126 worlds) holds 1,895 calls to **102 of the 150 methods**; `M03M04_` already covers the start of M04 in the Safe House.
