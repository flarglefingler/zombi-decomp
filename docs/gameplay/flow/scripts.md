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
| `rabbids::EnemyManager` | 4 | 49 | `EnemiesZombiSeePlayer` 34, `EnemiesZombiLastOneIsDead` 11, `EnemiesZombiGrabPlayer` 3 (mirrored: the music's tests, [../zombies.md](../zombies.md) 5.9), `Exec_RemoveAllPlayerZombies` 1 |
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
- `Test_AppsState` (`0x1002DF50` → `0x10030220`) {`m_apps`, `m_state`, `m_target`} reads the DRC app's state. M09 uses app 27, state 2, to validate “Use CCTV.” The type-17 target test is recorded in T286. See [macro_map.md](macro_map.md#9-safe-house-cctv-and-the-letters-of-dee).
- `rabbids::CCTV_Office`'s `Exec_CCTV_Apply` (`0x10183250` → `0x10183370`) {`apply`}: its object applied or not, then the HUD's active text emptied (`0x1012E530(0, "", −1)`).
- `rabbids::DRCManager`'s `Exec_DisplayDRCTutorial` and `Exec_DisplayInteractMessageWithDRC`: [tutorials.md](tutorials.md) 3. `rabbids::APPMacroMap`'s seven: [macro_map.md](macro_map.md).

**Package 6, round 5's methods, the scanner** [V] ([../scanner.md](../scanner.md) 7; what isn't mirrored: T90): `Test_EnterScanner` / `Test_ExitScanner` (`0x1002E220` → `0x10030AD0`, `0x1002E2E0` → `0x10030BE0`: the DRC manager's `+0x6E0` bits 7 and 8, the scanner opened or closed the frame before), `Test_ScanObject` (`0x1002EA60` → `0x10034140`) {`m_ScanType`, `m_ObjectToScan`}: the object's `rabbids::ScannerPickable`'s state, `Test_ObjectIsScannerAnalyzed` (`0x1002E790` → `0x10032A90`) {`m_ObjectToScan`}: analysed (4 or 5); `Exec_ResetScanState` (`0x1001BB80` → `0x10021FD0`) {`m_Object`}: state 0, a candidate again; `Exec_MiniMap_Objective_Set_Floor_ID` (`0x1001B9A0` → `0x10021240`) {`m_miniMap_Objective`, `m_floor_ID`}: the `rabbids::MiniMap_Objective`'s floor (the struct path, param[2] `0xA423B612`, would pass `m_floor_ID != 0`: not taken).

**The fade** (`Exec_StartFade`, `0x1001BD00` → `0x10022C70`) {`m_Way`, `m_Duration`, `m_Color`, `m_SMX_ID`} [V the gamecode; the drawing is the post chain's]: the SFX manager's `0x1028E960` (the AI manager's `+0x4C`). Way 0 only stops the last fade's clock (`+0x94C`) when it's still running (cleared while `TIME_Elapsed` is false; `0x1028EC70` the same). Otherwise it keeps the parameters (`+0x93C..+0x948`) and the time (`TIME_Get`), then walks every loaded world (`WOR_CountGet`, 1798, `0x6B25F0`) and each of its modifiers of class `0x28` (`WOR_MDFGetByIndex`, 1813, `0x755AB0`: the world's render-parameter `.rdp` modifiers) whose ID (`MDF_IDGet`) is 10 for `m_Color` 0 (the black fade) or 11 for 1 (the white): way 1 sets its parameter `0x68` (the fade out) to `m_Duration`; way 2 sets `0x67` (the fade in) to it, and `0x68` to 0.5 when it's 0; then `MDF_ControlApplySet(way == 2)`. So a fade to black applies the black modifier, whose settings (`FadeBlack.rdp`: the fullscreen colour, opaque black) win by priority, and the post chain's **timed cross-fade** (postprocess.md, Timed cross-fades: over the incoming source's fade in, or the outgoing one's fade out) draws it; the fade back removes it over its fade out. Its sound: without `m_SMX_ID` (−1), a fade to black with a duration starts the SFX manager's object's first sound kit item (`OBJ_MDFGet` 0x16, `SND_InstanceRqPlay`, kept at `+0x938`) and a fade back stops it (`SND_InstanceStop`) or plays item 1; with `m_SMX_ID` that item of the manager's list (`0x10039F00`). Mirrored (`SFXManager::fade`; the world blocks and the cross-fades: postprocess.md, Timed cross-fades and The fades); the flow's log notes each call (`--flow`). What isn't: deviations.md T166.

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

**After `WOR_Reinit`** [V]: a sequencer that completed switched its AI modifier off (above). The modifier's init (`0x7032B0`, from the object's `0x632250`) starts with `0x63EBC0`, which puts its apply flag back at the file's before the instance's reset (`0x10248F80`) clears the sequences. So an unsaved sequencer of a world the load keeps (the same state after a rebirth, a common world between two states) starts over; a saved one completes again from its record in its init (`0x10248F40`). The engine mirrors the flag since 2026-11-09 (`AiNative/AiNativeModifier.cpp`); before, such a sequencer stayed off for the session ([campaign](campaign.md) 6).

**The activation test** (`0x10248A00`): counts the activation triggers that have a bound method and return non-zero. `m_LogicalConnector` 0 (AND): true when that count equals the list's length, so an AND list with an empty or unbound trigger never passes [V] (4 sequences in the data, [../../known-bugs.md](../../known-bugs.md) #101); 1 (OR): true when the count isn't 0; any other value: false. An empty AND list passes at once. A test runs once per frame while it's evaluated, then the sequence latches `m_ConditionsValidated` and waits out its execution delay without testing again unless `StillTrue` (so a zone entered and left during the delay still fires).

**The reset** (`0x10248F80`, the AI instance's vt+`0x10`): every sequence's delays back to their data values, its flags cleared; the activation delay becomes `|MTH_FloatRand(min, max) + delay|` (min and max swapped when reversed); then all re-armed (`0x10248BA0(1, 0)`). Data quirk: some sequences' random bounds hold the integer 2 in a float (`2.8e-45` s, e.g. `Trigger_ScreamerWhatever`'s dialogue steps) [V data], which adds nothing.

**Its methods**: `Test_SubSeqOver` {`m_Sequence`, `m_ReverseTest`, a one-byte bool} (`0x10248DB0`: a sequence of a named sequencer complete, or not; its index test is `index > 0`, so sequence 0 never reads as complete, [../../known-bugs.md](../../known-bugs.md) #105), `Test_SeqOver` (`0x10248DA0`: all of it), `Exec_SeqStart` (`0x10248B80`: every sequence re-armed with the random delays and the sequencer applied again; 1). **Its save** (`0x101C0190` → the current map's record list `0x18`, keyed by the object, `0x101B7600` → `0x10248D30`): `complete` = `m_AllSequencesComplete`; else `details`, one byte per sequence, bit 0 set for a complete sequence with `m_Save` (saves.md 3). **The restore** is the init (vt+`0x14`, `0x10248F40`: when `+0x78`, `0x101BE640` finds the object's record in the current map's, `0x10248CA0`): a complete sequencer is completed again without saving (`0x10248A70(0)`) and its bypass replayed (`0x10248610(m_SkipActivate, m_SkipDeactivate, m_SkipTriggers)`, then `0x1024E330`, `0x1014D960`); otherwise each sequence whose bit is set is marked complete (`+0x54`) and its own bypass replayed: `0x10248CA0` passes `ECX` = the sequence's `m_Skip` (the sequence's `+0x58`, 0x88 bytes apart, from the sequencer's array at `+0x34`) to `0x1024E330` [V disassembly 2026-11-11, `0x10248D05..0x10248D11`; the record layout is the same as the temporary one `0x10248610` builds]. `0x10248610(this = a temporary record, sequencer+0x44, +0x54, +0x64)` copies the sequencer's `m_SkipActivate`, `m_SkipDeactivate` and `m_SkipTriggers` into the record (the lists at `+4/+8` and `+0x14/+0x18`, the triggers at `+0x24`), `0x1024E330` replays it and `0x1014D960` is the record's destructor, not a part of the replay. **The bypass** (`0x1024E330`, one function for the sequencer's three fields, a sequence's `m_Skip` and the `ActivatorEvent`'s, `ecx` the record: a list at `+4`/`+8`, a second at `+0x14`/`+0x18`, 8-byte elements, then the triggers at `+0x24`/`+0x28`, `0x80` each, `0x102FE8D0`): each element of the first list, when it isn't null and its reference resolved, takes the object's `vt+0x6C` (apply) and `vt+0x74` (render) with 1; the second list's, with 0; then each trigger with a method runs. The elements are references the loader's table resolved to the object it made, the placed one, so ours resolves each key with `levelObjectGet` (as `Trigger::bind`); it took `objectGet`, the model's lookup, which switched the template and left the placed object as it was (the fix of the `ActivatorEvent`'s, [../ambient_animals.md](../ambient_animals.md) 3, applied to the sequencer's the same day). In the data both paths are used ([census](../../formats/census.md) 5, `data_census.py skips`): 92 of the 797 sequencers hold a whole-sequencer bypass (75 object references, 116 execs in 57 sequencers), and the sequences' own `m_Skip` hold 80 objects to apply, 39 to hide and 374 execs (the mission sequencers `LD_MissionObj_SEQ*`, `SEQSAV_*` and the like: their sequences with `m_Save` re-run their execs at a continue). `--seq-done MAP,NAME,SEQUENCE` sets one sequence's saved bit; `check_sequence_skip` restores sequence 1 of the Palace's `SEQ_Persistence_Grilles` (2 objects applied, 1 exec) and sequence 0 (empty). `ZD_EVE_TRACE` prints each replay's counts (`EVE sequencer KEY bypass: N on, N off, N execs`); `tools/check_sequencer_bypass.py` (`sequencer_bypass`) restores `SEQ_Persistence_Fuel` and `SEQ_Window($AFD)` of the Gas Station (`--seq-done 4,NAME`) and reads the placed objects. The maintainer's Front Gates shelter save (`wake_resume`) replays three of them at its continue (`SEQ_RainInit`, `LD_ActiveGrab`, `SEQ_ZombiesDoorQGOutside`: spawners, zones and the rain's stop switched on or off), which moves that case's frames by one (the Prepper's static from 371 to 372, the first person's view 183 to 182 frames after the spawn).

**`m_Skip` / `m_SkipActivate` / `m_SkipDeactivate` / `m_SkipTriggers`** (the bypass: objects to apply, objects to un-apply, execs) aren't read by the update: they're how a loaded save puts the world back as a done sequence left it (above), since a done sequence doesn't run its execs again.

**In the engine** (package 2, [plan.md](plan.md) 2): `ai::Trigger` (`Rabbids/Triggers/Trigger.cpp`: the binding, the run, the parameters' view and the decoded state a method keeps in it, `+0x78`), the method table (`Rabbids/Triggers/Trigger.cpp` registers a class's records with the class registrator, `ai/class_registrator` keeps them by class and name hash), `rabbids::Sequencer_LD` (`Rabbids/Triggers/Sequencer_LD.cpp`: the update, the activation test with #101, the execution, the completion, the re-arm and the reset with their random delays, the three methods with #105), and the generic methods of `sharedLib::TriggerTest` (`Test_AlwaysTrue` / `False`, `Test_Timer`, `Test_PivotInBV`, `Test_OBJ_CustomBits`, `…MultipleCustomBits`, `Test_MultiGAOApply` / `Render`: `TriggerTestObjects.cpp`) and `sharedLib::TriggerExec` (`Exec_GaoControlFlagSet`, `Exec_MdfActive` / `Visible`, `Exec_OBJ_MultipleCustomBitsSet`, `Exec_Teleport` / `TeleportSight` / `Teleporter`, `Exec_DuplicateObj`, `Exec_PlaySnd`, `Exec_StartFade` as a note: `TriggerExecObjects.cpp`). Remaining method-binding and parameter representations are [../../deviations.md](../../deviations.md) T75; save/bypass restore and fades are implemented in their own systems. `ZOMBI --headless --seq` prints each sequence as it completes.

The cinematic EVE type-22 trigger stock reaches the same registered methods
through EXE `0x83B340` → `0x700CD0`. Type 21 supplies an `0xA423B612`
cue stock instead (`0x841960`), which `Exec_PlayCineDialog` reads (DLL
`0x10298420`). The engine/gamecode ABI now dispatches both paths. The
`sharedLib::TriggerExec` cinematic controls `Exec_ActivatorEventLockInputs`
(`0x1001B3A0` → `0x1001ED60`, event byte `+0x28`), `LockPlayer`
(`0x1001B3D0` → `0x1001EE00`, `+0x29`), `HideHUD` (`0x1001B310` →
`0x1001EB60` → `0x1014E200`, `+0x2D` and FIRe refresh) and
`HideCrosshair` (`0x1001B2E0` → `0x1001EAC0`, `+0x2E`) read the
reflected `m_ActivatorEvent` and boolean fields. A Safe House rebirth event
now dispatches its first LockInputs cue; the intro's first dialogue cue
dispatches `Exec_PlayCineDialog`. The host ABI representation is [I, T113].

**Event lists' methods** [V]. The event lists' triggers are part of the data's calls: the 250
`.tre` lists hold 298 bound type-21 / type-22 triggers of 29 methods (plus 320 empty ones).
`tools/level_scripts.py --methods` counts them with the AI instances' (169 methods, 6,600
calls), and with `--registered` (the output of `ZOMBI --headless … --script-methods`) lists the
ones the gamecode doesn't register: after the registrations of 2026-11-10 (`Exec_DisplayText`'s the last) none remains
(22 methods, 62 calls before them; T75, T84, below), none of them in an event list. Four methods are called from event lists only:

- `Exec_DialDirectPlay` (`0x1001B550` → `0x1001F5D0`): the Circus outbreak's two overlapping
  screams ([dialogues.md](dialogues.md) 3, 8).
- `Exec_ShakeCamOfPlayer` (`0x1001BC70` → `0x10022A00`) {`playerId`, `animation`, `duration`}
  (class `0x21CEB97F`; the SCR stock's words 0 and 4 and its float at `+0x14`): that player's
  actor (`0x102DB320`) queues the animation on its camera action list, channel 8, duplicates
  allowed (`0x100E31B0(animation, 8, duration, 0)`; [../../player.md](../../player.md), Shakes).
  Returns 1 whether or not the player exists. Ten cues, the Front Gates' two napalm events:
  `CineEVT_RTC_BuckFG_Napalm` plays 9 for 1 s, 15 for 2 s, 9 for 1 s, 9 for 4 s and 14 for
  2.5 s; `CineEVT_RTC_2nd_BuckFG_Napalm` 15 for 5.5 s and 9 for 1 s four times. The list plays
  `Cam_Shk.ack`'s action on the camera object's kit, which moves no first-person view
  (player.md).
- `Exec_TeleportObjectToPlayerBone` (`0x1001BE80` → `0x10023600`) {`m_Object` `+0`, `m_Bone`
  `+8`, `m_RotationOffset` `+0xC`, `m_PositionOffset` `+0x18`} (class `0x915DA8BB`,
  registration `0x10027590`; the SCR stock: the object `+0x28`, the bone `+4`, the vectors
  `+0x5C` and `+0x50`): player 0's actor's puppet of kind 0 (`+0xBC`, vt+`0x94(0)`), its bone's
  world matrix (`0x10273E30`: the puppet object's own without that bone), turned about its X,
  Y and Z axes and moved along them, then set on the object (vt+`0x40`). Returns 0 without
  the object, player 0 or the puppet, else 1. The body reads only `m_PositionOffset`, for the
  angles and the move alike (known bug 217); both vectors are zero in the data. Two
  cues, both without the once flag, so they run every frame of their 635: the Nightmare's and
  Ravens' Flat's falls keep `CINEVFX_Falling_Dust` on bone `0xDED10611` while the player drops.
- `rabbids::PlayerManager`'s `Exec_UnlockUplayEndGame` (registration `0x102DE340`, `0x1002DF20`
  → `0x101CB1F0`): on PC the body is `mov eax, 1; ret 4`. It writes no profile, save, flow or
  award state and never reaches the award queue (T128); the two cues (frame 0 of
  `CineEVT_BK_FinalEVAC_EndVideo`, and `CineEVT_Outro_EvacFinal`) only have their trigger
  answer 1.

Check: `event_execs` (`tools/check_event_execs.py`) runs the first napalm event, the
Nightmare's fall and the end video's event with their own cues. The napalm's last shake (animation 14, 2.5 s)
leaves the camera's list 150 frames after its cue (frame 587); the burning zombies reach the player about then and
their hit queues the player's own shake (animation 1), which the list puts first, so the check reads the entry's
leaving from the list's count (it falls at frame 587), not from its first action. Where the zombie arrives follows the
AI generator the AI director reseeds at the world's init (`0x1029F3C0`): frame 586 before the director was mirrored,
571 since (the hit marks line), with the napalm's entry second in the list (2026-11-12).

**`Exec_SendPaf` and the Front Gates' napalm** [V DLL and data, 2026-11-10]. What sets the Front Gates' zombies
alight is not the napalm *event* (`CineEVT_RTC_BuckFG_Napalm` / `…_2nd_…` start when the player, carrying item 522
(the panacea, M15), enters `CineBV_BuckFG_Napalm` / `…2nd`, and hold only the VFX, the lights and the shakes above)
but a sequencer of M15's `MBukPa_M15_ChaseTheDoc_LD` world, **`SEQ_OnFire`** ('spawn et enflamme un zombi': a delay
of 1 s, then once): the player in `LD_ZDE_IgnitFire` (`Test_PivotInBV`) with item 522, and its three
`Exec_SendPaf`s. `sharedLib::TriggerExec`'s `Exec_SendPaf` (`0x1001BBE0` → `0x10022130`, six calls in the data:
`SEQ_OnFire` three, `SEQ_Default($DA9)_1`, M04–M05's `WP_SendFire_Helico`, the Safe House's `LD_Seq_COmmon`
sequence 0) reads `SendPafParam` (`0x29290E4E`, `0x50` bytes, registration `0x10026F00`): `m_SenderPaf` (+0, an
object), `m_damage` (+8, below 0 → 0), `m_damageType` (+0xC, the paf's type), `m_Mode` (+0x10), `m_targets` (+0x14),
`m_AOEMotion_Radius` (+0x24, below 0 → 0), `m_AOEMotion_MaxTargets` (+0x28), `m_AOEMotion_excludedList` (+0x2C),
`m_AOEZDE_MaxTargets` (+0x3C) and `m_AOEZDE_excludedList` (+0x40); a negative count becomes `0x28`. Only the
trigger's struct is read (the SCR stock does nothing); it always returns 0. Every paf is `0x10010780` on the
object's rank-0 modifier with the type `m_damageType`, the direction `DAT_1035C0E8` (up), the damage, no impulse, the
sender object's `rabbids::Entity` (`0x1001AF10`) and position (zero without a valid sender), weapon type −1, a default
body part:

- mode 0: each of `m_targets`: an object without a `rabbids::Puppet` gets the paf; a `rabbids::HumanPuppet`
  (`0xFF9082F9`) sends it to the first two active players' first-person puppets instead; a zombie's puppet gets none;
- mode 1: the objects of a MOTION sphere of `m_AOEMotion_Radius` at the sender (`0x1001CE80` / `0x100244C0`:
  default mask, the sender's bodies ignored, `m_AOEMotion_MaxTargets` hits), one paf per hit not excluded;
- mode 2 (all six calls): `ZDE_OverlapSnPBvBvGetAllObj` of the sender's first class-0x13 ZDE, with **no filter set**,
  `m_AOEZDE_MaxTargets` objects at most (−1 → 40; `LD_Seq_COmmon`'s is 5), one paf per object not excluded.
  The excluded list it reads is the motion one (+0x2C), `m_AOEZDE_excludedList` is read by nothing (known-bugs
  #219).

An entry is excluded when it is the object itself or its `rabbids::Puppet` is of the same class as the candidate's.
So `SEQ_OnFire`'s three zones (`LD_ZDE_FireZone` 1000 damage, `…02` 5, `…04` 50, type `0x200`: the damage is not
read by the burn, [../zombie_types.md](../zombie_types.md) 12.2) send one burn paf to every object they overlap that
frame, up to 40 each, the seven `LD_Spawner_M15OutsideFire` zombies (the Front Gates' yard, spawned at the state's
load) included: the live ones burn to death, the one spawned dead is left. It is a one-shot (the sequence isn't
`m_Reinit`): a zombie that arrives or is spawned after that frame is not set alight, and the objects the zone returns
beyond the zombies (the zone itself, doors) use up some of the 40 places. `WP_SendFire_Helico` (`m_Reinit`) is the
repeating form: while a zombie is in `LD_ZDE_ZombiFire` (applied by M04's helicopter strafing sequence) it sends a
0-damage burn paf to up to 15 objects each time. `LD_Seq_COmmon` sequence 0 ('DAMAGE TOLAST ZOMBIE') sends a
`0x80000` paf of 500 to up to 5 objects of `ZDE_Kill LastZombie` while a zombie is inside it. Implemented in
`Rabbids/Triggers/TriggerExecObjects.cpp`; mode 1 and the stock path are unexercised by the data (T296).

**`Test_EnterDoorPicking`** (`0x1002E1C0` → `0x10030A00`; its sibling `Test_ExitDoorPicking`, `0x1002E280` → `0x10030B10`, bit 20 `0x100000`, is in no data) and
**`Test_LockPickUnlockLevel`** (`0x1002E580` → `0x100315C0`) [V DLL]. The first is the DRC manager's `+0x6E0` bit 19
(`0x80000`): the lockpick application (DRC application 17, `AppDoorPicking`) turned on the frame before (it sets
`0x20000` in `activeSet`, `0x10207C80`, and the manager's update moves it to `0x80000` for one frame). Its `m_door`
is **not** read by a trigger's call (the door reference starts empty and only an SCR stock fills it): any lockpick
passes (known-bugs #221). M15's `SEQSAV_M15` sequence 5 ('ZombieINcanalWhenPicking': objective 15.6 active) names the bunker vault's
door `PFB_GPE_Door_MetalBunkerVault000` and applies `SPW_ZombieBooCanalisation` (a crawler, spawn row family 19, stance
4, omniscient, in the vent behind the player: the door's camera is `LD_CAM_Lockpick_Vent`); the vault doors are lockpick
locks (`m_LockType` 3, template 0) and the one the M15 bunker states place is `…Vault001($E6D)` (the test ignores which). `SND_ActiveRumble` (the Nursery's
topo sound world) applies `SND_Rumble` on any lockpick the same way. `Test_LockPickUnlockLevel` is true when the
application's `+0x234` (a level: zero from the allocator, −1 from its reset `0x10208730`) equals `m_levelID`
and, when `m_door` names an object the world has, the application's `+0x298` (an object reference, cleared by
the constructor) is that object. **Nothing writes either field** (`+0x234` is read only here; `+0x298` only here, by the
sibling tests and by `Test_AppsState`'s type-17 branch, `0x1002FCA0`), so the two calls of the data are false in retail: the Nursery's `CineEVT_RTC_FallCorpse` (world `BrKLnNur_A_M01_FallCorpse_RTC_CINE`) (also needs
a zone, level 2) and M11's `SEQ_SPW_Zombie_Porte` (level 0, door `PFB_GPE_Door_Metal01_6($AFD)_0`, which would make
`SPW_Zombie_Jardin_Explosif` see the player) never fire (known-bugs #220). Implemented in
`Rabbids/Triggers/TriggerTestGamePad.cpp`.

Checks: `front_gates_fire` (`tools/check_front_gates_fire.py`: the napalm walk, the same a second after the spawn, no
paf without the panacea, the helicopter zone) and `vault_vent_crawler` (`tools/check_vault_vent.py`: the pick, the
cancel, the missing objective, M11's door).

Retail checks (what the code says; nothing here has been seen in the real game): (1) M15, Front Gates, with the
panacea: walking into the yard from the Front Underground side should light every zombie of the yard at once about a
second after entering `LD_ZDE_IgnitFire`, and they should burn to death in about 7 s (the big ones 14 s); a zombie
that wanders in later should *not* be lit. (2) M15 with objective 6 active, lockpicking the bunker vault door (the
keypad door with the vent camera): a crawler should appear in the vent behind the player the moment the pick starts,
even if the pick is cancelled at once. (3) M11's Gas Station door `PFB_GPE_Door_Metal01_6`: picking its lock should
*not* alert the explosive zombie in the garden (the test is false in the code).
**The census** (2026-11-11, [formats/census.md](../../formats/census.md) 1; `tools/check_data_census.py`): the data names 169 methods in 6,600 calls and the gamecode registers every one; 6,295 AI-instance triggers and all 298 event-list triggers find an instance of exactly their class on their target, none needs the registry's missing base-class walk, and 7 name a prefab model without an AI instance (unbound in the exe too, known-bugs 232).

**Methods registered late** [V] (2026-11-10). A method-audit of the data (`--methods --registered`) found 17
methods the data names, on classes the gamecode had (one, `SND_DistancePlayer`, it hadn't), that it never registered; their
triggers ran unbound (−2: a test never true and not counted by a sequencer's activation test, an exec
never run). All are mirrored now, `Exec_DisplayText` included (2026-11-10), with `Exec_DoHeadShot` beside them; `ZOMBI --headless --script-methods` lists them
and `tools/check_script_methods.py` (`script_methods`) runs each. The DLL's registration, wrapper → body
and the parameters, with what the data does with them:

| Method (class) | DLL wrapper → body | Parameters | What it does; the data's calls and what they now do |
|---|---|---|---|
| `Test_PlayerHealthRatio` (`TriggerTest`) | `0x1002E940` → `0x100338F0` | `m_PlayerId`, `m_HealthRatio` (SCR stock words 0, 1) | game player `m_PlayerId`'s actor (`0x102DBCF0`, `+0x44`; none: false, the DLL reads a null pointer) with `health / maxHealth × 100 ≤ m_HealthRatio` (`0x10255200(0)`, `0x10255240(0)`). 0 = dead. **M17** `SEQ_Dialog_Death`: 'Mort avec la panacea' (no inventory test: it fires on every death) and 'Mort sans la pancea' (no item 522) both play their dialogue line and apply `CineEVT_BK_FinalEVAC_EndVideo` (the first also `SND_StopMusicEscape`): without this the death screen of M17 never got its film. **M10** `SEQ_CineDeath` (after 2.5 s, not Survival, `LD_ZDE_Helico_Start` bit 1): `CineEVT_BK_FailedEvac_Death` on, the helicopter off, the Tower door unlocked; `SEQ_Mission` sequence 12: objectives 10, 12, 13, 14 validated in silence on a death after the helicopter was called |
| `Test_IsFlashLightDisplayed` | `0x1002E3D0` → `0x10030D40` | `m_invertTest` (class `0x6CE42085`) | first active player's actor's torch (`+0x950`) on; inverted: off (so true without an actor). **Nightmare** `SEQ_LookAtDRC`: once `GPE_Door_WoodSafehouse` is open and the torch is off for 0.5 s, tutorial 17 shows; it hides when the torch is on; then the 'use the flashlight' dialogue (3 s). None of it ran before |
| `Test_CheckIsShooting` | `0x1002E070` → `0x10030610` | none | an active player's actor has behaviour `0x20` (the shot) pending, running or suspended (`0x1025DA10`). **M02** `LD_ZDE_DialDissuasion` ('Loot', the supermarket's hack cameras): a zombie in the zone (`Test_PivotInBV` key type 1) while the player shoots plays dialogue 8 and switches the zone off (`m_DeactivateObjectWhenComplete`); the test was never true before |
| `Test_CheckInputs` | `0x1002E040` → `0x10030400` | `m_ToTests` (actions; the stock's first 5 words) | true when every listed action is held on player 0's controller (pad slot not −1, `0x10288D60`, the set's mask `0x1000A7B0`, the binding's held vt+`0x1C`); no player or an empty list: true. **M01** `SEQ_Default_TUTO_HANDGUN` sequence 1: action 7 (aim) with the handgun in hand hides tutorial 3 ('Press and hold <aim> to aim'), which stayed up forever before |
| `Test_IsJapanVersion` | `0x1002E400` → `0x10030DA0` | none | the game object's `+0x1139`, false on PC (gore.md 10). **Nursery** `SEQ_Japon_NoCharnier` (OR, one test) therefore never runs: the charnel house stays, as before |
| `Test_ZombiSpawnedDead` | `0x1002EB50` → `0x10034880` | `m_objects`, `m_ratio`, `m_invert` (decoder `0x1002DC10`; stock: four object words +0x28.., ratio +0x14, invert +0) | walks the objects in order, ending at the first that is null or not loaded; an AI_Spawner_Template instance counts as spawned, and as dead when its status is 1 or 2 (`0x1023D790` = `statusIs(1)`); true when `spawned × m_ratio ≤ dead` (none: true), `m_invert` flips it. **M8** `SEQSAV_RevisitM08_Part01`–`03` and **M13** `SEQSAV_RevisitM13_Part01`–`02` (with the player in the zone, 0.75 of the level's spawners dead: the sequence then applies its own sequencer, saved), **M10** `SEQ_BeachZone_Clear` (all six dead: `LD_Section_Rebirth_Ponton` on) and `SEQ_LabyrinthZone_Clear` (0.8: `LD_Section_Rebirth_Z2` on) |
| `Test_ZombieHealthRatio` (`AI_Spawner_Template`) | `0x1023C5A0` → `0x1023DA30` | `m_HealthRatio` (decoder `0x1023C020`; stock word 1) | spawned (status not −1), its zombie's object resolving and its zombie (`+0x14C`): `health / maxHealth × 100 ≤ m_HealthRatio`. **M4** `SEQSAV_LD_Seq_Gatling` sequence 1 (OR: any of the three first zombies wounded to 99 %, the second zone or a 45 s timer: `Exec_ChangeZombiPerception` on them), `SEQ_ZombieContainerFall` sequence 1 (OR: the armored zombie at 25 %, among others), `SEQ_ZombiesDoorQGLast` sequence 0 (OR: the door zombie wounded to 99 %, or its zone), **Bunker hub** `SEQ_Zombies_Grilles` (99 %: the wounded grille zombie gets `Exec_ChangeZombiPerception` 0) |
| `Exec_DoHeadShot` (`AI_Spawner_Template`) | `0x1023C3C0` → `0x1023CAE0` | none | its zombie takes behaviour 7 as the sniper's forced head hit (`0x102626A0`: 2000 damage, impulse 10, at its eye, along its sight reversed); 1. No trigger of the data names it |
| `Exec_RemoveAllPlayerZombies` (`EnemyManager`, `0x0D0E422E`) | `0x102908A0` → `0x10291AB0` → `0x102918D0` ×3 | none | every former survivor's zombie (`BunnyActor +0xE7A`) in the alive, dead and cadaver lists queued for destruction (`0x102A7010`); 1. The audit's "unknown class" was only the tool not naming the hash: `rabbids::EnemyManager` is `0x0D0E422E` and its other four methods were registered. **M14** `SEQ_Mission_14`: the player entering `SEQ_Zone1_1ereVague` validates M13 objective 3 and removes John Doe and any other former survivor from the level |
| `Exec_NavLinkEnable` (`Crossable_Gen`) | `0x1014B5F0` → `0x1014C060` → vt+`0x60` `0x1014C6A0` | `isEnable` | the navigation's link enabled or not (`linkEnable`), without a link (id −1) false; `m_NavLink_Enable` is not written, so a rebuild enables it again. The Palace lift (`SEQ_Navlink_Ascenseur`: the link on while `GPE_LiftDoorLeft` is open, off while it is closed) and the two `GPE_Ladder_4mx3_UpOnly_1` ladders (their own trigger list, 'if destroyed': the link on; not reachable by the sequencer tool) |
| `Exec_ChangeLinkType` | `0x1014B5C0` → `0x1014C010` | `newType` | `m_NavLink_Type` set and the link rebuilt (`typeSet`, `0x1014BA20`) when it changed; 1. **Thames** `SEQ_Scan`, `SEQ_Scan_2`: once the scanner has marked the hidden door's text, `SND_CrossableGen_BlackDoor1` / `2` become type 1 (beside the door's reveal) |
| `Exec_ActivatorAddInterestingPointForZombie` (`TriggerExec`) | `0x1001B250` → `0x1001E780` | `ZombieInterestingPoint` (`0x4C271BA8`): `m_StimulusType` +0, `m_LifeTime` +4, `m_Radius` +8, `m_Priority` +0xC, `m_CanBeReUse` +0x10 (read, never used), `m_Source` +0x14, `m_Followsource` +0x1C, `m_HasBeenUsed` +0x1D | the first run puts a stimulus on the interest manager (`0x10295490`: at the source's position, the life, the radius as line-of-sight and path radii, the priority, follow, the source as emitter) and sets `m_HasBeenUsed` in the trigger's cached struct; later runs keep it while the manager holds a stimulus of that source and type (`0x10296000`), else clear it. Always 0. The three `PFB_BrokenGlass` in the Front Underground (their zone entered by the player; type 16, 2 s, 8 m, priority 0; `m_Reinit`): walking onto a broken glass now draws the zombies within 8 m |
| `Exec_AllowFriendZombies` | `0x1001B490` → `0x1001F490` → `0x101BB520` | none | the current profile's `allowFriendZombies` (`Profile+7`, `SM+0xAFF`) set; 1. `LD_Seq_COmmon` sequence 16 (the Safe House). The flag is saved with the profile; nothing offline reads it (the network's friend zombies, T93) |
| `Exec_AddLinearImpulse` | `0x1001B400` → `0x1001EEA0` | `AddLinearImpulseParam` (`0x33635297`, registration `0x10025550`): `m_objImpulse` +0, `m_useObjectPivot` +8, `m_offset` +0xC, `m_impulsion` +0x18, `m_shapeId` +0x24 | the object's MOTION entity (modifier class `0x44`, rank 0), body `m_shapeId`; a static body or none: 0. The point is the body's world centre of mass (or the object's position with `m_useObjectPivot`) plus `m_offset`; the impulse `m_impulsion` goes through `0x100247F0` (the vector's components along the object's axes, `(v·X, v·Y, v·Z)`, the inverse turn, not the object's frame's: known-bugs #222, settled from the DLL's `0x100246B0` / `0x100247F0` and the exe's matrix layout 2026-11-10: `vecInFrame` is their arithmetic, operation by operation) and is applied at the point as a shot's (`vt+0x34(.., 1, 1, 1)`: scaled as a shot's, the point moved to the centre of mass, the body woken); 1. **M14** `ACT_PublicThrowsObjects`: the Circus crowd's throws (cans, bottles, a cone, a jerrycan; impulses of 40–60 along y and z) now move their props |
| `Exec_ResetPlayerHealthAndFlashLight` | `0x1001BB50` → `0x10021F30` | none | the first active player's actor `PlayableActor::refill` (the body of `0x1001E290`): health to its maximum, battery 99, torch count 99; 1. **M01** `SEQ_Walkthrough_Mission_01` sequence 0 (at the start): the battery (`+0xEC0`) is 99 from the first frames, so a direct start's HUD gauge (`setBatteryEvent`, the fraction used) is 0 where it had shown 1 (empty): `scanner_pickup` and `scanner_container_hud` change by that |
| `Test_PaffableOnPaf` (`AI_Paffable`) | `0x10134190` → `0x10134900` (`+0x244`) | none | was implemented but its class' `methodsRegister()` was never called; now registered. **M4** `LD_ZDE_FlyCorbak`: once `WP_MotionCorback` is shot, `LD_ZDE_FlyCorbakStart` is applied |
| `Exec_ComputeStartStop` (`SND_DistancePlayer`, `0xE8648E1A`) | `0x10250D10` → `0x10250D40` | `m_Start` (class `0x2E0E9CE0`) | a zero `m_Start` sets the sound system's global parameter 20 (slib::ai vt+`0x88`, id `0xAA`) to 0; either way the object applies or not as `m_Start` says. The class itself was missing: `rabbids::SND_DistancePlayer` (size `0x30`, registration `0x10250F70`, update `0x10250DC0`) sets that parameter to the distance between the first active player's actor and its object each frame ([../../formats/sound.md](../../formats/sound.md)). **M10** `SND_Chill_SewerBoo_Activation` sequence 1: once `SEQ_Spawn_Bouh` is over, the labyrinth chill (`SND_Global20_Chill_Labyrinth`) is switched off |

`Exec_DisplayText` (`0x1001B610` → `0x1001F880`, `DisplayParams` `0x42312DD8`: `m_Display` +0 an integer, the viewport; `m_StringToDisplay` +4; `m_timedisplay` +8 a float; the SCR stock gives the viewport (+0) and the time (+0x14) and no text) is **mirrored** (`Rabbids/Triggers/TriggerExecDisplay.cpp`, 2026-11-10 [V DLL and exe]): the text (an empty one for the stock) is displayed at (0.5, 0.5, 0) through `STR_DisplayViewport_W`, whose option is the entry's time in seconds, and the number the native returns takes `STR_InsText_W(number, 0, L"/jxcyc//S2.0/")` in front of it (centred both ways, scale 2); the result is 1. The engine's STR store is the exe's now: `0x517C30` stores the option at the entry's `+0x18` (the menu pointer's `0x10009A60` passes `0x3727C5AC`, 1e-5 s, so it lives for one count), `0x4AAF70` counts every entry in use whose time isn't negative down by the frame's dt once a frame before the render (`0x63BC00`: the entry that goes below 0 is released and drawn once more, flag 8, and cleared by the next count), and a free slot is the first not in use (T304; T118 and T297 retired). The data's one call is **M03** `LD_MISSION_OBJECTIF_SEQ_M03_ALTER`'s sequence 25 ("NO CCTV on Before Mission 03 BRIEFING"): an empty text for 2 s, which draws nothing. Checks: `zd_dump --check-str-timed` (the store's counts, the pointer's one frame, the handle and the markup) and `check_script_methods.py` (the call answers 1).

Tools: `ZD_TRIGGER_TRACE=<text>` prints, on stderr, each result a trigger of a method whose name contains the text
returns when it changes (`trigger NAME object KEY t=CLOCK -> RESULT`); `ZD_TRIGGER_TRACE_UNBOUND` prints each
trigger left without a method; `ZD_INTEREST_TRACE` prints each stimulus the interest manager takes;
`--eval-triggers OBJECT,T,PERIOD[,EXEC[,SEQUENCE]]` runs a sequencer's activation (or, with `EXEC` 1, execution)
triggers from T every PERIOD seconds whether or not the sequencer applies (many are applied by the mission scripts
only; docs/engine.md).

Check: `script_methods` (`tools/check_script_methods.py`): M17's two deaths (with and without the panacea:
`SEQ_Dialog_Death` complete the frame after the hit, the end video's first cue answered and the film playing; the
route's end, `Exec_SaveAndGoToMainMenu`, is the ending branch's), the handgun tutorial hiding at the aim, the
Nightmare's torch test flipping with the F key, the shot test, a wounded Gatling zombie, the beach clear's false
start, the navigation links, the broken glass' stimulus, the bottle thrown by the crowd, and the registry.

Regression changes of the late registrations (sized runs, 2026-11-10; every other case run was identical or already
different with the build before): (1) `Exec_ResetPlayerHealthAndFlashLight` at M01's start: the torch battery is full
(`setBatteryEvent` 0, inventory `0:503 99/99`) where the direct start held it empty (1.0, `0/99`): `scanner_pickup`,
`scanner_container_hud`, `player_battery_hud`, `player_bat_hud`, `player_paf_hud`, `player_shove_hud`,
`player_door_hud`, `player_door_locked_hud`, `pistol_shot_hud`, `pistol_reload_hud`, `player_torch_pause`,
`inventory_rebirth`, `inventory_carousel`, `inventory_drag`, `inventory_drag_loot`, `inventory_drop_ammo`,
`inventory_drop_gun`, `inventory_give`, `inventory_keys`, `inventory_loot_log`, `inventory_pad_quickslots`,
`inventory_pickup`, `inventory_pickup_full`, `inventory_quest_items`, `inventory_wheel`, `macro_map_carousel`,
`minimap_objective_arrow` (the health bar then fades), and `nightmare_death_route` (the reborn survivor's battery,
a frame later); (2) `Test_CheckInputs`: `inventory_wheel` hides the handgun tutorial at the aim; (3) the new
`SND_DistancePlayer` instance adds one to the player's "objects with a gamecode instance run" line of the M10 Tower
(`tower_*`, `zombie_type_explosive*`, `zombie_ladder_tower_dock`, `scanner_script_scan_state`,
`scanner_virucide_hud`) and M11 gas station (`minimap_radio_jammer`) states. `script_methods` is a new case. Stale
before this work: `sound_music_nightmare_exit` (a flies sound's material, also with the previous build),
`minimap_sonar` / `minimap_markers` (a rat's dot a frame later), `circus_arms` and `wake_resume` (their baselines
name another build directory / checkout).

Sizes [V data]: 797 sequencers, 1,614 sequences, 5,423 triggers (4.3 per sequence). The largest: `LD_MissionObj_SEQ_M01` (21 sequences), `SEQ_Walkthrough_Mission_01`.

## 4. The other trigger owners [V data]

| Class | Objects with triggers | Triggers | Lists |
|---|---|---|---|
| `rabbids::Door` | 203 | 736 | the locks' `trig_exec_lock` / `_unlock` and the door's own ([../../gpe/doors.md](../../gpe/doors.md), [../../gpe/commodes.md](../../gpe/commodes.md)) |
| `rabbids::ActivatorEvent` (cinematic events, `CineEVT_*`) | 200 | 260 | `m_Start_TriggerTest` (its start), `m_Start_TriggerExec`, `m_Stop_TriggerExec` (run when it ends: the credits, the main menu, the next sequence), with `m_Start_Fade` / `m_Stop_Fade` |
| `rabbids::MusicPlayer` | 153 | 260 | its start and stop tests and its execs (`m_Test1`, `m_Test2`, `m_TestStop1`, `m_TestStop2`, `m_ExecutionTriggers`; [../../formats/sound.md](../../formats/sound.md), Music) |
| `rabbids::GPE_Destructible_Gen` | 28 | 168 | on destruction |
| `rabbids::InteractiveObjects` | 38 | 121 | its panels' (`m_Oneshot_Panel`, `m_Timer_Panel`, `m_On_Panel`, `m_Off_Panel`: `m_TriggersNeeded`, `m_Triggers`) |
| `rabbids::DynLoading` | 92 | 92 | `m_TriggerTest` (streaming.md 3) |
| `rabbids::AI_Spawner_Template` | 68 | 76 | its own triggers |
| `rabbids::AI_Horde` | 25 | 64 | its waves' |
| `rabbids::Sondra` | 2 | 59 | M10's ally |
| `rabbids::SynchroLoading` | 21 | 21 | `m_TriggerTest` (streaming.md 4) |
| `rabbids::PickableObject` | 13 | 14 | on pick-up |
| `AI_Paffable`, `RadarJammer`, `InteractiveBed`, `BunnyActor`, `GFX_LightAnim`, `Ladder`, `Section_LD` | 19 | 25 | |

Every one runs its lists through the same `0x102FE8D0` [V for the sequencer, `DynLoading`, `SynchroLoading`, `InteractiveObjects` and the death's list; I for the rest]; the owner decides when.

`rabbids::InteractiveObjects` (registration `0x101603A0`, vtable `0x10331B60`) now runs the four reflected panels instead of leaving their level objects inert. Reset `0x10160160` chooses the one-shot, timer, on or off panel; `0x1015FB10` tests its prerequisites; `0x1015FF90` runs its execs before retiring a one-shot or swapping a toggle. The prompt is the active panel's `StringStruct` (`0x1015FB80`), and `Test_IsOn` reads the same mode state (`0x1015FF60`). Its interaction point and direction come from `0x1015FDC0` / `0x1015FE80`. The Safe House's `GPE_Generator` one-shot sets custom bit 1, starts `CineEVT_M01_GenOn` and the generator loop. A the headless mode use at its shipped position prints `ACTIVATE`, advances `SEQ_Walkthrough_Mission_01` from sequence 0 to 1, then retires the prompt. The panel bindings' host timing is recorded in T119.

`CineEVT_M01_LumOff` in `SafeHouse_M01_GenOn_CINE.wor` tests that generator bit as zero. Its `CineEVT_M01_LumOff.tre` has 30 type-1 SCR tracks, most of which clear `OBJ_ControlRenderSet` on bound lights, flares and illuminated geometry (`0x839450` → `0x1903FFFF` / `0x6CD620`). The event did run in the host, but static scene lights ignored that live object render bit. Scene light registration now follows each level object's control through `ObjectPlacement`, matching the visibility-manager change at `0x63F550`; a fixed-camera Safe House render changes when the event turns its targets off. The flares did not until 2026-10-16 (the maintainer's report: the room dark, the flares of its lamps still on screen): their render instances follow it the same way now ([../../formats/postprocess.md](../../formats/postprocess.md), Lens flares, The modifier and its registration). `CineEVT_M01_LumOff` is a kind-0 activator (no lock, not saved: `m_Save` 0), so every load with the generator's bits at 0 starts it at once and its tracks switch the lights off (the omni and spot lights, the area lights, the self-illuminated neons and signs, their flares) and the unlit ceiling mesh `LT_Ceiling_off` on; `CineEVT_M01_GenOn` (`m_Save` 1, AND) undoes it about 10 s after the generator. Its two parameter tracks (type 7, [../../formats/video.md](../../formats/video.md), Parameter tracks) set the room volume's (`rdp_MSafeHouseRo`) precomputed-light groups 0 and 3 to 0, which takes every lightmap and the SH of the room to black ([../../formats/lighting.md](../../formats/lighting.md), Precomputed-light groups): on arrival the room is pitch dark but for the player's torch, as the maintainer's retail screenshots of the wake-up and of the workbench show (`references/reference-photos/safehouse_arrival_*_retail.webp`; the earlier `safehouse.png` reference is of a later visit). Regress `safehouse_arrival_dark` (M00's airlock, the arrival, a few steps with the torch) and `safehouse_generator_off` (the direct start).

## 5. Missions and objectives [V]

### 5.1 The data

`rabbids::MissionManager` (hash `0x2E5D4D94`, 0x130 bytes; registration `0x102E9D50`, constructor `0x102E5970` setting `DAT_1039602C`, vtable `0x1034F4C0`: init vt+`0x14` `0x102E8A60`, update vt+`0x1C` `0x102E8B50`), one object, `Mng_Mission.obj` in `_kit_interne`. Fields: `m_missions` (`+0x34`: data `+0x38`, count `+0x3C`), `m_ReminderDialogs` `+0x44` (`rabbids::ReminderDialogByMission`, 18 dialogues), `m_genericObjectives` `+0x54`, `m_displayTree` `+0x64`, the HUD's durations `+0x68`…`+0x7C` (mission activation 2 s, validation 3 s, deactivation 0.5 s; objective activation 7 s, validation 2 s, deactivation 0.5 s), `m_nextObjectiveActivationDelay` `+0x80`; run time `+0x90`/`+0x94` the activations to display, `+0xA0`/`+0xA4` the validations, `+0xAC` which shows, `+0xB4` the GamePad's mission recap (the DRC manager's application 21, `DRC_AppMissionRecap.obj`, its slot `+0x2A0`; its `+0x13C` = `0x101` marks a change), `+0xBC`/`+0xC0` the active missions.

- **A mission** (`rabbids::s_mission`, `0x3C` bytes in memory): `m_enumID` (its number), `m_name`, `m_nextMissionEnumID` / `m_nextMissionObjectiveEnumID` (what its completion activates), `m_OasisRank_Name` / `_Description` (its text lines), `m_HasGenericObjective_GetBackLostMissionItems`, `m_objectives` (`+0x2C`/`+0x30`), `m_active`, `m_validated`.
- **An objective** (`rabbids::s_objective`, `0x50` bytes): `m_enumID`, `m_name`, `m_nextObjectiveEnumID` (activated when this one is validated), `m_nextObjectiveActivation_Delay` (−1: the manager's), `m_type` (0 a plain objective, 1 an item to get, `m_itemType`: the survivor kit 520, the bat 6, the badges 523 / 524, the books 527 / 528, the keycard 525, the fuel 531, the medicine 505, the doctor's eye 535, the letters 608–614; 11 in the old lists), `m_genericObjectiveType`, `m_OasisRank_Text` / `_Voice` / `_VoiceRebirth` (the HUD line and the Prepper's voice line, another when reborn), `m_MiniMapObjective`, `m_MacroMapSector` (the map's sector: 0 the Safe House … 20), `m_ScoreReward` (10–500), `m_active`, `m_validated`.
- **The generic objective** (`m_genericObjectives`, one): "Get Back Lost Mission Items" (type 1, item 516, generic type 1): the dead survivor's bag (death.md 4) [I: what activates it].

The 22 missions are listed in [campaign.md](campaign.md) 3 (19 campaign missions, 18 of them played). Objectives per mission: 8, 11, 2, 7, 1, 8, 3 (cut), 6, 5, 12, 7, 4, 3, 2, 8, 2, 2, 10, 1 for missions 1 to 19; 102 in all. The enums' ids are the save's (`rabbids_save::Mission` `missionId`, `Objective` `objectiveId`).

### 5.2 Giving, tracking and completing

- **Activate** (`Exec_ActivateMissionObjective` {`m_mission`, `m_objective`} → `0x1001E570`): the mission and objective found (`0x102E6BB0`); `0x102E7070`: the mission activated if it wasn't (`0x102E5FC0`: `m_active`, a display entry queued `0x102E9A40` with the activation duration, the objective activated `0x102E60A0` (which asks for its Prepper voice line, [dialogues.md](dialogues.md) 8.2), the AI director told `0x102E2950(5, mission)`), the mission added to the active list (`0x102E6190`).
- **Validate** (`Exec_ValidateMissionObjective` → `0x10023F50` → `0x102E71B0`, needs the mission recap `MM+0xB4`, which the manager's update takes from the DRC manager's application 21 once the flow is in play and only its constructor clears, so a validation before a session's first play frame is refused: the game reaches the Safe House's walkthrough with it from M00's play, the tools' direct starts begin with it, [deviations.md](../../deviations.md) T205; only a plain objective, `m_type` 0, item objectives complete by the inventory's count): the objective's `m_validated` and display flag set (`+0x38` = `0x101`), and if it's the mission's last (its id equals the objective count), the mission's completion `0x102E7C00` (the progression mask of the difficulty in `rabbids_save::Global` — chicken / normal / survival —, the UbiServices progress, the completion percentage); every player gets the objective's `m_ScoreReward` ("Objective reward"). A validated objective can't be validated again.
- **In silence** (`Exec_ValidateMissionInSilence` `0x10023EE0` → `0x102E8650` for a whole mission, `…ObjectiveInSilence` `0x10023FF0` → `0x102E8740`): the same without the HUD or voice. Later missions use it to mark earlier ones done when the player starts there (the "mission manager" sequencers, campaign.md 3).
- **Reset** (`Exec_ResetMission` → `0x102E7560`).
- **The update** (`0x102E8B50`): nothing unless the game flow is in play (`GF+0x84`: bit 5 set, bits 6, 4 and 3 clear); in a continued game or a rebirth (`GF+0xDC` 1 or 2) the mission's reminder once, after 15 frames in a row with no cinematic locking the players or the inputs (`0x10288DF0`, `0x10288D60`; a locked frame restarts the count): `0x102E72C0` picks the last `m_ReminderDialogs.m_Dialogs` entry whose `m_FromMission` is active and whose `m_FromObjective` is 0 or active (`0x102E55C0`; entry 0 without a mission is the default) and plays its `m_Dialog.m_TxdRank` (not −1) from file 0 of `Mng_Mission.obj`'s text modifier, sub-entry 0, priority 2 (mirrored 2026-10-14); for each active mission (`0x102E80D0`): every active objective that's done (`0x102E8240`, with player 0: a plain one validated, an item one when the inventory holds its item) completes (`0x102E83F0`: inactive and validated, its validation banner, its marker off) and activates its `m_nextObjectiveEnumID` after its delay (its own, else the manager's `m_nextObjectiveActivationDelay`; `0x102E60A0`); in mission 18, once the inventory counts 7 of item `0x218` (the letters), objective 9 is activated when it isn't active or validated; a mission whose objectives are all validated leaves the active list, completes (`0x102E82C0`: validated, its banner, the progression mask) and **activates its `m_nextMissionEnumID` / objective** (`0x102E7070`) when both are set. So `Exec_ValidateMissionObjective` only marks an objective (validated and still active): its banner and the next objective come with the update, and only for a mission in the active list. Then the banners (below), once the flow's flag bit 0 has been set for a second.
- **Tests** read `m_active` / `m_validated` (`Test_MissionIsActive`, `…IsValidated`, `Test_MissionObjectiveIsActive`, `…IsValidated`).
- **Saving** (`0x102E7850` into `SM+0xD60`, the profile's `missionProgression`: per mission {`missionId`, `active`, `validated`, `objectives` [{`objectiveId`, `active`, `validated`}]}) and the restore at the init (`0x102E8A60` → `0x101BE270` → `0x102E7600`) [V DLL, mirrored 2026-11-10: `MissionManager::saveRestore`]. Nothing for an empty record list, nor while a restore (`+0xC9`) or a capture (`+0xC8`) runs. The manager is reset (`0x102E7340`: the generic objectives out, every flag cleared with its marker and macro-map entry off, the active list emptied, the HUD's recap reset when the DRC manager's `+0x508` is set), then each saved mission is found by its number: its `active` / `validated` put back (`+0x24` / `+0x25`), added to the active list when active (`0x102E6190`); each of its saved objectives found by its number: its flags put back (`+0x38` / `+0x39`) and, for mission `0x12` (the letters), only its marker lit when active (`0x102E7020(1)`), for any other mission whose `active` is set and whose objective is active **the activation again** (`0x102E5FC0(mission, objective)`: unless the mission is validated it is active, its banner queued, the objective activated by `0x102E60A0`: unless validated its banner queued, the Prepper's voice line asked for (`m_OasisRank_Voice`, silent in the PC data), its marker lit, the macro map's level shown), so a continue (and every rebirth) queues the mission's and the objective's banners, which the display shows once play has run a second, as an activation's. Then the lost items' generic objective (`0x101BCE00`, death.md). The activation's capture (`0x101BFC40` → `0x102E7850`) is refused meanwhile (`+0xC9`), which keeps the record being read. Check: `tools/check_mission_restore.py` (`mission_restore_banners`): mission 1 "GET PREPARED" active at its objective 2 sleeps in the bed; the continue shows the mission's banner at 1 s and the objective's after it, and the direct activation of the same objective sends the same first banners.

**Ravens Flat’s first objective.** The Pad displays the saved objective’s
validation byte at `+0x39` (`0x1020E4B0 → 0x1012BE10`). In the reported
profile, M08 objective 1 was still active and unvalidated, while 2–6 were
validated. A scratch Continue reproduced those six checkboxes. The
`EFD042BC LD_ZDE_SpawnM08ZombiSM($EFD)_1` volume in
`ADD120DD MBrkLnSM_M08_RavensFlat_LD.wor` checks the player’s pivot
(`0x10033600`) near (−28.05, 122.18, −0.03) and validates (8, 1) through
`0x10023F50 → 0x102E71B0`. Activating M08 and entering that volume after
the M08 Supermarket world streamed in validated it in the headless probe.
Which route skipped the check in the reported playthrough is unverified.

**The banners** (`0x102E7A60`, `0x102E7B90`, `0x102E7E50`, the update's end): an entry (0x24 bytes: kind 0 a mission's, 1 an objective's; phase 1 activated, 0 validated, 2 going off; the mission's and objective's indices; a "superseded" flag; its time, duration and start delay) goes on the missions' queue (`+0x8C`) or the objectives' (`+0x9C`); a validation supersedes the same mission's or objective's activation still queued (its time jumps to 999). Once the flow's bit 0 has been set for a second and the game manager has a HUD, the recap is shown (`displayRecapEvent` "1" … "0", the sound kit's item 1) while either queue holds something and hidden (… "0", item 2) when both are empty; one queue's first entry steps at a time (`+0xAC`: the missions' when set), the other's when it's empty: its events once (`displayRecapObjectiveEvent` for an objective, with item 3 at its "on", and the mission's line with `displayRecapSubEvent`, "on", "validate", then "off" / "offToutNu"; the mission's line not sent "off" when the next entry is the same mission's), its time while the HUD's gauges show, then its going off (the deactivation's duration, 0.5 s) unless it's superseded or (an activation) **while the player has no backpack** (`0x102E6FF0`: the DRC manager without `0x102AC010`'s backpack or multiplayer bit, so an activation's banner stays up until its validation supersedes it); over, it leaves its queue and the turn passes. The lines are the mission texts' file (the player manager's `m_LocalizationMenuBank`'s file 2: the mission's `m_OasisRank_Name`, the objective's `m_OasisRank_Text`, sub-entry 0).

**In the engine** (package 3, [plan.md](plan.md) 2): `rabbids::MissionManager` (`Rabbids/Flow/Missions/`: the data, the init and reset, activate, validate, in silence, reset, the tests, the update's chaining and mission 18's letters, the completion's saved progression mask; the banners, `Mission.cpp`, through the HUD's recap events, `UserInterface/Hud/Hud.cpp`), the mission methods of `sharedLib::TriggerExec` and `TriggerTest` (`Rabbids/Triggers/TriggerExec.cpp`, `TriggerTest.cpp`) and `KeyByMission`'s pick (`0x101B1B70`, `0x101B1F40`, `Rabbids/Flow/Universe.cpp`). Save records, dialogue, achievement producers and the Pad's recap/map are implemented in their own systems. Remaining mission gaps are [../../deviations.md](../../deviations.md) T76; score.md lists unconnected reward producers. `ZOMBI --headless --missions` prints the missions' changes and the banners.

**The minimap's objective markers** are separate objects (`rabbids::MiniMap_Objective`, 126, the `LD_MissionObjective_NN` objects): the sequences apply, move (`Exec_Teleport`) and floor them (`Exec_MiniMap_Objective_Set_Floor_ID`) as objectives change.

### 5.3 How they drive the world [V data]

Through the sequencers' execs, never by the mission manager itself: doors (`Exec_UnlockAll` / `Exec_OpenDoor`, e.g. M01's card-lock door opens when the area is secured), spawners (`Exec_GaoControlFlagSet` on an `AI_Spawner_Template`: the subway's roamers when M01's objective activates, the M02 crawlers and the hanged man when the player enters the supermarket), the streaming objects (M02's `Exec_MdfActive` on `AI_DL_SafehouseRoomtoSafehouseSUB`, [../../levels.md](../../levels.md)), cinematics (`CineEVT_*`: M01's rebirth teleport and `CineEVT_RTC_Rebirth_FirstSurvival`), the Prepper's messages (`Exec_PlayDialog`, `Exec_Dialog_Play`, `Exec_DisplayInteractMessageWithDRC`, `Exec_DisplayTutorial`), the HUD and map (`APPMacroMap`, the minimap markers).

**The Safe House's objective lights**: M01's sequences switch `LD_OMNI_PrepperPAD` off once the pad is taken and the card doors' red and green lights (`VFX_DoorCardGrid_LightRed/Green…`) with their locks. No trigger names the objective placeholders (`LD_Place_Holder_CCTV_Objective`, `…_Upgrade_DRC_Objective`, `…_KeyCard_Objective`, [../../levels.md](../../levels.md)); they're `rabbids::InteractiveObjects` whose one-shot panel applies a cinematic (the CCTV placeholder: `CineEVT_CCTVmonitor_M02_HackThe Box`, M02's briefing). Their green and red spots never light: the `.lig` headers lack the render bit, so they don't register ([../../formats/world.md](../../formats/world.md), Rendered from load).

### 5.4 What the zombie types wait on [V data]

- **`Exec_Screamer_ForceScream`** (3): M02's `Trigger_ScreamerWhatever` (when the supermarket's exit teleport door opens: `Spawn_Mission2_SuperScream` applied, then forced to scream and given vision capacity 1), M11's `LD_ZDE_SpawnZombi($EFD)` (`Spawn_Mission11Screamer`, on its zone), M17's `SEQ_Screamer` (on `LD_ZDE_Screamer`: `Exec_ChangeZombiPerception` vision 0, no duration, then the scream).
- **The stuck zombie** (`Spawn_Mission_02UnderRideau`): applied at load; M02's `LD_ZDE_CrawlerPerception` switches it off when the player goes through the supermarket's entrance teleport door (with the crawler and the hanged man on and objective 8 validated). Nothing opens a shutter over it.
- **`Exec_ChangeZombiPerception`** (212) is the most used spawner exec: the blind and omniscient set-ups of [../zombies.md](../zombies.md) 5 come from it (known-bugs #43).

## 6. The engine's SCR scripts [V format and partial live execution]

LyN's own scripting: a model (`.mdl`, `MDL_` v1, 23) lists its rule files and libraries; a rule file (`.eru`, `ERU_` v3, 36, about 105 KB) holds compiled rules (named entry points, bytecode, the objects and curves it references by key); libraries of shared procedures (`.efg`, `EFG_` v1, 15: `LD_Global_LIB`, `LD_Obj_LIB`, `LD_Trigger_LIB`, `LD_TriggerExec_LIB`, `LD_Text_LIB`, `LD_Zombi_LIB`, `LD_Door_LIB`, `LD_Sound_LIB`, `LD_Mission_LIB`…, 93 KB; `.efc` 6 and `.efl` 3 more, 40 KB, the Tower's helicopter and sniper scripts); an instance (`.ins`, tag `SCR` v1, 23) binds a model to a world with its variables' values (curves, objects), as a world modifier in the world's `.mdf`. The exe interprets them (the `SCR_eval_*` keywords: jumps, calls, fields, arithmetic). `0x45B830` is the boot function that selects `/nocpp`, not the interpreter. The rule-list loader is `0x6F10D0` (`ERU_` resource v3, internal rule-list version 4 in the Front Gates files); `0x6F1AE0` reads a rule's variables and `0x6F22D0` sizes its compiled nodes. Its 0x40-byte rule records carry flags/group/rank, variables, name, three compiled node streams with parallel debug streams, and section-apply. `0x6EDD90` widens the shipped 32-bit nodes before evaluation. `0x6F0210` reads a model's variables, up to five init functions, four 0x80-byte banks and typed references; rule lists have reference role −3. `tools/zombi/scr.py` and the engine's `Script/Format.cpp` now parse all shipped `.eru` (36), `.mdl` (23), `.ins` (23), `.efg` (15), `.efl` (3), and `.efc` (6) files. `tools/check_scr.py` and `zd_scr <Data> --check` both validate that inventory. Two pause `.eru` files have only four zero bytes and no rules. The reader preserves each compiled word and its variable descriptor; the live world now runs the reached subset through the scheduler.

The frame entry is `0x638EC0`, called by `0x638DE0` or `0x638E10` according to the SCR modifier's `0x10000` flag. It advances five active slots, subtracts the frame delta (`DAT_00D93A64`) from pending waits, evaluates runnable input/output/exec sections and maintains the active-rule list. `0x63A5F0` dispatches expressions. `0x657520` registers opcode handlers by number and name: `0x081C0000` is `SCR_eval_KEYWORD_wait`, `0x08220000` is `call`, `0x08230000` is `inprocstack`, `0x08340000` is `jumpfalsesp`. The rules call the library's 29 `LD_*` procedures (`LD_OBJ_Apply`, `LD_Test_ActorPivotInBV`, `LD_Zombi_StatusGet`, `LD_PlayDialog`, `LD_SOUND_Play`, `LD_Door_IsOpen`, `LD_Test_MissionObjectiveIsActive`…), which reach the engine through the AI function table's script wrappers ([../../recon.md](../../recon.md)) [I: the call path].

The engine's `scr::Program::load` now follows the instance's model reference and the model's typed roles: −3 for `.eru`, −2 for `.efg`/`.efl`, −1 for `.efc`; it also reads the five init-function keys. `zd_scr <Data> --check` resolves the complete graphs for all 23 shipped instances. The world now installs applied `SCR` modifiers from its `.mdf` beside AI modifiers and runs them in the world modifier pass (`Objects::loadWorldModifiers`, `scr::Modifier`). `0x6178A0` shows that a model reinit resets the five slots and all rule-state records before evaluating again; `0x638EC0` runs the active slots and selected rules each frame. `0x6F22D0` sizes compiled nodes for `0x6EDD90`'s widening and is not itself the execution loop. [V]

The base type opcode table is registered at `0x618F30`, before the SCR keyword/native table at `0x657520`: scalar literals `0x00140000`, `0x00150000` and object-reference literals `0x00190000` use `0x746EA0`; strings `0x00170000` use `0x700120`, rule literals `0x00340000` use `0x700060`. `0x63A5F0` executes a compiled stream through that registry with an address stack. A first isolated `scr::Evaluator` implements only the traced scalar handlers: local variables (`0x6F9BB0`), four-byte assignment and its stack reset (`0x6F4340` → `0x63A5B0`), integer equality/less/not/negation (`0x6F8A40`, `0x6F8D20`, `0x6F93E0`, `0x6F9350`), float addition/multiplication (`0x6F73B0`, `0x6F7020`), jumps (`0x6F9750`, `0x6F9890`, `0x6F9B40`) and wait (`0x6FCE50`). `zd_scr --vm-check` exercises assignment, a false branch and a 0.5-second wait. The evaluator stops an affected live modifier on an unsupported opcode and logs the exact word and operation. Procedure calls, globals, vectors, many natives and the rule scheduler are now connected; the remaining shipped operations are listed below. [V]

The scalar family is expanded for every shipped integer and float comparison/arithmetic operator observed in the PC registry: integer subtraction, inequality, greater-than, less-or-equal, and increment-assignment (`0x6F8EE0`, `0x6F8820`, `0x6F8B20`, `0x6F8E00`, `0x6F8CE0`); float subtraction/division/sign-bit negation and compound assignments (`0x6F6DA0`, `0x6F66E0`, `0x6F72A0`, `0x6F7560`, `0x6F6F50`, `0x6F71D0`); and float equality/order (`0x6F6850`, `0x6F6A50`, `0x6F6950`, `0x6F6BA0`). The assignments reset the evaluator frame's address stack through `0x63A5B0`. These remain isolated until the rest of the VM is traced. [V]

The isolated evaluator also mirrors the PC's three-component vector assignment (`0x6FC300`), vector addition in place (`0x6FCDE0` → `0x498AD0`), vector sum/difference (`0x6FCD00` / `0x6FC7A0`), and both vector-times-scalar orders (`0x6FC8F0` / `0x6FC9D0`). `0x66E3E0` pushes three adjacent floats as the expression temporary; vector assignments reset the address stack through `0x63A5B0`. The boolean bitwise AND, normalization, and short-circuit branches come from `0x6F4450`, `0x6F9A40`, `0x6F9780` and `0x6F9980`. `zd_scr --vm-check` checks a vector computed by the same operand stack, yielding (3, 6, 9) from (1, 2, 3) plus twice itself. The code still rejects every untraced opcode and is not active in a world. [V]

The constructor opcode `cvector` (`0x08200000`, `0x6F4C10`) pops three scalar addresses in z/y/x order and pushes one three-float temporary through `0x66E3E0`; `vecmulaffect` (`0x0AFB0000`, `0x6FCB90`) pops a scalar and vector destination and scales its three components in place. `cfloat` (`0x081D0000`, `0x6F4890`) uses the PC's `CVTSI2SS` instruction, converting a signed 32-bit integer numerically to float. The isolated VM checks all three, including a negative integer conversion. `cint` (`0x081E0000`, `0x6F48E0`) converts through the CRT's `_ftol2` (`0xAA23D6`): `FISTP` to 64 bits, adjusted by one toward zero, so the 64-bit truncation, of which it keeps EAX, the low 32 bits; NaN, the infinities and magnitudes from 2^63 give the integer indefinite, low word 0 (`crt::ftol2`). `zd_scr --vm-check` checks 3e9 → 3000000000, −2.7 → −2 and NaN → 0. [V]

SCR globals are addressed through the live byte buffer (`+0x104`) of the SCR modifier `ultramdf` selected (`+0x24010`), which is the running one (`+0x24014`, set with it by `0x639550`) unless the script named another; like every native that consumes the selection, `0x6F7630`/`0x6F7970` then set it back to `+0x24014` (an event's script, `0x839450`, has none there). The host evaluator does the same (`takeModifier`, the world host's `scriptGlobals`); in the shipped code no global access comes between an `ultramdf` and the native consuming it (46 of its 56 are consumed so, 10 by none in their stream), and `zd_scr --check` reads another SCR modifier's global after an `ultramdf` and its own after. `0x617B70` restores descriptor ranges from its initial buffer at `+0x100`. The `0x0C1E0000` handler (`0x6F7630`) addresses a global by its byte offset and size. The `0x0C1F0000` handler (`0x6F7970`) pops an array index and uses the encoded total byte count divided by element count as its stride. The Front Gates model verifies this encoding: `ao_thunder` occupies 48 bytes at offset 32 with dimension 12, and the compiled stream encodes `32, 48, 12`, selecting four-byte items. The isolated VM now tests an indexed global against that shape. Its bounds checks return an explicit error for invalid data rather than reading outside the context buffer. [V]

The `field` opcode `0x08280000` (`0x6F61D0`) advances the top address by its encoded byte offset. Its call to `EVE_Skip` resolves to the PC's empty `0x829D80`; no additional transform is applied. The size-delimited assignment `0x09F70000` (`0x6F43B0`) copies the encoded byte count from the top address to the prior address, then resets the expression stack through `0x63A5B0`. All four shipped uses copy 140 bytes, the `ts_stock` structure. `zd_scr --vm-check` now exercises a structure field and a 140-byte copy. [V]

The `switch` handler `0x07D30000` (`0x6FB8E0`) pops a 32-bit case value and searches its inline `(value, signed displacement)` pairs from the last pair back to pair 1. Pair 0 holds the default displacement: when it is zero, execution falls after the table. Displacements are relative to the table's first word; `0x6F22D0` sizes the table as two header words plus twice the pair count. The isolated VM checks a matching case with the same reverse search and target origin. [V]

`tools/scr_registry.py <ZOMBI.exe> --used <Data>` reads both SCR opcode registry functions and the exe's `0xB7E6E0` AI-native registrations. It finds 823 registered IDs; 152 of those 32-bit IDs occur as words in the shipped code streams (an upper-bound inventory because a literal can have the same bits as an opcode). The 35 additional `…FFFF` IDs include `OBJ_MDFGet` (`0x3AADFFFF`, 34 shipped words), object transform/control methods, modifier setters and `WOR_PauseIsActive`. The Front Gates init calls `OBJ_MDFGet` immediately after its first wait; it is a real native dispatch requirement, not an inline constant. The shipped graph contains 85 rules, 149 library procedures and six standalone functions, with 9,609 execution-section words, 8,740 library words and 2,699 function words. This is why the Front Gates cannot be the interpreter's implementation boundary. `0x6F46C0` resolves a call in the instance's procedure table and `0x6F5A90` creates the nested evaluation frame. `SCR_CallAINativeOperation` (`0x6688B0`) looks up an AI modifier of class 69 and invokes the DLL method by its name, so the general bridge also depends on the registered gamecode script methods. [V]

The compiled `0x08220000` call embeds a two-word header followed by a length-counted procedure name. `0x6F46C0` advances past the name after its nested call; `0x6F4020` / `0x6F3630` resolve the target against the model's procedure libraries. `scr::Program::load` now validates those links for every rule, procedure and standalone function; across the 23 shipped instance graphs, all 518 call sites resolve, with no duplicate procedure name in an instance's libraries. This link stage still does not execute or marshal calls. [V]

The isolated evaluator now exercises procedure calls. `inprocstack` (`0x08230000`, `0x6F8740`) saves the caller's expression cursors for the next frame; `0x6F5A90` enters that frame with local storage after its parent's; `popproc` (`0x08210000`, `0x6FB2A0`) copies the requested byte count from the top argument address into the procedure local at the encoded offset; `outprocstack` (`0x08240000`, `0x6FABD0`) restores the saved cursors; `returnpp` (`0x0C300000`, `0x6FB380`) copies a return value to a temporary and exits with status 2. `zd_scr --vm-check` covers a scalar argument, a model-global write and a returned scalar. The resource check also runs the shipped `SCR_Helico_SetInitSpeed` procedure from its instance graph and checks its global write. The host's nested frame uses separate byte buffers instead of the PC's offsets in a common scratch buffer [I, T108]. The live world runs the evaluator; later sections record its return-stock and nested-wait coverage. [V for EXE operations and the shipped procedure; I for the equivalence of separate host buffers]
The `scr_resources` text regression runs this graph and link validation against the shipped data. [V]

The native bridge is `SCR_CallAINativeOperation` (`0x6688B0`). It enumerates
class-69 AI modifiers on the object argument (`0x6339A0`), hashes the name
with `0x680C20` at width `0x20`, searches the registered class and bases
(`0x6DADA0`) and passes class `0xA423B612`, size `0x8C`; missing methods return −1.
The hash uses per-character 64-bit `h·61 XOR (c−0x20)` with the character
sign-extended by `CDQ`, then folds high/low words. The host does exact-class
lookup; base-class search remains T108.

[V] `SCR_ResetStock`'s wrapper (`0x66E5A0`) consumes an address, then
`0x66E5F0` → `0x618010` clears exactly 140 bytes. `0x6687B0` consumes the
method-name and stock addresses, uses the current object and pushes the integer
result. Inline narrow strings (`0x00170000`, `0x700120`) and UTF-16 strings
(`0x005F0000`) produce four-byte pointer temporaries; host tokens stand in for
those 32-bit pointers [I, T108]. `ultraobj` is `0x080C0000` / `0x6FBD40`.
The world bridge resolves the selected loaded object, visits its AI modifiers,
and passes `{stock, 0x8C, 0xA423B612, false}` to the method. Raw stock is not a
Trigger reflection view. All 21 methods reached through the shipped `LD_*`
call graph support this ABI; their offsets and coverage are tabulated below.
A registered method outside those paths may still lack a stock decoder.

`zd_scr --vm-check` checks stock reset, copied inline strings, object selection
and results. `zd_scr --check` uses shipped two-AI `Triggers.obj` (`60006592`)
to check dispatch, 140-byte arguments and missing object/method results. These
probes establish the bridge, not every live script branch.

The compiled rule literal `0x00340000` (`0x700060`) occupies 18 widened words: a 64-byte name, a lazy 1-based index at offset `+0x40`, and trailing bytes. `0x6EF000` resolves that name case-insensitively against every rule in the current SCR model when the index is still zero. `SCR_RulePause` (`0x66E900`) sets runtime paused bit 2 and clears active bit 1; `SCR_RuleUnPause` (`0x66EAF0`) clears paused bit 2; `SCR_RulePauseMe` (`0x66E860`) applies the pause transition to the executing rule. The host VM leaves compiled code immutable and resolves the embedded name through `scr::RuleStates`, whose reset and restart match `0x6178A0` and `0x63A560`. `0x08190000` (`0x6FA660`) records a signed relative resume PC and yields status 1 to `0x638EC0` until the next frame; continuing the remaining instructions in the same frame incorrectly changed pause transitions. All 88 shipped rule literals resolve within their own model; the isolated check executes Front Gates `Start_Thunder` through the shipped `LD_Test_ActorPivotInBV` call, unpauses `Sun_Thunder`, and pauses itself. [V for EXE transitions and shipped graph; I for host name lookup instead of mutating the code's cached index]

`TIME_GetDT` (`0x1BEF0000`, `0x6773F0`) reads the engine frame delta at `DAT_00D93A64` and pushes a float. The host evaluator now accepts the same per-frame delta and can share one mutable model-global buffer across rule/function evaluators, as the PC context's `+0x104` buffer does. The VM check writes that delta through a global assignment into shared storage; the live scheduler supplies each frame's delta to the rules. [V EXE]

`0x638EC0` first advances five function tracks and their signed wait timers, then calls `0x639690` and `0x639A40` for the rules. A paused rule is restarted (`0x63A560`). An inactive rule whose input passes enters the candidate chain; an active rule with a nonempty input restarts when that input passes. Candidates whose output passes gain active bit 1. The active ungrouped rules enter the execution chain in reverse file order, gain visited bit 8, decrement a positive wait toward zero (a negative one stays as it is; only the function tracks raise a negative wait toward zero), and resume at their stored PC. The input/output streams of all 85 shipped rules are only a zero terminator, and every shipped rule has group `0xFFFF` with no group definitions; the exe's priority/random group modes in `0x639A40` are unreachable from the shipped files. `scr::Runtime` now owns the five tracks, per-rule evaluator state, shared model globals and rule flags, and runs this ungrouped path. Before a track's current function, `0x638EC0` also finishes the function it replaced (its old slot `+0x98`, PC `+0xC0` and wait `+0xD4`), with the frame's mode `+0x2C` 2 for that pass and 1 or 4 for the new one, when the old function has flag bit 4 (`+0x4A`); the serialized flags of all six shipped `.efc` functions are 0, so that exit phase never runs, and the host doesn't model it. `zd_scr --check` executes the shipped Front Gates `Start_Thunder` and `Sun_Thunder` pair through the frame scheduler with a test zone host. The world runs applied SCR modifiers; unsupported instructions remain an explicit stop for their modifier. [V EXE/data for reached path]

Function-track control is general too: `SCR_TrackCurStop` (`0x1BC00000`, `0x672A10`) clears the current slot and PC; `SCR_TrackCurChangeNow` (`0x1BBE0000`, `0x672840`) resolves and selects an EFC function by key. The host runtime makes slot changes after the executing evaluator returns and can run the replacement in the same frame, as `0x638EC0`'s status-5 retry does. A missing function key stops with an error. Section-apply gating (`0x639690`) requires a world-state callback for the three shipped non-`0xFFFF` rules; the isolated runtime reports an unavailable section state rather than assuming the section is active. [V EXE; I for the host's sixteen-switch loop guard]

The direct native registration at `0xB7E6E0` uses the same address stack as SCR's keywords. `OBJ_MDFGet` (`0x3AADFFFF`, wrapper `0x754610`) pops index then class, takes the selected `ultraobj`, calls `0x754850`, and pushes its modifier pointer. `ultramdf` (`0x080D0000`, `0x6FBA80` → `0x66E140`) pops that pointer or a packed reference. `MDF_ControlApplySet` (`0x3A9AFFFF`, `0x7527D0`), `MDF_ControlRenderSet` (`0x3A9BFFFF`, `0x752AE0`) and `MDF_Setf` (`0x3A9EFFFF`, `0x753F70`) consume the selected modifier; `MDF_Setf` pops value, index and parameter in that order. The isolated VM checks the full selection and float setter stack. Their stack wrappers (`Objects/ObjectNatives.cpp`) call the engine's existing `OBJ_MDFGet` and `MDF_*` implementations. Since the bytecode stores 32-bit pointers but the host is 64-bit, the script's world (`scr::Environment`) uses even handles and validates the original object's serial and modifier identity before use; a destroyed object cannot leave a dangling handle. The disassembly of `0x66E140` gives the packed reference exactly: bit 0 marks it; bits 17–31 hold the component type; bits 1–15 hold its ordinal; bit 16 selects the main world at `DAT_00D32724+0xC` (`0x6A2980` → `0x6A2B50`), otherwise it selects the current object at SCR interpreter +`0x24008` (`0x6339A0` → `0x633D90`). The host resolves either to its validated even handle; its combined world-modifier list stands in for that main world [I, T108]. `zd_scr --check` resolves a packed reference to a shipped object's AI modifier and switches it on. [V EXE; I for the host pointer/combined-world representations]

The same bridge now covers `WOR_MDFGetByID` (`0x3AABFFFF`, `0x755890`) and the object control and custom-bit wrappers: control getters/setters `0x1901/1902/1903FFFF` (`0x6CD4B0/0x6CD3D0/0x6CD620`); custom bits get/set/test `0x1B59/1B58/1B5AFFFF` (`0x6CD9A0/0x6CDAE0/0x6CDBE0`). The underlying test at `0x6CDCB0` is **any** requested bit (`bits & mask != 0`). `WOR_PauseIsActive` (`0x2777FFFF`, `0x6B30C0` → `0x6B3160`) checks only pause levels 0 and 1; other levels return false. The host takes a placed object into its world on demand for a script reference (T22), as the PC has already loaded the level's objects. The resource probe verifies that a modifier handle stops resolving after its owner is destroyed. [V EXE; I for lazy host object loading]

The first Front Gates init instruction after `ultramdf` is `0x00AB0003`. It is not an inline literal: the visual/modifier native registrar at `0x7D7630` takes the interface number at `this+0x10` (3 in the shipped stream), adds `0xAB0000`, and registers `MATANIM_CreateInstanceAnim` (`0x7D50C0` → `0x7D5460`). The same family supplies `MATANIM_SetFloat` (`0x00AE0003`, `0x7D6D00` → `0x7D6E30`) and `MATANIM_SetFloat4` (`0x00B00003`, `0x7D6A10` → `0x7D6C20`); `VIS_MaterialGet` (`0x000D0003`) and `VIS_InstanceColorSet` (`0x00290003`) are also shipped. `tools/scr_registry.py` includes those dynamic registrations; the later opcode audit below establishes the shipped-stream count. The host VM's first three material-animation natives use stable even handles for the PC's 32-bit animation pointers, revalidated by a weak reference. The real `CloudSkyFoggy.obj` visual and material are loaded by `zd_scr --check`, which creates its shipped `SkyMat` instance and verifies that a queued layer-colour update reaches its run-time draw. That check is isolated, and the live Front Gates now executes its SCR modifier with the real sky objects. Thunder playback and the flashes still require paired render/sound checks against retail. [V EXE/data; I for host handles]

The model's global initial buffer and an instance's variable buffer are distinct: Front Gates' model buffer is 296 bytes with zero object references, while its instance has 60 bytes containing `c_thunder01`, `c_lighting_curve`, `ao_thunder` and `c_door_rotate` references. `0x6ECEF0` copies each model's initial values into a combined buffer, then `0x6EF080` matches instance descriptors to model descriptors with `0x6EE340`'s case-insensitive name search and copies the shorter byte span into the model buffer; `0x6EF680` recurses if nested field shapes differ. Every shipped instance override is flat, matched and equal sized. `scr::Program::load` now binds all 23 instances this way; Front Gates' resulting initial keys for `c_thunder01`, `c_lighting_curve` and `c_door_rotate` match its `.ins`. `0x61BE80` clones both the bound model global buffers (`+0x100/+0x104`) and an instance-variable descriptor (`+0xFC`); `0x617B70` resets the live model buffer from its initial one. The host retains 32-bit resource keys instead of the PC's resolved pointers [I]. The per-frame scheduler is `0x638EC0`: it resumes five function slots after waits, calls `0x639690` for each rule's input/output gates, selects group winners in `0x639A40` (priority or the game's random state), then runs selected execution streams. An isolated rule-state transition check is **not** evidence that live thunder works. [V EXE/data]

`0x63A5B0` resets the expression cursors to the **current procedure frame's** saved values. The VM previously cleared the whole host stack at an assignment; that erased a caller's pending destination across a nested procedure. It now restores the frame base. The resource check executes the shipped Front Gates `LD_Test_ActorPivotInBV` procedure with a probe of the AI method native: its `popproc`, 140-byte stock reset, field assignments, `outprocstack`, inline method name, object selection, AI native call and scalar return all produce the expected `(object=60006592, name=Test_ActorPivotInBV, stock[0]=0, stock[0x28]=pivot)` and return 1 to its caller. This validates the bytecode path, not the live zone test or world dispatch. [V]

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

### Live integration and remaining coverage (2026-10-10)

`Objects::loadWorldModifiers` installs the shipped `SCR` instances from each loaded world's `.mdf`; their `scr::Runtime` runs the five init tracks and rules each frame. A retained world keeps its rule and track state on world reinit, while globals with descriptor flag `0x200` copy their initial value to the live slot (`0x618D10`). The Front Gates `5F10C6AF` starts its `5F10C6B6` init track with all nine `VFX_Lightning_Background_*` objects present. `0x6F1AE0` stores procedure-variable descriptors by their serialized index, not file order: `LD_Exec_PlaySnd` serializes 0,3,2,1. Looking up the index fixes the 140-byte stock that its gamecode native receives. `Test_ActorPivotInBV` is registered at the DLL's `0x1002DEC0`/`0x1002FFC0` entry, so the shipped zone test now reaches its actual body. `SCR_MdfMe` (`0x66DBB0`) and `WOR_GetMdfWorScript` (`0x755780` → `0x6A2980`) resolve live world modifiers by type and ordinal in the source script's world. [V exe/data and live trace; host 32-bit pointer handles remain T108]

The reached Front Gates maths use `MTH_FloatCurve` (`0x64FB60` → `0xB61450`), the four curve bounds (`0x64F920`/`0x64F9A0`/`0x64F820`/`0x64F8A0`), and seeded randoms (`0x651750`/`0x6507C0`). The latter share the engine's already mirrored seeded generator (`0xB92B70` for integer, `0xB92B30`/`0xB92940` for float, whose unsigned word is rounded to float, multiplied by 2^-32 and then by 2). `OBJ_RotateGlobalZ` (`0x6D1430` → `0x6D14C0` → `OBJ_RotateGlobal` `0x6D1500` → `0x6D7C00`) rotates each basis vector's X/Y components in the object's space (the world's, or its father's for a child, whose local block it turns: `0x62F650`) and keeps its position. `OBJ_RotateLocal` (`0x6D1A00`, and its single-axis `0x6D1820`/`0x6D18F0`/`0x6D19C0`) and `OBJ_RotateGlobal` scale their angles by the current event cue's fraction (`DAT_00DAD3BC`, set by `0x791060` before a cue's vt+`0x38`) while an event modifier applies its tracks (`DAT_00DAD3B8`, set by `0x770770`): an event script's rotation step is spread over its cue, and an SCR rule's isn't scaled. The engine keeps that state with the event runtime (`k3d::eventCueScale`) and the scale in the natives (`obj::OBJ_RotateLocal`/`OBJ_RotateGlobal`), as the exe does, rather than in two opcodes; `zd_scr --check` turns an object a quarter turn at fraction 0.5 and gets an eighth. [I] They turn the engine's matrix's scaled axes where the exe turns the block's unscaled rotation and keeps its scale (T140). Other traced general natives now cover object position and sight get/set (`0x6D04B0`/`0x6D0560`/`0x6D05F0`/`0x6D3070`/`0x6D31B0`), vector norm/normalize/dot (`0x653680`/`0x653710`/`0x6530C0`), and basic float functions (`0x650BD0`, `0x64F3E0`, `0x650B30`, `0x64F540`, `0x650800`, `0x64FDE0`). These are general opcode handlers, with no thunder-specific branch. [V exe]

The M10 loop's `LD_GetPlayerByID` exposes a second native path. The DLL's `Exec_GetPlayerObject` (`0x102D7470` → `0x102DF010` → `0x102DB1E0` → `0x1019A080`) returns `OBJ_ObjRefGet` of the active slot's actor. SCR then calls `SCR_ObjRefResolve` (`0x66E120` → `0x606D50`), which returns null for a destroyed reference and otherwise the live object. The host keeps that lifetime rule with a serial in the DLL's 32-bit result and a world-local 32-bit object token after resolution [I, T108: pointer representation]. The object natives accept both tokens and shipped object keys. `MDF_Geti`/`MDF_Seti` (`0x753050`/`0x754130`), `OBJ_Rejoin`/`OBJ_RejoinAndOrient` (`0x6D0B20`/`0x6D0BA0`), `SCR cint` (`0x6F48E0` → `0xAA23D6`, `_ftol2`'s low word), float and vector epsilon (`0x6503D0`/`0x653870`), linear and angular vector blend (`0x652E10`/`0x652DE0`) and signed vector angle (`0x652C00`) are now general VM paths. `poppproc` (`0x6FB1F0`) binds a caller address as a procedure's by-reference argument; the host now retains that address until the call returns. `zd_scr --check` checks that a resolved object reaches its class method and becomes invalid after destruction, and `--vm-check` checks the by-reference write. [V exe/DLL/data; host bridge as marked]

The next general native group reaches object duplication (`0x6CE090` → `0x6CE3F0`, `0x6CE260` → `0x6CE340`), queued destruction (`0x6CDDC0` → `0x6CDCF0`), distance (`0x6CDF10` → `0x6CDFD0`), X-axis/horizon and banking (`0x6CEAF0`, `0x6CEC90` → `0xB62F00`, `0x6CD210`), and position with cut (`0x6D06A0` → `0x6D0730`). Copies return a live-serial-checked SCR object token [I, T108]. The camera's view horizon, sight and position (`0x64A280`, `0x64AA40`, `0x64A5A0`) copy the corresponding columns of the selected view matrix; `CAM_View3Dto2D` (`0x649DF0`) uses the existing engine projection (whose host viewport scaling is still [I, T69]). `TIME_Get` (`0x677430`) reads the engine's shared clock. These wrappers are independent of the Front Gates script. [V EXE, host representations as marked]

The shipped `LD_Text_LIB` uses the engine's STR system, not FIRe. `0x517590` allocates a numbered UTF-16 slot, `0x517C30` displays into it, `0x517690` inserts using a visible-character position or `/M<n>/` marker (`0x517AC0`/`0x517DC0`), and `0x517540` deletes it. `STR_InsFloat` (`0x675D70`; its wrapper `0x675C60` sign-extends the precision to 64 bits) formats with `%f` for precision −1 and otherwise `%.<n>f` (`0x45DC80`'s `L"%%.%df"`), into 64 wide characters through `vswprintf_s`; the host had clamped the precision to 0..32 [I, T142: a text too long for the buffer or a precision below −1 fails `vswprintf_s`, and the engine inserts nothing]. `STR_Display_W`'s wrapper at `0x6759B0` has three inputs; `STR_DisplayViewport_W` at `0x675880` adds the fourth viewport byte. The VM keeps the interpreter's UTF-16 literal as a 32-bit pointer token (`0x700120`), so a `popproc` copies the pointer rather than inline text; `STR_StringGet_W` returns an equivalent handle. `0x6FB380` can return the whole 140-byte `LD_Text_Create` stock. The shipped `LD_Text_Create` procedure runs in `zd_scr --check` against its real `FONTS.mat` and `_fonts.obj` references. `STR_MaterialSet` (`0x517890` → `0x518C40`) selects the first layer of each `.mat` submaterial, reads the texture’s font pointer at +`0x64`, writes its width/height at +`0x1000/+0x1002`, and returns the number of non-null sources (zero when already selected). The texture callback `0x54EFF0` reads a `0xC0DE` marker, version 1, two scales, then u16 glyph codes and four floats (u0,u1,v0,v1) into 256 slots. In the shipped `FONTS.mat`, four of 17 SimpleSprite submaterials bind a TEX with a `.fod`; `zd_scr --check` verifies their glyph UVs and lays out `HI!` through the same source table. [V EXE/data for the store and source table; I for 64-bit pointer tokens]

The 2D STR draw path is now present. `0x4AA9A0` selects and order-sorts entries in the current viewport, `0x516350` reads each glyph's FOD UV and multiplies its width and height by TEX dimensions, FOD scale, text scale and viewport width/640, `0x516AB0` aligns the lines, and `0x48E770` expands the descriptors into screen quads with the inverted V pair. The Metal pass draws those 2D quads into the window output after post-processing and FIRe. `0x4802C0` queues them early through `0x4AA9A0(view,1,0)`, but `0x48E0D0` retains flag 1 on their batches and `0x48DF00` excludes them from `0x47FD00`'s early `0x48E550(0,0,0)` flush. They draw in `0x47F5E0`'s final `0x48E550(1,...,0)`, after `0x47FD00` has run `0x4B8F70` (post) and `0x4C1050` (FIRe). The cursor follows this final filtered draw, preventing scene refraction/chromatic effects from distorting it. The shader follows the shipped PC `SimpleSprite` cache's VS key `0x1e` and PS key `0x81e` (texture × vertex colour × `VS_Element.f4_DiffuseColorMul`). The glyph's packed colour (`/C`'s low 24 bits, `0x518610`'s hex, with `/A`'s alpha above) is copied into the quad's vertices unchanged (`0x48E770`: the vertex's `+0x14`, format `0xB`, position, UV and colour 0), and the type table declares colour 0 `UBYTE4N` ([../../formats/lighting.md](../../formats/lighting.md)): red is the low byte, so `/CFF0000FF/` (the controller's pressed "+", [../inventory.md](../inventory.md) 9.4) is red, as in retail; the host had read it as `0xRRGGBB` and drawn it blue. `--str-test '/jxcyc//S1/HI!'` uses the shipped FONTS material and renders a centred fixture. `0x517E90` parses `/Fd X=... x=... Y=... y=... bgc=... bgs=... bgf=.../`: the large-key margins are pixels, lowercase are viewport fractions, and `bgs` selects a character UV from source `bgf`, tinted by the packed `bgc`. `0x516350` emits this as a type-2 descriptor and `0x516AB0` stretches it to the text or `/Fw`/`/Fh` rectangle plus the margins, before the letter quads. `0x516AB0` also confirms the ordinary centered/right line shift uses each line's measured width, not the optional box width; the host now does likewise. These are host fixtures, not retail comparisons. The 3D-attached `STR_Set3D` path, and word-wrap/justify options remain T109. The six `STR_Set3D` words in shipped streams are all inside `LD_3DText_Create` and `LD_Text_SetFX`; no shipped rule or external procedure calls either function directly, so they are not reached in the current campaign graph. [V for EXE and stream inventory; I for untested draw comparison]

Further general operations now mirror `MTH_VecProjSegmentOnPlan`/`...Segment` (`0x653A80`/`0x653B40` → `0xB6C7B0`/`0xB6C8D0`), `MTH_VecRotate` (`0x653CA0` → `0xB6C9A0`), curve marker and packed colour (`0x64F790`, `0x64F080` → `0xB61C40`, whose colour blend is `0xB60620`), local object X/Z rotation (`0x6D1790`/`0x6D1930` → `0x6D1A00`), and the visual's instance colour (`0x7DB0A0` → `0x7DB1E0`). The colour curve's extra packed colours are loaded from `.crv` when version > 3 and flag 2. `DBG_Error`'s registered body at `0x829D80` is empty, so its opcode advances without effects. These are general functions, not thunder branches. `0x7EEA90` registers the PAR component interface with ID 10: `0x0064000A` in `VFX_Helico_Update` is `PAR_SubFX_Seti` (`0x7EE6F0` → `0x7EE810` → `0x84A950`), not the viewport's same-numbered family. The four stack arguments are sub-FX, parameter, index and value. `MDF_Geti` (`0x7ECAB0`) returns a sub-FX pointer for parameters `0x33`/`0x34`/`0x35`, so the 64-bit host validates an opaque 32-bit token against the live emitter. PAR also registers `PAR_ResetOldMatrix` at `0x0010000A` (`0x7EDD30` → `0x7EDE40` → `0x4DCB80`), which queues particle command `0x200C01/0` with the item's matrix; its `0x4DCAF0` consumer copies only the 12-byte old position at item +0x178, which the host applies to the emitter's previous position [I for that host item mapping, T108]. The `SCR_MainActorGet` word in `LD_Test_PlayerDistance` reads EXE `DAT_00DA7338` (`0x66DA00` → `0x66DA80`); `SCR_MainActorSet`/`Clear` (`0x66DB30`/`0x66D9C0`) write it. Neither the DLL nor the EXE has a caller of those setters beyond their registered SCR wrappers, and no shipped stream contains either setter word, so the BSS-initialised slots stay zero. The host carries a four-slot table [I for capacity: the EXE has no bound check] rather than treating this as a special-case constant. `MDF_Setv` (`0x3AA0FFFF`, `0x754470` → `0x7545E0`) completes the shipped registered-opcode inventory. It pops a vector, index and parameter and calls the selected modifier's vt+`0x84`. The VM and AI table mirror that general call; `zd_scr --check` runs it on the shipped sniper line. The four occurrences in `Snipe_Update` set parameters 100, 101, 150 and 151 on component class `0x12` (EFF). The EFF factory is `0x75C2A0`, its state change is `0x808410` → `0x63F550`, and its vt+`0x84` is `0x75C4B0` → `0x531930`: the queued `0x200C00/1` command carries both the indexed key and vector. The item command dispatcher `0x4DB690` calls `0x5318A0`; keys 150/151 update its basis, and type-2 keys 100/101/102 go through `0x52F7D0` into the line’s A/B/Z. The two shipped `LensFlare_Snipe.gfx` resources are EFF v1/type 2 (the named resource is a line/laser, not the `.lns` flare). The loader `0x808590`–`0x8088E5` selects `VFX_Laser_Sniper.mat`; the material list points to a single `SplashRabbids` layer. `0x52F0B0` allocates four vertices and six indices; `0x52ECF0` projects the camera onto AB, makes the camera-facing cross vector (or uses Z if degenerate), scales by the file’s 0.02 width and writes A±offset/B±offset with UV 0..1; `0x4DAEA0` supplies the two triangles. The host now loads the EFF modifier, accepts all four `MDF_Setv` calls, collects its item with its owner’s visibility/sectors and draws the line in the forward SplashRabbids pass. `zd_scr --check` checks the shipped resource, native command, and the EXE’s billboard corner calculation. The host maps the effect’s vertex normal to the resource Z for its common Splash shader [I, T108]; a live `Snipe_Update` render and retail comparison remain open. Static coverage is 159/159 registered opcode words, *not* 159 verified gameplay effects. [V EXE/data except marked inference]

The section-apply test is also a world state test, not a property of the thunder script. `0x639690` checks each rule's `sectionApply` against the sector's active count at `+0x244`; when that count is zero it restarts the rule and does not evaluate the input. `0x600E50` changes that count for a sector and all 64 entries of its `au32_Actif` list. The player's update `0x100DB340` calls `ViD_SectoUpdateApply` (ABI 1788, `0x6C9820` → `0x602340`) on its position, capacity eight, and its previous sector list. The engine queries the sectors with three increasingly large spheres (0.1, 1 and 10), lowers the old list, raises the new and its active links. The host now follows this call through the ABI and feeds the counts to the SCR rule gate. A new level clears its host counts; guarding a stale previous sector against a negative count is [I, T108] until the loader's sector-list reset is traced. [V EXE/DLL/data]


**Waits inside library procedures.** The PC call wrapper `0x6F46C0` forwards status 3/4/5 from `0x6F5A90` to its caller, rather than treating a child wait as a script error. The host now preserves the child’s locals, aliases, expression addresses and resume word across the frame boundary; `zd_scr --vm-check` checks one- and two-level waits that return values 77 and 83 to a still-pending caller assignment. The host keeps separate buffers where `0x6F5A90` places children after their parents in one scratch buffer [I, T108]. No shipped procedure can: the 149 library procedures hold no wait opcode (`0x08190000`, `0x081C0000`; `data_census.py scr`, [census](../../formats/census.md) 5), only 3 of the 6 script functions and 52 of the 85 rules wait, so this checks the interpreter behavior rather than a retail mission path. [V EXE call/status path; I host frame representation]

**A script that destroys its own object.** `OBJ_DestroyRequest`'s wrapper (`0x6CDDC0`) runs `0x6CDCF0` on the selected object (nothing for null) and returns status 3 when that object is the frame's own (`+0x2400C`, the event track's bound object or an object SCR modifier's owner). `0x6F46C0` returns 3 from every procedure it called, and `0x638EC0` resets that track's or rule's PC to its start and returns at once: the other tracks, the remaining rules and `0x6784A0` wait for the next frame; the EVE script runner (`0x839450`) stops the cue's words. The host's evaluator returns `Aborted` and `scr::Runtime::tick` ends the same way; `zd_scr --vm-check` runs a rule whose procedure destroys its own object (a probe of the native) and checks that neither the procedure's next words, the rule's, nor the next rule run, and that the rule restarts from its start; `zd_scr --check` checks that the engine's native returns status 3 for a shipped object's copy that is the frame's own. [V EXE]

**State across a world reinit and a save.** `0x601880` calls `0x618D10` (with its parameter 0) before the objects' reinit (`0x601CF0`) and its world modifier reinit passes (`0x6A2870`, vt+`0x1C`; `0x6A3030`, vt+`0xCC`). `0x618D10` adds one to a counter (`0xD32738`), empties the `SF_` flag buffer (`0x66EB90` → `0xB7DA70` on `0xDAC370`), makes a new `PHOTO` table (`0x4D9920`), resets the STR store (`0x518BA0`: every numbered slot emptied, the font material and its source tables dropped; `STR_MaterialSet`'s `0x517890` runs the same reset when the material changes), zeroes the four `SCR_MainActor` slots, runs `0x617B70(1)` on the `SCR_Universe` model (`0xDA7350`) when it has rule lists, and copies the instances' variables whose descriptor flag contains `0x200` from initial to live storage. None of the 23 shipped SCR models has such a variable. The font material comes back from `BasicGlobal`'s reset (`0x1018DF00`) in a session and the outgame manager's init (`0x102EEC20`) in the front end. The host's `scr::worldReinit` does the STR reset and the slots at the start of the world's reinit, and the flagged-variable copy runs per instance in the modifiers' reinit. The rest can't act on the shipped game [I, T134]: the counter only stamps the procedure-call links `0x6F3630`/`0x6F46C0` cache, which the host resolves by name; neither the shipped SCR code nor the DLL uses the `SF_` flags or the `PHOTO` table; and the shipped `default.cfg` comments `SCR_Universe` out, so no universe model is loaded (`0x618EF0` → `0x61BD20`) and `0x617B70(1)` never runs. The SCR modifier’s vtable at `0xC902D0` has generic no-ops at +`0x1C` (`0x627F00`) and +`0xCC` (`0x567E10`); neither calls its full reset at +`0x14` (`0x6178A0`). Thus a world retained through reinit keeps its rules, waits, five tracks and globals. The host now does the flagged-variable copy and preserves the rest; `zd_scr --check` keeps the shipped `Start_Thunder`/`Sun_Thunder` transition and globals across a reinit. A newly loaded SCR world constructs its instance from its model/instance initial data. The PC save writer serializes `rabbids_save::Profile` at `0x101BF100`/`0x101B7820`; its registration at `0x101C7030` contains `worlds`, whose `rabbids_save::World` fields are the per-object records listed in [saves.md](saves.md) 3. Neither reflected class has a SCR field. The SCR instance at `0xC902D0` also has no save/read virtual in its modifier interface. The game restores script-caused world changes through the saved sequencer/door/spawner/pickup records and bypass replay, rather than serializing the SCR interpreter's live rule flags, wait timers, tracks or globals. A fresh process therefore starts those from its compiled instance. [V EXE/DLL reflection and save call path; the absence claim is limited to the shipped PC profile format and SCR modifier interface]

Checks: `zd_scr --vm-check` and `--check` cover the VM and all 23 instance graphs
(518 linked calls). `tools/check_scr.py` enters/exits Front Gates' thunder zone
and rejects a stopped modifier. `tools/check_scr_worlds.py` smoke-runs M04,
M06, M08, M10, M12, M15 and M17 for 1,800 frames with reached rule/native
assertions where present. These stationary 30-second runs do not establish
end-to-end mission coverage. All 159 opcode words occurring in shipped streams
have evaluator handlers; occurrence and citation coverage do not prove every
handler's behavior. Live EFF appearance comparison, STR wrap/3D/other viewports,
retail thunder synchronization and later mission paths remain T107–T109.

The Front Gates sound check runs the shipped thunder rules for 130 seconds under heavy rain and samples the mix buses. The engine's all-children multi-player had omitted `0x5DB380`/`0x5DB2F0`'s first-child stop request: each main strike left its zero-timer scene-mix snapshot alive, eventually muting the zombie bus. With the traced parent lifetime restored, the zombie bus returns to its baseline between strikes and never accumulates more than one strike's ducking ([sound.md](../../formats/sound.md), Snapshots). A repeated player-footstep probe remains admitted with a 20 kHz cutoff and its bus unchanged. The bug reproduces even with the weather manager dry; a separate live check is still needed for the reported loss of player foley.

**Opcode citations, audited (2026-10-10).** Each of the 159 opcode words that occur in shipped streams was matched against the exe's own registrations, read through Ghidra rather than `tools/scr_registry.py`: the `ADD`ed IDs and their handler and name pointers in `0x618F30`, `0x657520`, `0x7D7630` (interface 3) and `0x7EEA90` (interface 10), 868 entries, and the 2,222 call sites of `0xB7E6E0` for the `…FFFF` natives, 36 of them shipped. Every shipped word has an evaluator case, and every case's comment cites that registration's handler, its wrapper or its registrar. The literal types are `0x00140000`/`0x00150000`/`0x00180000`/`0x00190000` (`SCR_eval_TYPE_4`, `0x746EA0`), `0x00170000`/`0x005F0000` (`SCR_eval_TYPE_string`, `0x700120`) and `0x00340000` (`SCR_eval_TYPE_rule`, `0x700060`); `0x00180000` occurs once. The audit checks the citations, not each handler's behaviour.

**The raw-stock methods the shipped rules reach (2026-10-10).** Following every rule's and EFC function's calls through the libraries finds 21 distinct method names passed to `SCR_CallAINativeOperation`. Each DLL body tests `param[2] == 0xA423B612` and then reads the 0x8C-byte stock by word; an object field is an `OBJ*` on PC (`0x1000B810` takes a handle on it). The gamecode now reads (and, for `Exec_ZombieInfoGet`, writes) those fields through `ai::EngineInterface::scrObjectGet`/`scrObjectWordGet`, the same 32-bit object words the script's natives use (`scr::Environment`), kept by `wor::Objects` (T108). [V DLL]

**The native registry (2026-10-14).** The exe fills one registry, module by module: `0x618F30` the base types, `0x657520` the `SCR_eval_KEYWORD_*` keywords with the SCR, TIME, STR, MTH, COLOR, CAM and DBG natives, `0xB7E6E0` each AI native's script wrapper (the `…FFFF` words: OBJ, MDF, WOR), the visual component's interface 3 (`0x7D7630`: VIS, MATANIM), the particles' interface 10 (`0x7EEA90`: PAR) and the sound kits' component 22 (`0x80CDC0`: `SND_Play`, `SND_Stop`). The engine keeps the same split: `scr::Evaluator` runs the keywords and base types, and every other word is a native of `scr::natives()` (`Script/Registry.h`), which each module fills from its own natives file (`scrRegister`: `scr`, `time`, `str`, `mth`, `cam`, `obj`, `wor`, the visual's and the material animations', `vfx`, `snd`). A native pops its arguments and pushes its result through the evaluator (`popWord`, `popVector`, `takeObject` for `ultraobj`'s selection, `takeModifier` for `ultramdf`'s…), returns status 3 when it destroyed the frame's own object, and reaches the world through `scr::Environment`: the frame's "me" modifier and the 32-bit words that stand for the PC's pointers to objects, modifiers, material animation instances, particle sub-effects and `.mat`s (T108). The curve natives read the world's curve cache, which the gamecode's reflection curves share (`wor::Objects::curves`; `MTH_FloatCurveMarkerSet` marks the shared curve, as `0x64F790` does). `zd_scr --vm-check` runs the evaluator against probes over the registry (what it hands a native and the statuses a native returns); `zd_scr --check` runs the engine's natives on shipped objects (OBJ_MDFGet and MDF_Setv on the sniper line, the AI method call, a packed modifier reference, OBJ_DuplicatePosSet, OBJ_PosGet and OBJ_DestroyRequest's status 3 on the frame's own object, another SCR modifier's globals through `ultramdf`, the material animation natives).

| Method (DLL wrapper → body) | Stock fields | Reached from |
|---|---|---|
| `Test_ActorPivotInBV` (`0x1002DEC0` → `0x1002FFC0`) | +0x28 zone, +0 invert | 18 rule files |
| `Exec_PlaySnd` (`0x1001BA60` → `0x10021870`) | +0 item, +4 bank rank, +0x28 source, +0x2C position | thunder, M12 |
| `Exec_GetPlayerObject` (`0x102D7470` → `0x102DF010`) | +0 slot | M10, M12, Thames loop |
| `Test_ObjIsOnScreen` (`0x1002E730` → `0x100324B0`) | +0x28 object, +0x14 up/down margin, +0x18 left/right margin, +0 debug | M04, M09–M10 |
| `Test_ObjectInBlueLightRange` (`0x1002E760` → `0x100328E0`) | +0x28 object, +0x14 screen radius, +0x18 distance | M10 dialogue |
| `Test_OBJ_CustomBits` (`0x1002E6D0` → `0x10032030`) | +0x28 object, +0 bits, +4 invert | M06, M15 |
| `Test_MissionObjectiveIsActive` (`0x1002E610` → `0x10031750`) | +0 mission, +4 objective | M06 |
| `Exec_PlayDialog` (`0x10297E90` → `0x10298490`) | +0 rank, +4 random, +8 TXD rank, +0xC TXD sub-rank, +0x10 priority, +0x28 text owner, +0x2C speaker | seven rule files |
| `Test_SpawnerTemplateStatusGet` (`0x1023C540` → `0x1023D8F0`) | +0 value | M04, M10, M15 |
| `Exec_ZombieInfoGet` (`0x1023C4B0` → `0x1023CE50`) | writes +0x14 health, +0x28 zombie object, +0x2C its puppet's object | M04, M09–M10 |
| `Exec_SwitchPlayerFlashLightMode` (`0x1001BDF0` → `0x10022F90`) | +0 type (the trigger's `m_FlashLightType`) | M12, Thames |
| `Test_JammerDeathIsFinsihed` (`0x1023C4E0` → `0x1023D870`), `Exec_RemoveSpawnedZombie` (`0x1023C420` → `0x1023CCF0`), `Test_DoorIsOpened` (`0x10151750` → `0x10156BF0`), `Test_DoorIsUnlocked` (`0x101517B0` → `0x10156C30`), `Test_EnterInventory`/`Test_ExitInventory` (`0x10030AB0`/`0x10030BC0`), `Test_EnterScanner` (`0x10030AD0`), `Test_IsDialogFinished` (`0x10030CC0`), `EnemiesCountGet` (`0x102907E0` → `0x10291990`, the alive list's count at +0x16C) | no parameters | M04, M10, M12, M17… |

`Test_ActorPivotInBV` is its own body, not `Test_PivotInBV`'s state machine (`0x10033600`), which the host previously reused for it: the active players (`0x102DB610`: a game player in state 0 with an actor), each actor's puppet of kind 0, that puppet's object in the zone's ZDE modifiers (`0x10033AC0`). `Test_ObjectInBlueLightRange` is true while the scanner shows (the DRC manager's `+0x6E3` bit 0), the object projects on view 2 within the radius of the screen's centre, and the first player is nearer than the distance; its Trigger path (`0x1002D730`) copies only the object and leaves both floats uninitialised, and no shipped trigger names it. `Exec_SwitchPlayerFlashLightMode`, `Test_JammerDeathIsFinsihed` and `EnemiesCountGet` were not registered before; the first two are also named by ten and three sequencer triggers (M12's Nursery). Smoke runs of four SCR worlds with `ZD_SCR_TRACE`, before and after: M10's `Sondra_Dial_BlackLightRoom` received −1 from the unregistered blue-light test once, took the true branch and played one extra dialogue line; it now polls the test (621 false results in 600 frames) and plays four lines instead of five. The Front Gates and M09–M10 traces are unchanged. Against baselines from Codex's `8600c342`, the full regression differs in two text cases, both from these methods: `missions_nightmare` gains a HUD battery event at frame 39, because M00's `LD_SEQ_SwitchOFFLights` trigger now switches the torch off (`m_FlashLightType` 23); `zombie_type_explosive_corpse` (M10) gains the Prepper's DRC line `VO_ACT2_M10_FD_01_PREP_DRC_0007090` at frame 221, because `Exec_PlayDialog`'s raw stock now plays the line that the trigger-only path silently dropped. Every other text case and every render is identical, and `tools/check_scr.py` still starts the thunder at frame 153.

## 8. Object references and the loader [V]

**How a reference finds its object.** Every object reference the scripts carry is a key, and every one is looked up in the loader's table (`0xB88970`: a key's resource, filled as the loads make them) by `loa::Interface` vt+`0x28` (`DAT_00DB9258`, `0xB92EE0` → `0xB88A00`), a lookup that reads no file: a trigger's own object (its binding, `0x6DBA50`), a trigger's parameters (decoded at their first run, `0x10297DE0` → `0x1000BF10`: reflection's `IdentifiableServicesInterface` vt+`0x28`, then its resolve pass, whose callback `0x1000B920` turns each object field, type `0x28`, into its object through `ai::EngineInterface` vt+`0x18`, `0x6DAB30`: the loader's lookup), `OBJ_IsLoaded` (`0x6CEFA0`), the instances' object fields [I: through the same resolve callback; the instances' apply isn't traced] and an event's bindings (the `.eve`'s aliases hold keys, `0x774BD0`; type 1 the object, type 2 an object reference, `0x6FFBF0`). An `.ai`'s `.reflx` is read for its data only (`0x7058D0` → `0x705AD0`): its reference table, where the keys sit with flags `0x10000001` and their offsets, loads nothing, nor does the header's reader (`zd_FileHeader_Read` `0x4690D0` → `0x469360` reads `m_key`, `m_privFlags`, `m_userFlags`) or `big::RefSerializer` (`0x47A570`, the key alone).

**What the table holds.** The loader's queue (`0xB880C0`, loa vt+`0x10`: a key, where to write the result and the type's callback; the key through the swap table first, `0xB88910`) is resolved by `0xB88400` (vt+`0x38`): a key already held counts one more reference, another is read by its callback and held (`0xB87D20`). Only three loaders make objects, the callers of `zd_OBJ_LoadCallback` (`0x6E9740`): a world's object list (`zd_WOR_Load` `0x6A35F0`), a prefab group's members (`0x7E0D40`) and a table's object group's (`0x7A66B0`, a `.tbl`'s group: a character's parts). A level state's load (`0x60F4F0` → `0x60E940`) loads each of its slot-0 worlds that way (the prefetch of slots 1–7 reads files only, world.md), and an unload releases each object of the dropped worlds (`0x610FD0` → `0x6A23C0` → `0x6311A0`: loa vt+`0x14`, `0xB88640`, which forgets a key when its last reference goes). So the table holds the objects of the state's worlds, the kits' included, and no other.

**No load on demand.** Even a read can't find an object outside them: the BIG reader looks a key up in the archives of its context stack (`0xBA7AA0`: `big::ImplementationLinFSZ` `+0x74`, the top context first; a global index, `+0x84`, only with the byte `+0xA0` [I: what sets it isn't traced; `data.inf`'s words set `+0xA1`, `+0xA2` and `+0x40`, `0xBA8270`, and the shipped one has none of them]). The boot pushes the common archives (`0xBA8580`: `Gen_Common_*`, `Video_Common_*`, `SndStream_Common_*`, then `Mip0_Common_*`, which the PC data hasn't), and a state's load pushes each world's own archives (`Wor_<key>_*.lin.bfz`, big vt+`0x40`, `0xBA99C0`) while that world loads, then pops them (vt+`0x44`, `0xBA8B10`). An object packed only in another world's archive can't even be read then.

**What a reference to an object outside the state's worlds does: nothing.** The lookup finds none, and the method, field or event gets a null object. In the engine: `wor::loadedObjects` (`World/WorldGroup.h`) lists the objects a state's load makes (its slot-0 worlds and the kits, with their prefab and table groups' members), `wor::Objects::loaderHolds` tests a key against it, and every lookup by key finds none outside it: the triggers' parameters and objects and the SCR words (`levelObject` without a model), the gamecode's references and templates (`ai::EngineInterface::levelObjectGet`, `objectGet`); what the host keeps as models stands in for the kits' objects (T10, T42), and the stand-ins left are deviations.md T260. `ZD_LOG_UNLOADED=1` logs each key a lookup doesn't find for that reason.

**In the shipped data** [V data, `tools/level_scripts.py --unloaded`]: over the 553 level states (the groups whose slot 0 loads `_kit_interne`), 965 references from 233 objects name one of 506 objects that some state loads without it: 650 trigger parameters, 294 instance fields, 21 event track lists' objects. Nearly all are the streaming's: an object of one sub-area naming one of the next (a door's teleport destinations, `AI_Mover` doors, `Exec_GaoControlFlagSet` lists, the generator's sounds in the Safe House states without the room), or a kit manager naming a template of a kit the state doesn't carry (the special zombies' puppets of `MNG_CharactersCycling`, `m_SpecialsZombies`: the screamer's in 92 states of 553), where the null is what the area expects. Ten name an object that **no state loads with them**; the church teleport below is on a disabled track:

| Referrer | Reference | Object (its world) | What the null does |
|---|---|---|---|
| `CineEVT_RTC_BuckFG_Sleep`, `…_BuckHUB_Sleep`, `…_BckLaneGS_Sleep` (the shelters' sleep cinematics), `CineEVT_RTC_BuckBkHUB_Shelter`, `…_BckLaneGS_Shelter` (two shelters' wake-ups after a continue) | `m_Stop_TriggerExec`: `Exec_PlayDialog` `m_TextOwner` | `CineTXT_Rebirth` (`BFD016E5`, the Safe House's `REBIRTH_Cine`) | the Prepper's line (file 0, entry 8/3) never plays (known-bugs #204) |
| `CineEVT_RTC_RebirthChurch` (the rebirth in the church, M13 and M14) | track 1's trigger at frame 266: `Exec_Teleporter` `m_Destinations` | `Teleport_PJ_Rebirth` (`87D11999`, `REBIRTH_Cine`) | track 1 has flags `0x1100` (disabled): the stale destination is never consumed (retired known-bugs #205) |
| `PFB_GPE_JumpOver_10`, `COL_JumpOver` and their `$AFD` copies (the Palace's jump-overs) | `m_CollisionExclusionObject` | `COL_Nursery_B2_Muret` (`AFD0818D`, `BrkLnNur_Topo_LD`) | a null in the exclusion list, as the wall isn't there to exclude: nothing changes |

Checks: `tools/check_bed.py` (`bed_sleep`): the Front Gates sleep's end with `--dialogs` and `ZD_LOG_UNLOADED`: the lookup of `CineTXT_Rebirth` finds none and no line plays.

### M06 lab drawer trace (2026-11-04)

[V data] `SEQ_M06_Retour_Labo` step 2 enables the interaction on
`LeterBoxdrawer01` when the player carries item 527. The drawer's
interaction uses `AI_Mover_OpenTiroir` and sets custom bit 1. Steps
3–5 consume the book, call `Exec_Move` on `AI_Mover_CloseTiroir`,
then enable the auto-sonar upgrade and auto-injector pickups and open
the drawer again. Step 10 separately waits on `Test_IsAutoInjectorIsFull`
after the player scans and kills the patient.

[V DLL] The mover is `rabbids::AI_Mover`, class `0xDE59D95A`,
registered at `0x1014A270`. `Exec_Move` (`0x10147D70` →
`0x101482A0`) reads the requested flag, stores it at `+0x247`,
and calls `0x10148B90` when set. `Test_IsOver` (`0x10147E00` →
`0x10148E00`) tests the active mover path's completion. The class and
its distance-translation update is mirrored (T278).

[V DLL, data] `0x10149A10` prepares the configured entries (or the
owner for an empty list). `0x101487F0` transforms the authored
direction by each object's starting axes and normalizes it before
forming the endpoint. `0x101481B0 → 0x10148E80 → 0x10149370` advances
each live object's position by speed × dt, clamps at the endpoint and
updates the leg counter, reverse speed and endpoint delay. The object
position setter also updates attached children. Both lab movers are
one 0.25 m leg at 0.5 m/s. The Circus gate and grille movers use the same
branch with their own target lists and distances; its zombie cages are raised
by `CineEVT_RTC_Open_CG_*` events instead ([campaign](campaign.md) 6).

The sonar upgrade is both a child of the drawer and a target in the
mover's own list. `ZOMBI.exe` `0x710F40 → 0x62FBE0 → 0x62EC80` saves
a moved child's world transform in its father's space. With the old
host setter the sonar lost its own move when the father placed it
again. After the fix its final X is −35.635 m instead of −35.510 m,
where the interaction ray hit `LeterBox.obj` above the pickup.

The `check_bunker.py` drawer check supplies the book and Prepper Pad
level 2, uses **GIVE THE BOOK**, checks the drawer's placements, and
collects both items with **PICK UP**. The sonar upgrades the Pad to
level 3, the injector is empty, and step 6 completes. The Circus
sequences use the same mover class. The full Circus encounter remains
a separate playthrough check.

### Live movers in M04, M06 and M08 (2026-11-04)

The mover's whole state machine is in [../../gpe/mover.md](../../gpe/mover.md); `tools/check_movers.py` runs each of the data's seven combinations on its real objects (the probes below are the first ones).

- **Front Gates container [V DLL/data].** `Zombie_Container` drives the same encounter at
  `-27.807,-19.443,-0.119`. The stinger `SND_Seq03_ZombieOpenDoor` already plays after the
  sound-kit trigger audit. `Ld_Seq03_Container_DoorA_1` has a −130° local Z leg at 200°/s.
  The mover now applies the incremental rotation (`0x101491B0 → 0x10149800 → 0x10301500`)
  and counts the completed leg. The probe checks its final heading, the stinger and all
  three spawner activations.
- **Ravens Flat lift [V DLL/data].** `SEQ_Default_ASCMotion_and_DoorsInt($A1)` runs the cabin
  door reclose movers. The main sequence waits for their `Test_IsOver` before it starts the
  cabin's 24 m translation. `0x10148470` captures the target and waypoint frames.
  `0x10148FE0` samples the old elapsed fraction, slerps rotation and interpolates translation.
  It snaps to the waypoint and completes the leg when the clock passes the duration
  (`0x101482F0`). The door leaves are cabin children. The EXE's explicit matrix setter
  (`0x710F00 → 0x62F880(1, 1) → 0x62EC80`) retains the changed child matrix relative to
  its father. Hierarchy placement derives the world matrix from that local without
  replacing it [I, T281]. In the probe, both sets of leaves reclose, the cabin and player
  rise 24 m, the lift loop plays and the arrival sequence opens the doors. The probe uses
  the shipped buttons and places the player in the cabin and within the arrival volume.
- **Lab drawer [V DLL/data].** The mover switches its two endpoint sound lists through
  `0x10148E80 → 0x10148C80`. The mover owns the bank and the moving object supplies the
  position. The drawer's existing book handoff replay now emits `GPE_DocDrawer_Open`,
  `GPE_DocDrawer_Close`, then `GPE_DocDrawer_Open` as the drawer reopens.

## Sondra’s Swamp encounter

[V DLL/data] The live Swamp actor is `95D00CCB Sondra_H_F.obj` in
`PFB_Sondra($95D)`. Its `rabbids::Sondra` instance is `95D00CCC`, with 37
interest points and action kit `44D0605E`. The Tower actor `E4201305`
has 22 points and its own kit. The Swamp cinematic uses the separate
`A6D03152 CineSondra_H_F_swamp.obj` and `A6D03155` event tracks. The
live actor had no registered class, so its skeleton never left the bind pose
and its rifle never fired.

- `0x1018CF40` registers `rabbids::Sondra` (hash `0x8E6582C1`).
  `0x10188900` builds a current action node. `0x10188CB0` dispatches idle,
  snipe, entry into strafe, strafe and entry back into snipe. Idle
  (`0x10186B20`) latches the point’s trigger, waits `m_timerBefore`,
  resolves live zombies through their spawners (`0x1023CEF0`), and waits
  while the player is within the authored safety radius of an explosive
  target. `0x10187600` advances past validated points and returns to
  timed-out points. `0x10187300` handles the optional idle look loop.
- `0x10187740` fires once at action signal `0x3E9` or at action end. An
  explosive target gets a PAF of type `0x101`, damage 2000 and impulse 10
  (`0x10010780`). A regular zombie gets the direct forced-head hit
  behaviour (`0x10092E50 → 0x102626A0 → 0x10253F60`). The separate
  `rabbids::SoundAction` modifier reads list 2000 (`0x1024D780`), including
  its sound channel (AI native 2705, DLL call at `0x1024D9EA`).
- `0x10186960`, `0x101874D0` and `0x10188490` advance the travel actions
  across the waypoint’s plane. The action’s magic box drives the DYN
  (`0x10187F90`). `SEQSAVE_LD_Sondra_Explo` checks both initial spawners
  for death before applying the cinematic. The EVE tracks control the live
  and cinematic actors. The live action node resumes the route after the
  cinematic.
- `0x101885B0` copies the rifle and laser. `0x10188DB0 → 0x10187AC0`
  updates them at the end of the object pass. The rifle follows
  `RightProp1`; the beam starts at the rifle’s muzzle plus the authored
  offset and takes the first hit within 250 m (mask `0x10801`, excluding
  Sondra and her rifle). The beam uses `LensFlare_Snipe.gfx` and its normal
  EFF line draw. The EXE’s type-2 width and colour writes go through
  `0x75C440 → 0x5316D0 → 0x531640 → 0x52F790` and
  `0x75C490 → 0x531850 → 0x531730`. Sondra sets red and 0.01 m. The
  `Snipe_Update` SCR elsewhere also writes this component class.
- The wait at a movement point (`0x10186B20`) turns the actor’s sight
  toward banking × horizontal travel by `elapsed / (m_timerBefore + 0.001)`.
  `0x10186960` sets the perpendicular sight directly during the entry action.
  `0x10187F90` passes the full magic-box turn to `OBJ_Rotate_FromTo`
  (`0x6D21B0 → 0x6D1D60`) when the item sets bit `0x1000`.
- `0x10188DB0` solves the pose before placing the rifle and laser. Action
  item bit `0x20` enables the solve and ramps its blend at 10/s. The 1.2 rad
  aim cone (`0x10300CD0`) is measured around the actor’s sight. The solver
  measures yaw and then pitch in the `RightShoulderProp1` frame, applies the
  reflected curves to the spine, shoulders and head, and solves both
  hand chains toward the turned prop frames (`0x10011F70`, 20 passes,
  0.01 m). On leaving the aim action it blends the cached joint transforms
  back to the animation at 10/s. `RightProp1` is a child of `RightHand` in
  `H_M_reg_Skelet.skn`.
- `0x1008D6E0` returns the translation of the cached Spine matrix, written
  to `+0x9AC` by `SKL_GlobalGet(0x530EC1CB)` at `0x1008695C–0x1008697B`.
  Sondra uses that point to track explosive zombies and apply the shot;
  ordinary live targets use the actor’s eye. The laser uses the cached aim
  direction during interest-point tracking and the rifle’s sight otherwise.
  The first hit’s object is cached by `0x10187ED0 → 0x1000B810`.
  The idle handler compares that reference with the target’s puppet or
  the direct explosive object (`0x10186DCC–0x10186E0F`) before starting a
  shot. The cache is consumed in the next update.
- The rifle used the moved object matrix while the body’s skin still used
  a previous transform. The EXE publishes DYN contacts and rotation through
  `0x7BEC80 → 0x62F880 / 0x62FA40`, and the resulting change places
  the skin (`0x6382C0 → 0x63DAC0`). At the pre-cinematic capture the two
  paths previously put the same hand 0.81 m apart. They now agree.

The `sondra_swamp_encounter` check applies the entry volume that M09’s camp
objective enables, then enters it and the first position volume. At 15 and
60 FPS it checks both explosive deaths, zero player shots, the sniper cue,
the cinematic dialogue, and over 10 m of movement without leaving the wall.
The Swamp renders capture the beam before the first shot and the pose after
the cinematic. A continuous campaign run and the Tower fight remain retail
comparison points.

Against `875335a7`, the pre-shot render changes with the tracked aim and
synchronised skin placement. The post-cinematic render also samples a
different pose because the laser-hit check delays both shots. The two
zombie ragdoll traces, four ladder traces and `cctv_office_mission` are
identical.

The focused comparison against `c53373ce` keeps the CCTV mission handoff
and the SCR world smoke checks identical. The four `zombie_type_explosive`
cases and `barrel_chain` differ only in the Tower Beach diagnostic count.
It now runs 437 of 454 gamecode objects, up from 436, because the live Sondra
instance registers. Their combat, damage, sound and mission traces match.

The live actor starts at Z 3.8333 and the cinematic actor at Z 3.8673.
The live actor rises by up to 0.68 m before the cinematic at 60 FPS. The
DYN reports show wall contacts on the edge at Y −27.5973, Z 4.6066 as it
rises. The shipped `95D00CC9` DYN is a single 0.3 m sphere with its centre
0.3 m up, and ControlZ is clear. None of the five Swamp actions sets the
vertical magic-box bit `0x8000` read by `0x10187F90`. The actor returned to
the walkway at 8, 15, 30, 60 and 120 FPS. Compare the rise and the reported
fall during the first walk with retail before changing the collision path.


### Tower glyph walls and the nerve-centre greeting

`SEQ_Scan` and `SEQ_Scan_2` test their own glyph's scanner mark and run
`Exec_GaoControlFlagSet` (DLL `0x100201C0`, mode 1) for the wall, particles
and sound. They activate the wall's EVE modifier through `Exec_MdfActive`
(`0x10020F40`). The two dormant particle objects `D2D00552` and `D2D00565`
are placed in `_kit_VFX_objects.wor`, a boot world loaded through
`0x45B830 → 0x610FA0` and added by `0x60D560`. They must be live objects
for the DLL's activation lookup. The host includes that world in its
selective kit load [I, T10]. Both sound objects use a signal-6 kit for
`GPE_Doors_WallGate_Open.set` in `MTha_M10_CallForEvac_SND.wor`.

`tower_glyph_first` and `tower_glyph_second` exercise the shipped scans and
show the corresponding PAR emitter register and emit. Both sound-kit
dispatches were observed in the same runs with `ZD_SND_LOG=1`.

The 2026-11-05 audio replay checks the decoded wave as well as the kit
dispatch. Both scans start `GPE_Doors_WallGate_Open.PC.son` at frame 165
of the fixture, at −933/−934 mB. The distant `Focus_Chill` scene mixes
previously suppressed these bus-2 sounds by another 2416 mB; the
`0x5DBB80` distance-weight correction also restores these openings.

`91D021DB SND_Bell` tests the nerve-centre keypad door `E42010A8` with
`Test_DoorIsUnlocked` (`0x101517B0` → `0x10156C30`). Its kit starts
`Amb_Sfx_Tower_Bell_Lp.set`; it stops when `11000509 LD_ZDE_Helico_Start`
has custom bit 1. In the real-keypad replay, unlocking at 3.4 seconds
starts the bell before the next sample at 4 seconds, at −1333 mB.
`SND_Music_Escape` tests that same helicopter-start bit and requests music
50 at priority 110, without a delay (`MusicPlayer`, `0x10250520`). The
set begins with `Mus_Extract_Tower_Intro.PC.son` (36.43 seconds), followed
by the evacuation loop. Its authored `In_FastExp.crv` fade takes **15
seconds**. The approach replay decodes the intro immediately, fading
from −9374 mB at 6 seconds to −2034 mB at 20 seconds. `tower_audio`
protects these starts, decoded waves and levels. No new start delay or
volume override was added; exact listening/timing on the continuous
retail route remains a comparison for the maintainer.

The greeting comes from `Sondra_Bunker` in `M10_Dialog.eru` (`E42002C0`).
`LD_Test_ActorPivotInBV` waits for `LD_ZDE_Enter_Bunker` (`E420040C`), then
the rule waits two seconds and calls `LD_PlayDialog` with `DIAL_M10` rank 14.
On the way in, `Spawn_Bouh` in `M10_Labyrinth.eru` runs
`OBJ_RejoinAndOrient` (EXE `0x6D0BA0 → 0x6D0C20`) to move the live
`BCD008C0 VFX_Zombies_WaterRise` to the spawner. That placement is in
`_kit_VFX_characters.wor`. The host previously kept only its template,
so the failed lookup halted the whole M10 SCR modifier, including the
greeting and evac rules. The placement now loads with the fixed kit
[I, T10]. `tower_nerve_centre` opens the second glyph wall, walks into
the scare, then places the player in the authored greeting volume.
The particles emit and the welcome plays. A separate start in the greeting
volume also played the rank-15 follow-up.


### Tower helicopter and rooftop evacuation

`Thames_Mission_Gen.wor` owns the live `110004C3 Helico` and its
`E4200579` SCR instance. Init track `E420057D` hides the helicopter with
`SCR_Helico_Activate(0)`, using `OBJ_ControlApplySet` (`0x6CD3D0`)
and `OBJ_ControlRenderSet` (`0x6CD620`). It then changes to
`E42008F6 Mission_Helico_Script`. `SEQ_Mission_Helico` selects the M10
or M17 branch. In M10, the catacombs exit volume `110004BA` starts
`SEQ_Zombie_Traitor`. That sequencer's actions set bit 1 on
`11000509 LD_ZDE_Helico_Start` through `Exec_OBJ_MultipleCustomBitsSet`
(DLL `0x10021520`). This releases the approach track and enables the
helicopter's signal-6 sound kit. The other aircraft asset,
`E4201F4F BrokenHelico`, starts hidden and belongs to the crash sequencer.

The host could run the init track before the deferred session reset
(`0x1019DA00 → WOR_Reinit`). The reset restores authored apply and render
flags (`0x601880 → 0x601CF0 → 0x632250`) while retaining the SCR track.
That put the helicopter back at its parked placement and restarted the
rotor loops. PC's world pass skips the modifiers of a world whose
loading bit is set (`0x601010`, set by `0x60E420`, cleared by
`0x60D9F0`). The host's sliced commit now holds the first tick of new SCR
instances through the session reset [I, T289]. Running tracks in
retained worlds continue with their existing state.

`tower_helicopter_before_flight` captures the former parked aircraft's
view. `tower_helicopter_stream` checks arrival from the Swamp, and
`tower_helicopter_approach` enters the catacombs exit volume and defeats
the wave through the gameplay damage path. The live root then leaves its
parked coordinates and the rotor kit plays. A sound-source probe can
still observe the authored kit briefly during the loading frames,
before the init track disables it. Both branches' flights are checked
(2026-11-10): `tower_helicopter_attachments` flies M10's `WP_Helico_00a`…`14` in
order (bits set as the checkpoint sequencers would), and `ending_campaign` M17's 19
`NET_Helico_NN` targets from the sewer exit to the hover at `NET_Helico_08`, then
plays the ending film, in one process from M16's film
([campaign.md](campaign.md) 4). The flight is the script's alone: no `NET_*` native
is in it or in `Helico_LIB.efl` (T72). The extraction itself, the player boarding
at `NET_Helico_08`, is a retail check.

`M10_Evac.eru` starts the initial zombies from `E420011B` and waits
for the player in `E4200DD9` to start the rooftop waves. Its
`Nb_Zombies` rule reads the seven spawners via `LD_Zombi_StatusGet`.
`Spawn_Evac_Tower` sets bits on `WP_Helico_12` and `WP_Helico_14`
after the kill/timer and clear-zone tests. `tower_rooftop_waves`
exercises both volumes and all seven kills, including the delayed
third rooftop spawn and the `SEQ_ClearZone` completion.


The targeted comparison against `2c1e0cf9` has these differences:

- `zombie_ladder_tower_dock` follows the corrected ladder action and exit.
- `tower_bunker_code` enables and completes the formerly blocked scan.
  `tower_decipher` still reaches level 4 and adds the kit load to its log.
- Both `tower_glyph_*` cases add their live particles. The helicopter's
  idle loop is gone from the sound-source reports after the loading frames.
- `tower_helicopter_before_flight` loses the parked aircraft.
  `tower_helicopter_stream` and `tower_helicopter_approach` lose its early
  loop during play, and the approach still starts its movement and music.
- `tower_nerve_centre` adds the scare particles and the welcome, and the
  unresolved rejoin error disappears.
- `tower_rooftop_waves` still clears all seven spawns. The kit inventory
  appears in its log and the Prepper sequencer finishes a frame later.
- `missions_nightmare` and `flow_area_nightmare` only add the fixed kit
  world and its object count. `scr_frontgates_thunder` and the three
  `sondra_swamp` cases compare identical.

## Section_LD: what applies the sections that wait [V data, 2026-11-14]

`rabbids::Section_LD` (`Rabbids/Gameplay/Traversal/`, OT-1207) starts once, when its object first applies. 48 of the 62 sections have the control flags `0xC55` and start at the load; 14 have `0xC51` / `0x20C51` (no apply bit) and start when a level script applies them: an `Exec_GaoControlFlagSet` with `m_mode` 1 (apply and render), from a `Sequencer_LD`, or the object being in the random list of another section. The references of every `.ai`, `.reflx`, `.eve`, `.tre`, `.obj` and `.wor` of the data to the 62 objects name who does it (the sequencers' own listing by `tools/level_scripts.py` prints the wrong object for a self-referencing name, so the reflection files' reference tables are the evidence):

| Section(s) | Applied by | When |
|---|---|---|
| `LD_Section_Revisit_Circus`, `_Armored`, `_Spitters`, `_Explosifs` (`MBrkLnCh_Revisit_DAYNIGHT_LD`) | `SEQ_ActivLDsectionAImovers` | `Test_PivotInBV` on its own box (the player's pivot inside it; at 98.02, 23.94, -4.22) |
| `LD_Section_Revisit_Labyrinth_Nurse` (`MThaToBe_Revisit_DAYNIGHT_LD`) | `SEQ_Active_Section_Nurse` | `Test_PivotInBV` on `LD_ZDE_Active_Nurse` (at -250.07, -41.60, -26.07) or `Test_MissionIsValidated` 12 |
| `LD_Section_Revisit_Labyrinth` | `LD_Section_Revisit_Labyrinth_Main`'s path (`m_RandomObjects`: one list of two objects, one drawn; the Main section starts at the load) | the list's draw |
| `LD_Section_Speciaux` (`Front_Revisit_LD`) | `LD_SectionTRIGGER_Speciaux` | `Test_MissionObjectiveIsValidated` mission 6, objective 1 |
| `LD_Section_RevisitM08_Part01`, `_Part02`, `_Part03` (`MBrkLnRF_M08_RavensFlat_LD`) | `SEQSAV_RevisitM08_Part01`..`03` | `Test_PivotInBV` on the sequencer's box and `Test_ZombiSpawnedDead` of its spawners at 0.75 |
| `LD_Section_M13Revisit_Catacombs` (`MBrkLnCh_M13_SaveTheGirl_LD`) | `SEQSAV_RevisitM13_Part02` | the same, 14 spawners |
| `LD_Section_M13Revisit_SewersCaves` | nothing (no object, list or script refers to it) | never: the section stays off |
| `LD_Section_Rebirth_Ponton` (`MThaTo_M10_CallForEvac_LD`) | `SEQ_BeachZone_Clear` | `Test_ZombiSpawnedDead`, ratio 1, of the six beach spawners |
| `LD_Section_Rebirth_Z2` | `SEQ_LabyrinthZone_Clear` | `Test_ZombiSpawnedDead`, ratio 0.8, of eight spawners |

The engine mirrors all of it through the sequencers (nothing in the section's own code applies the others): `tools/check_section_ld.py` (`section_ld`) teleports the player into the Circus's and the Nurse's boxes and validates mission 6's objective 1, and the sections start by their scripts and by nothing before. The five story-world ones wait for spawners to be dead (combat), which a headless run can't bring about, so the check applies them by hand (`--obj-apply`) as the exec would; they choose no path anyway (the id lists are empty or `Choice` is 2). A section never touches a door: the 491 objects the 62 sections name (their one path's `m_Objects` and random lists) are all spawners, checked by `section_ld` ([../../gpe/doors.md](../../gpe/doors.md) 11.8, the Revisit's locked doors). `Test_Section_LD_PathChosen` (`0x10246BE0` → `0x102471B0`) is registered with the class: the trigger's first int against the chosen path (`+0x4C`); the registration's record has no parameter class and no shipped trigger names it.
