# The game flow: checkpoints and saves

Part 4 of [../flow.md](../flow.md) (conventions there). When the game saves, what a save holds, the files on PC, and loading back. The inventory's own content (what each slot means, the counts) is [../firearms.md](../firearms.md) 2.3 and the inventory package's; here only how the save stores it.

## 1. When the game saves [V]

Two things happen at different moments: the **snapshot** (`0x101C0020`) copies the live game into the save manager's current profile in memory; a **save request** makes the save manager write files.

**Snapshots** (`0x101C0020`: the player's state `0x101BFD50`, the game manager's part into `SM+0xD50` `0x101B34A0`, the missions into `SM+0xD60` `0x102E7850`, a manager's into `SM+0xD90` `0x102C5C90`, `SM+0xE64`): at every area change (`SynchroLoading` `0x101B46E0`, unless a life has ended; the GamePad map's shortcut travel, `rabbids::APPMacroMap` `0x10217C30`), at the bed, at death (`0x101A03E0`), after the credits (`0x1019E560`) and in `Exec_SaveAndGoToMainMenu`. Besides, objects write their own record into the current map's record as they change (3): a sequencer when a sequence with `m_Save` completes, a door when it opens or closes (`0x101BFB20`), a pickup when taken…

**Save requests** (the counters `SM+0xEB8`…`+0xED4`, each served by a state of the save manager's machine, 2): the profile is written (`0x101BE7D0`, `SM+0xEC8` += 1, only while saving is enabled, `SM+0xAF4`) by:

- **the beds** (`rabbids::InteractiveBed`, 4: `WP_LD_Trigg_REST` in `SafeHouse_Common` and the three shelters `MBukPaBFGa_TopoSASshelter_LD`, `MBukPaBH_TopoSASshelter_LD`, `MBrkLnGS_TopoSASshelter_LD`): the player's sleep (behaviour `0x4A`) **refills the health and the torch**, takes the snapshot, stores the bed's picked resume state with the current map and requests the save (1.1);
- **death** (`0x101A03E0`, when the rebirth rule has bit 2: the campaign's 0x6F has it): the zombie record, the rebirth state and the rebirth's resume state, then the request (death.md 2);
- **`Exec_SaveAndGoToMainMenu`** (`0x10022080`: the campaign's two final cinematics).


### 1.1 The bed [V]

**The bed** (`rabbids::InteractiveBed`, hash `0x31DDF48F`, 0x340 bytes, registration `0x1017CCB0`, constructors `0x1017C6E0` / `0x1017C750`, vtable `0x10334298`; `rabbids/gpe/interactive_bed.cpp`): `m_interactiveCallback` (`+0x30`, an `InteractiveCallback`), `m_TriggerTest` (`+0x2A0`), `m_ResumeWogByMission` (`+0x320`), `m_CineToActivate` (`+0x330`) and an on byte (`+0x338`, 1 from the constructors). Its reset (vt+`0x10`, `0x1017CAF0`) puts the callback on the bed's object with the bed's modifier (`0x1015E270`), resets it (`0x1015E440`), gives it its prompt (`0x10098A10`: the players list's menu bank, file 5, entry `0x99` "SAVE", or `0xA0` "SLEEP (can't save)" while the save manager's machine, `SM+0xE70`, is in its state 5, `0x10013AC0(5)`: never here, T123), hooks the begin check (`+0x188`, `0x1017C8D0`) and the activation (`+0x198`, `0x1017C9A0`), and takes the object's position and sight as the callback's base point and direction (vt+`0x18`, vt+`0x2C`; the point's height 0) and switches the bed on. Its init (vt+`0x14`, `0x1017CA80`) does nothing. **Its update** (vt+`0x1C`, `0x1017CAA0`) enables the callback as the bed is (`cb+0xA1` = `+0x338`) then runs it (vt+`0x48`): the interaction manager offers only an enabled template, so until 2026-10-16, when the host's update didn't copy the byte, no bed was ever offered in play (the tools' `--bed-use` called the use directly).

The beds' objects: the Safe House's (`51113C5B`, control `0xC51`) starts off and `LD_Seq_COmmon` sequence 4 ("ACTIVE BED": the player entering `LD_ZDE_Place_Holder_SurvivorKit`, by the bed, while mission 1 is active) switches it and its AI on, M01's sequences 19 and 20 switch it off while objective 1/7 (John Doe) is active and on once it's validated, and the later missions' sequences on (M03's "BED ACTIVE", M09, M11, M13, the revisit); the shelters' (`0xC55`) start on. Each bed's callback: the Safe House's `m_Range` 2.5, `m_AllowedAngle` 90, `m_Direction` 298.8; the shelters' `m_AllowedAngle` 45. Each bed's cinematic: `CineEVT_RTC_SafeHouse_Sleep` (`REBIRTH_Cine.wor`), `CineEVT_RTC_BuckFG_Sleep`, `CineEVT_RTC_BuckHUB_Sleep`, `CineEVT_RTC_BckLaneGS_Sleep` (the shelters' `_CINE` worlds): `rabbids::ActivatorEvent`s whose objects start off (`0xC51`), with `Test_AlwaysTrue` as their start test, kind 1, `m_LockInputs`, `m_LockNPCs`, `m_HideHUD`, `m_HideCrosshair`, `m_ReinitAtEnd` (and `m_HidePlayers` but the bunker hub's) [V data].

**The use**: E on the "SAVE" prompt (the callback's single press, `0x101614C0`) starts the callback (`0x1015E300`), whose begin check (`0x1017C8D0`) runs `m_TriggerTest` when it has a method: all four are `Test_PivotInBV` in mode 1, key type 1 (a `rabbids::BunnyPuppet` in the zone), life type 2 (alive), on the bed's own zone, inverted. A living zombie in the bed's zone makes it 0: the bed makes the player the callback's user (`+0xD8`), shows the menu bank's file 5 entry `0x89` "It's not safe to sleep!" for 1.5 s (`0x1015DF70`: the HUD's message, `displayActiveText2Event`), forgets the user and refuses. Otherwise the interaction (behaviour `0x34`) uses the callback, whose activation (`0x1017C9A0`) starts the sleep: behaviour `0x4A` from the user's actor's table (`+0x324`; its own class, 0x14 bytes, vtable `0x1031AAA4`, when the table has no factory for it) holding the bed's object's reference (`OBJ_ObjRefGet`, `+0xC`), started direct (`0x10253F60`).

**The sleep** (behaviour `0x4A`, priority 3, channel 1; `rabbids/behaviours/player/behaviour_sleep.cpp`):

- *enter* (`0x100F81A0`): the game manager's HUD's `displayFadeEvent("1")` (`0x1012EC70`), the actor's game player's controller in action set 3 (`0x10196A90`: no gameplay action reads), the time and the one-shot cleared; the bed (the reference resolved, `0x100F45A0`: its object's first `InteractiveBed`) off (`+0x338` 0, so its prompt goes) and its cinematic's object applied (`0x1017CA40`: the object's vt+`0x6C(1)`), which starts the event (its start test passes): the cinematic camera, the survivor hidden in the bed's animation (`Shelter_Exp_SleepInBed`), the inputs and the NPCs locked, the HUD hidden, and its sound tracks: `EVT_Save_Safehouse.set` at frame 0 and `EVT_Save_Safehouse.smx` at frame 359 in the Safe House, `EVT_Save_Shelter.set` in the shelters (the music the user remembers);
- *update* (`0x101030C0`): the time counted; while the profile's save is asked or running (`0x101BD1F0`: `SM+0xEC8` with the machine in state 6, or state `0xD`) it runs; before the actor's `m_SleepTime` (`+0x384`, 3 s) it runs (aborted when asked to stop); then, once, **the one-shot** (`0x100F5150`): the refill (`0x1001E290`, on the actor: the health its maximum, vt+`0xE0` with `0x10255240(0)`; the battery `+0xEC0` 99; the torch's inventory slots' count 99, `0x100E2650`; the torch left on or off as it is), with the DRC manager's macro map the current place its shelter (`0x10215A10(20)`, [macro_map.md](macro_map.md) 6), the snapshot (`0x101C0020`), the bed's resume state (`0x101B1F40` on `m_ResumeWogByMission`) with the game flow's map (`GF+0xA8`) kept (`0x101BFC20`) and the profile's save asked (`0x101BE7D0`); after it, it's done once the bed's cinematic is (`0x1017C880`: the event's class-`0x45` instance's active byte `+0xF4` clear; ready without an event);
- *stop* (vt+`0x18`, `0x100FA230`, whatever the reason): the cinematic's object off (`0x1017CA60`), the bed on, the controller's action set 0, `displayFadeEvent("0")`; done (1) when the one-shot ran, else failed (2).

**The sleep's picture** [V, 2026-10-16]: the event's camera (`CineCam_BuckFG_Sleep` in the Front Gates shelter, a child of `CineWP_LinkCam` at the bed) follows the shelters' shared CINA in its father's space, from above the survivor lying down onto the mattress ([../../formats/video.md](../../formats/video.md), CINA cameras); at its frame 420 a script track applies the cinematic's render block (`BuckFG_ShelterSleep_RTC_CINE.rdp`: opaque black, 1 s fades; the Safe House's `REBIRTH_Sleep_Cine.rdp`), so the screen fades to black before `Exec_StopCinematicCamera` and `Exec_Teleporter` (frame 484) take the view back to the first person beside the bed, and at 597 switches it off, so it fades in on the get-up (`Exec_StartPlayerAction`, 590). The HUD's `displayFadeEvent` that the sleep's enter and stop send has no listener in the PC's `HUD.feu`: the fade is the render block's. Until 2026-10-16 the host placed the camera in the world (rolled, looking up past the cordon) and ran neither block. Checks: renders `bed_sleep_camera`, `bed_sleep_black` and `bed_sleep_fade_in` (the Front Gates sleep 400, 520 and 720 frames after E: the survivor on the mattress from above, black, the get-up fading in).

The cinematic ends with the wake-up's get-up (the event's script starts behaviour `0x23`, then `0x48`; death.md 3) out of the bed, the inputs back. The event's `m_ReinitAtEnd` rewinds it, so the next sleep plays it again. The actor (rank 10) switches it off the frame after its session ended (rank 32), and the exe's object pass skips it from then on (`0x601010` → `0x602FE0` tests each object when it reaches it): until 2026-10-16 the host's pass still applied it once, its `Test_AlwaysTrue` started a session again and the event, switched off in it, kept the player manager's current cinematic with `m_LockInputs`, so the player could neither move nor sleep again after a bed (T159). The shelters' events also end with `Exec_PlayDialog` (`m_Stop_TriggerExec`) on `CineTXT_Rebirth` (8/3), an object of the Safe House's `REBIRTH_Cine.wor`, which no shelter state loads: the trigger's parameters find their objects with the loader's lookup, which holds only what the state's loads made and reads no file (`0x1000B920` → `0x6DAB30` → `0xB88A00`, scripts.md 8), so the text owner is none and the line never plays, in the exe as here (known-bugs #204) [V]. The DLL has no time skip at a bed.

**After a continue** the bed is offered during the wake-up (the Safe House's `CineEVT_RTC_Rebirth_Load`: `SAVE` selected at frames 163 to 253 of a `--continue`): the interaction manager's selection tests no cinematic (`0x102B5630`: the game player's state, `0x100DD070`'s DRC application 7, behaviours `0x3D` and `0x43`, `+0xF60` and the current interaction; the template's enable, custom bit `0x10`, `0x10161400`'s life and deep water, the range, the angles and the sight; its prompt `0x1015DB70` neither), so the prompt goes to the HUD, which the event's `m_HideHUD` keeps undrawn (FIRe's players `0x240` until the event ends, frame 357, after the prompt went), and an E then does nothing: the template's press (`0x101614C0` → `0x10006980`) reads no action while the event locks the inputs (`0x10288D60`) [V].

Checks: `tools/check_bed.py` (`bed_sleep`): the Safe House bed by E after the survivor kit's zone (the prompt "SAVE", `0x4A`, the fade, the camera, the save, the wake-up, the bed offered again), its save continued in a new process, the refusal with a zombie placed in the bed's zone ("It's not safe to sleep!", no `0x4A`, no file), the continue's wake-up (the bed offered at frame 163 under the hidden HUD, FIRe's players `0x240` until 357, `ZOMBI --headless --fire-players`, and E pressed at frames 164 to 166 starting no sleep), the Front Gates shelter twice in a row with its sound (both saves, both cinematics, walking afterwards) and its closing line's text owner not found (`ZD_LOG_UNLOADED`, no line in `--dialogs`), and the bunker hub's and the Gas Station's beds. `tools/check_saves.py` keeps the file and continue checks through the tools' `--bed-use`, which now plays the cinematic too.

**Area changes and checkpoints don't write**: an airlock, a lift or a shortcut only snapshots; `rabbids::CheckPoint` only records itself (streaming.md 5). So quitting without sleeping loses everything since the last bed or death [V by the callers; retail check plan.md 3]. The front end's request `0x101BE7F0` (`SM+0xED0`) comes from `0x101A0760` in multiplayer only. While a save runs, the game flow requests the saving text (`0x101A0D00`, text 7 lines `0x32` / `0x33`, at least `m_MinimumSavingDisplayDuration` 1.5 s) and `0x101BD0E0` reports busy (the loading state waits for it). The PC PlayerInterface registered by `0x607F40` → `0x60AA40` → `0xB84270` has an empty text callback (vtable `0xD0F818` +0x3C → `0x627F00`); the timer and requests run, but this callback draws no saving text.

## 2. The save manager (`SM`, `U+0xA4`) [V]

`rabbids::SaveManager` (hash `0x81459685`; its fields, registration `0x101C2460`: `m_GlobalSave`, `m_VersusSave`, `m_DefaultProfile` `+0x340`, `m_DefaultAsymmetricProfile` `+0x6B8`, `m_RebirthState` `+0xA30`, `m_HasProfile` `+0xAF4` (saving enabled), `m_CurrentProfile` `+0xAF8`). Init `0x101BCE60`: the file names (`ZombiU_global`, `ZombiU_versus`, `ZombiU_info_0` / `_1`, `ZombiU_data_0` / `_1`: two slots, `slot0` / `slot1` in `0x101BB890`), then its state machine (`SM+0xE88`, built by `0x101BBC70`; updated by `0x101C0280` with `TIME_GetDT`). Its idle state 9, on event 2, goes to the first operation with a pending counter, in this order:

| Counter | State | Enter / exit | Operation |
|---|---|---|---|
| `+0xEB8` | `0x11` | `0x101BF480` / – | reset the save device, return to state 5 |
| `+0xEBC` | `0xA` | `0x101BED50` / `0x101BF900` | the global file: `rabbids_save::Global` serialised (`0x101B76C0`), the slots refreshed |
| `+0xEC0` | `0xB` | `0x101BEA60` / `0x101BF890` | enumerate files and read both slots’ summaries |
| `+0xEC4` | `0xC` | `0x101BEAE0` / `0x101BF8D0` | delete the selected slot's info and data files |
| `+0xEC8` | `0xD` | `0x101BF100` / `0x101BFA10` | **the profile**: `rabbids_save::Profile` serialised (`0x101B7820` into `SM+0xEF8`) and its summary `rabbids_save::ProfileInfo` (`0x101B7980` into `SM+0xEE8`: `gameover`, `easyMode`, `survivorMode`, play time, score, the date, deaths, the head (`SM+0xB04`), the visited level parts: a bit per set entry of the macro map's record's `visibleLevelParts`, `SM+0xCCC`), written as `ZombiU_data_N` and `ZombiU_info_N` |
| `+0xECC` | `0xE` | `0x101BF010` / `0x101BF9E0` | read the selected slot's profile |
| `+0xED0` | `0xF` | `0x101BF5B0` / `0x101BF900` | `rabbids_save::Versus` (`0x101B7AE0`) |
| `+0xED4` | `0x10` | `0x101BF500` / `0x101BFA60` | read `ZombiU_versus` |

The front-end slot list calls `0x101BCD90` for each `ProfileInfo`;
`SaveManager::slotInfo` returns the summary cached by the enumeration operation
(`0x101BD410`, `0x101BF830`) after reading `ZombiU_info_N`. A missing or invalid STMF record is an empty slot
(`0x101BD250`). This is separate from restoring `ZombiU_data_N`.

Each operation queues jobs (`SM+0xF0C`, objects with vtables `0x10337690`, `0x103376C0`, `0x103376D0`, `0x10337710`: delay, read and begin-work jobs) that call `savegame::SaveInterface` (DLL global `0x1039A114`: vt+`0x34` delete named files, vt+`0x44` the read buffer, vt+`0x48` its release, vt+`0x4C` the list of saves, vt+`0x50` busy).

## 3. What a save holds [V]

The serialised classes (the engine's reflection writer, `reflx::IdentifiableServicesInterface` vt+`0x2C(object, stream, classHash, 1, 0xFF)`), field names from their registrations:

- **`rabbids_save::Profile`** (`0x53E993C4`, 0x378 bytes, registration `0x101C7030`): `version`, `gameover` (`+4`), `easyMode` (`+5`), `survivorMode` (`+6`), `allowFriendZombies` (`+7`), `player` (`+8`), `worlds` (`+0x248`), `shortcuts` (`+0x258`), `missionProgression` (`+0x268`), `playerManager` (`+0x278`), `tutorials` (`+0x288`), `ressourceDistribution` (`+0x298`), `HUBStatus` (`+0x2AC`), `gamemanual` (`+0x2BC`), `notebook` (`+0x30C`), `achievements`, `reserved1/2`. The current profile is `SM+0xAF8`, so `SM+0xAFC` / `+0xAFD` / `+0xAFE` are `gameover` / `easyMode` / `survivorMode` ([../zombies.md](../zombies.md) 3.1 reads the last two as the difficulty: they're the profile's).
- **`player`** (`rabbids_save::Player`): `state` (`rabbids_save::PlayerState`: `newCharacter`, `character` (`rabbids_save::PlayerDna`: `profileName`, `idInfos` (`rabbids::CharacterIdInfos`: first and last name, job, age, woman), `m_SpawnData` (the body: family, template, head, skin set and colour, upper and lower body materials and colours, shape)), `loadedMapId`, `loadedWog`, `health`, `kills`, `playTime`, `inventoryLayout` (`rabbids_save::InventoryLayout`: `nb_slot` 10, `nb_holster` 6, `items` [{`type`, `count`, `countMax`}], `hotkeyAssignments`), `inventoryState` (`currentItem`), `xp` (`rabbids_save::PlayerXP`: `weaponsXP`, the six weapon categories' kills, written and read since 2026-10-16, [../weapon_level.md](../weapon_level.md) 4), `score`); `stats` (`deaths`, `combinedPlayTime`, `highScore`); `questItemsState` (`missionItems`, `lostItems` (`rabbids_save::QuestItemLost`: `items`, `world`, `position`, `id`; the bags of mission items a death left, [death.md](death.md) 4.1), `backPackItem`, `items`); `weaponProgression` (per weapon `weaponType`, `known`, `perks`: the items seen and the weapons' perks, written and read since 2026-10-15, [inventory.md](../inventory.md) 13, *The items seen*); `lastZombie` (`rabbids_save::PlayerZombie`, death.md 4); `zombifiedMapId`, `zombifiedWog`; `macromapState` (the map's visible parts, shelters, sewers, links, names, pins, the levels, the current shelter and level); `DRC_Level` (the Prepper pad's level, [inventory.md](../inventory.md) 10: written and read).
- **`worlds`**: one `rabbids_save::World` **per map id** (`0x101BCB90`: the current map is `GF+0xA8`; records of `0xD8` bytes at `SM+0xD44`), each a list per class of records keyed by the object's key (`0x101B7600`: the object's vt+`0x60`, a record made on first use): `lootInventories` (`rabbids_save::LootInventory`), `sequencerLDComplete` (`rabbids_save::SequencerLD`: `complete`, `details`; scripts.md 3), `doors` (`rabbids_save::Door`: its state, `unlockedBlockers`), `spawnerTemplates` (`dontRespawn`), `activatorEvents`, `pickableObjects` (`taken`), `ladders` (`unfold`), `C4Walls` (`explosed`), `mountedWeapons` (`ammoRemaining`), `hordes`, `scannerPickables`, `dialogsByMission` (`index`), and the CCTV hubs (`rabbids_save::HUB_CCTV` `scanned`); each record names its object (`rabbids_save::AIModelRef` `ownerKey`).
- **`missionProgression`**: per mission {`missionId`, `active`, `validated`, `objectives` [{`objectiveId`, `active`, `validated`}]}.
- the rest: `shortcuts` (`unlockedShortcuts`), `playerManager` (`characters`), `tutorials`, `ressourceDistribution` (`deeLettersUnlocked`…), `HUBStatus` (`scannedHub`), `gamemanual` (the manual's pages acquired: five lists of {`m_PageId`, `m_Pageacquired`}, written only by `Exec_AddNewGameManualPage`, which nothing calls, and read at the manual's readiness, [../game_manual.md](../game_manual.md) 3), `notebook` (the pages found: six lists of {`m_PageId`, `m_Pageacquired`}, written at each page acquired and read at the notebook's readiness since 2026-10-15, [../notebook.md](../notebook.md) 4).
- **`rabbids_save::Global`** (`0x323FBC90`): `version`, `options` (165 serialized key-binding entries, of which `0x10001E60` copies 132 active PC slots; resolution, full screen, V-sync, anti-aliasing, field of view, mouse sensitivity and inversion, volume, languages, subtitles, the pad's options…), `globalAchievements`, `survivorHighScore`, `progressionMaskChicken` / `Normal` / `Survival` (the missions completed per difficulty, 5.2 of scripts.md), `uplay`.
- **`rabbids_save::Versus`**: the multiplayer scoreboard.

**The inventory in the save**: the player state's `inventoryLayout` is the backpack application's slots one to one ({`type`, `count`, `countMax`}, 10 slots and 6 holsters; [../firearms.md](../firearms.md) 2.3: `AppInventory`'s 30 slots of `0x1C`, the load `0x101F9610` clamping each), `inventoryState.currentItem` the equipped item; the dead survivor's zombie carries an `InventoryContent` (`items` [{`type`, `count`}]); the quest items are separate (`questItemsState`).

### Mirrored in package 8 (2026-10-08)

| Path | Evidence | Current check |
|---|---|---|
| Default profile, bed snapshot, resume state | `0x101BB750`, `0x101C0020`, `0x101BFC20`, `0x100F5150` | `tools/check_saves.py`: health and torch refill, state and inventory in the file and after a fresh-process continue |
| Sequence records and bypasses | `0x101C0190`, `0x101BE640`, `0x10248CA0`, `0x1024E330` | The combined Safe House run holds seven records; a fixture marking the walkthrough sequencer complete confirms the restore path runs at boot (`B0`). The bypass lists run from that path; their individual world changes still need a targeted case. |
| Doors, spawners, pickups, ladder | `0x101BFB20`/`0x101BDFA0`, `0x101C01E0`, `0x101BFCA0`/`0x101BE310`, `0x101BFBB0`/`0x101BE130` | The same bed save restores the open door and taken pickup in a new process; ladder's type-3 `unfold` and spawner's `dontRespawn` are wired, live restore checks still needed |
| Loot containers and their dialogues | `0x101BFBD0`/`0x101BE180`, `0x101BFAF0`; `rabbids_save::LootInventory` `0x101CA8B0`, `rabbids_save::DialogByMission` `0x101CA4E0` | `tools/check_saves.py`: the looted badge locker's empty record, and the locker still empty after a fresh-process continue ([../loot.md](../loot.md) 4.1) |
| Quest items and backpack | `0x101C00E0` → `0x10211320`, `0x101BE550` → `0x102111E0`; `rabbids_save::QuestItemsState` registration `0x101B6F20` | The two item arrays and `backPackItem` are captured and restored; a fresh-process backpack check is in `tools/check_saves.py` |
| The macro map and the shortcuts | `0x101BFD50` → `0x101BFC00` → `0x10214E90`, `0x101BE380` → `0x101BE220` → `0x10214A30`; `rabbids_save::MacromapState` `0x101B6AF0`; `0x101B34A0` / `0x101B3430` (`SM+0xD50`, `rabbids_save::Shortcuts` `0x101C7980`); the summary's `visitedLevelParts` `0x101BF100` | `tools/check_saves.py`: the Safe House visited and its shelter in the file and after a fresh-process continue; `macro_map_travel`: the record taken at the shortcut's travel and loaded at the arrival ([macro_map.md](macro_map.md) 6) |
| Files and operation counters | `0xBC3470`/`0xBC3420`, `0x101BBC70`, `0x101C0280` | The three named files, their STMF versions and checksums round-trip; a corrupted checksum is rejected |

A sequencer's record holds a sequence's bit when its `m_Save` (`+0x56`) and `m_SequenceComplete` (`+0x54`) are set (`0x10248D30`), so a sequence restored complete at the init (`0x10248CA0`) is saved again; the profile's byte arrays (`details`, `characters`) survive the in-memory round trip of a death's snapshot and the rebirth's state replacement (CP29).

The Mac save directory is `~/Library/Application Support/zdecomp/saves` (or `ZD_SAVE_DIR` for an isolated run). Both the STMF envelope and the registered reflection stream are traced; file operations run on a native worker and publish completion at the frame poll. See the dependency audit below. The Mac path, old native-save migration and deterministic values for uninitialized PC fields are host adaptations (T276); they do not alter the record producers.

Applying the shipped `m_DefaultProfile` on a direct start also changes earlier tool captures: its torch slot is type 503 (on) with battery count 0, so the beam switches off during the flow's startup frames unless M01's script refills it. A direct subway scope test without a battery fixture is therefore darker than the old tool stand-in, which started with a full torch. The scope reticle, chevron, vignette and HUD gauge are unaffected.
Torch-specific and scope render regression cases use the tools-only `--torch-full` / `--play-torch-full` fixture after the flow reaches play. This restores their intended lit, full-battery starting condition without changing the new-game profile. The tools' `--profile rebirth|new` chooses the SaveManager's template before loading-end restore, so the override's inventory and torch survive it.

## 4. The files on PC [V code; I where marked]

- **Where**: the exe's `0xBC32F0` builds `<Saved Games>\Ubisoft\<name>\Player_<n>\` with `SHGetKnownFolderPath` (the known folder `DAT_00D21394` [I: FOLDERID_SavedGames]) and creates it; `<name>` is the save implementation's `+0x18` [I: the game's name, "ZOMBI"], `<n>` the user index. The fallback without `SHGetKnownFolderPath` (`SHGetFolderPathA(CSIDL_PERSONAL)` + `\Saved Games\…`) never formats its path: the test after the call reads the failed earlier result (an XP-only path; a platform-layer bug, not carried over, [../../fidelity.md](../../fidelity.md)). The PC service also has the Uplay implementations (`0xBD3140`, `0xBD3510`, `0xBD30D0`). The native host uses local files; it does not implement Uplay cloud transport.
- **The file**: a 16-byte header (`0xBC3470`) then the payload: `u32 'STMF'` (`0x464D5453`), `u32` the sum of the payload's 32-bit words (`0xBC3420`), `u32` the version (by the name: `global` → the resource type `0x9E`'s version, 8; `info` → `0x9F`'s, 2; `data` → `0xA0`'s, 2; `0xBC3570`), `u32` the payload's size. The payload is the reflection writer's stream of the class (`0xBB34A0`, `0xBB3790`, `0xBB3070`; the registered stream below), without a `KUHC` header.
- The save jobs (`savegame::SM_Saving`, `SM_Loading`, `SM_LoadingInPlace`, `SM_SelectingDevice`, `SM_Enumerating`, `SM_Deleting`, `SM_CommittingWork`: `0xBC25C0` and its siblings; `0xB98690` an in-place load, `0xB98740` a save) run on the exe's side.

## 5. Loading back [V; I where marked]

- **Continue** (the main menu, [campaign.md](campaign.md) 2): the slot's profile read; the state to load is the menu's `+0xA8`, the profile's resume state (the bed's or the rebirth's, `loadedWog`, `0x101AC6E0` → `0x101BE240`), with mode 1, or 2 when the survivor is a new one (`SM+0xB00`, the player state's first byte, `newCharacter`, `0x101BD1A0`); the loading screen plays `m_LoadingCine`, except for a new survivor (a save made at a death): the menu's loading cinematic guard (`0x1019D150`) refuses it, so the load runs without a video and the rebirth's film (`CineEvt_RebirthVIDEO`) is the first one (`tools/check_loading_video.py`).
- **After the load** (state `0xF`): `0x101BE4F0` restores the session from the profile (`0x101BE380`, the game manager's part `0x101B3430` from `SM+0xD50`, `0x102B1610`), then the set-up and the start place the player at the state's player start. The objects read their own records as they initialise: the sequencers' (`0x10248F40` → `0x101BE640` → `0x10248CA0`: the done sequences marked done and their bypass lists replayed, scripts.md 3), the doors' `m_InitialState`, the spawners' `dontRespawn` and the pickups' `taken` (the record paths are in the table and audit below).
- `Test_PlayerResumeSavedGame` (`GF+0xDC` is 1) starts the resume cinematics: the shelters' (`CineEVT_RTC_BckLaneGS_Shelter`, `…_BuckBkHUB_Shelter`, `…_BuckFG_Shelter`) and the Safe House's (`CineEVT_RTC_Rebirth_Load`, in `REBIRTH_Cine.wor`): the survivor waking in the bed he slept in. Their second start test is `Test_OBJ_CustomBits` on `CinePj_Survivor` (bit 1, inverted) [V data, all four], and the Front Gates shelter's first cue at play, `Exec_OBJ_MultipleCustomBitsSet`, sets that bit; the load's world reinit gives every object its file's custom bits back (`0x632250`: `+0x20 = +0x1C`), so every continue wakes in the bed, the same session's next one too. Until 2026-10-16 the host's reinit kept them: a second continue after a quit to the menu started standing beside the bed [V, the user's Front Gates save]. **The Front Gates shelter's** (`BuckFG_Shelter_RTC_CINE.wor` [V data]) has only `m_HideCrosshair` among its flags (no `m_Kind`, no hidden players, HUD or inputs) and starts in the set-up: `Exec_StartCinematicCamera` (`CineCAM_RTC_BuckFG_Shelter`, context 1: the TV's view in mode 7) at its first cue; at play `Exec_OBJ_MultipleCustomBitsSet`, `Exec_DisplayRebirthMessage`, `Exec_Teleporter`, `Exec_StopCinematicCamera` and `Exec_StartPlayerAction` (the get-up); the player stands at `Player_Start_Shelter` beside the bed meanwhile. Its camera holding the TV's view at the actor's spawn, the actor's first puppet is the third person's in no view (player.md, The swap), so no survivor stands beside the one in the bed; the first person's takes the view with the camera's release, 183 frames after the spawn [V, `wake_resume`].
- **Quitting** (the pause menu's Quit, the front end's return `0x1E`, campaign.md 2) writes nothing: the files are those of the last bed or death [V, `wake_resume`: the three files byte-identical after a quit].
- **`Exec_ReloadWorldBeforeDying`** (`0x10021DE0`): when the game flow keeps a state (`0x1019F8D0`) whose map (`0x1019F8C0`) isn't the current one (`GF+0xA8`), loads it with mode 4 (`0x101A0C00(…, 4, 1)`) [I: what the two getters return]; `Test_CanReloadWorldBeforeDying` (`0x100303B0`) tests the same. No data uses either [V data].

### Save-record dependency audit (2026-10-17)

[V] The record helpers `0x101B7550` / `0x101B73F0` search their arrays in order and
append on first write. World creation is `0x101BCB90`; reads `0x101BCC80` /
`0x101C0E70` do not create a world. The native representation now retains insertion
order for worlds and their records.

[V] CCTV hubs (`0x101C0220`), scanner pickups (`0x101C0160` / `0x101BE5D0`), hordes
(`0x101BFB90` / `0x101BE0D0`) and tutorials (`0x101C0200` / `0x101BE730`) have their
record writers and readers connected. A scanner record containing zero differs
from an absent record. The horde reader returns a boolean from the saved mask;
`0x101731A0` passes that boolean to `0x10171940`. Preserving the mask on this read
would change the original's behavior. `tools/check_save_records.py` exercises a live CCTV scan, spawner death,
ladder unfolding and nine completed M03 hordes through death, fresh-process
continue and area round trips. The spawner run also checks the captured tutorial
count and completed activator record. Multi-wave horde restore retains the DLL’s
boolean conversion (known-bugs #213).

[V] Brick Lane warehouse doors after death (2026-10-18): the shipped park hub
`EFD03D7E` completes sequencer `EFD02E06`, which releases entrance door `EFD03637`.
Opening the manhole completes `EFD042F9`, releasing exit door `EFD04305`. Both
sequences save completion without an unlock in their bypass lists. Their doors
must retain the release bits: DLL update `0x10152090` writes on a blocker-mask
change through `0x101BFB20` → `0x10156B20`, regardless of `D+0x680`. That flag only
gates open/closed position writes; streaming doors still restore locks through
`0x101BDFA0` → `0x10156330` → `0x1016D600` before forcing the leaf closed.
The host incorrectly used this flag to suppress every door write. The old CCTV
check passed because it checked the saved scan but not the door. It now checks
both the record and usable door after death, fresh-process continue and an area
round trip; a second check opens the actual manhole and verifies the exit door.
Existing saves already missing those release bits are not reconstructed by this
fix; completed sequences do not replay their execution triggers on rescan.

[V] Spawner persistence is driven by the actor's death delegate and the object's
before-destroy callback (`0x1023D7F0`, `0x1023D7B0`), not by polling for an absent
object. The callback removes its hooks, sets status 1, clears the zombie reference
and writes only when `m_Save` is enabled. Death delegates are copied and cleared
before invocation (`0x10254210`); the normal death clock and immediate-destruction
path invoke them at `0x10262D80` and `0x10095F80` respectively.

[V] C4 walls (`0x10184350`, `0x101841E0`, `0x10184240`, `0x10184500`) now perform the
interaction, inventory consumption, charge replacement, countdown, beeps, light,
explosion and collision/visual switch. Save write `0x101BFAA0` and read `0x101BDF10`
use `rabbids_save::C4Wall.explosed` (registration `0x101CA430`). A scratch-save run
planted Front Swamp wall `5F10C6E0` at frame 121 and exploded it at frame 421. A
fresh-process continue restored the destroyed visual, disabled collision and no
interaction or charge. The same sequence is automated in `tools/check_save_weapons.py`.

[V] The C4 dependency exposed a world-init ordering error. The exe resets object
modifiers (`0x632250`, AI `0x7032B0`) before resetting and initializing world
modifiers (`0x6A2870`, `0x6A3030`). It then finishes object initialization
(`0x6A2FC0`, `0x6E9680`, AI `0x702F30`, model vt+0x14). Reset and init now use those
separate phases, so the inventory exists when C4's init obtains it. The existing
five `tools/check_saves.py` checks pass with this ordering.

[V] Mounted-weapon persistence is `0x101BFC60` / `0x101BE290`, world list +0x88.
`rabbids_save::SaveMountedWeapon` (`0xDC124D2B`, registration `0x101CAA10`) contains
`aiRef` and `ammoRemaining`; no record leaves the caller's ammunition unchanged.
Application 19 reads it on opening (`0x1020B220`) and writes it on closing
(`0x1020B7A0`). The mounted application and gun are registered. `tools/check_save_weapons.py`
checks entering, firing ten rounds, reloading ninety rounds from inventory, leaving
with Q, recording 377 rounds and restoring that count on use after continue. A
mounted firing render also checks the muzzle effect, casing and HUD. Those original checks covered ammunition and feedback, not target damage. Since 2026-10-20, `tools/check_mounted_weapon.py` additionally checks initial skin placement, actual bullet damage to a zombie and a barrel, world impact positions, and repeats the ammunition persistence check ([firearms.md](../firearms.md#mounted-gun-live-fixes-2026-10-20)). Reload `0x1024A2C0` → `0x101F4350` consumes type-110 inventory stacks,
searching forward from the equipped slot. An empty matching stack stops the
search; fully consumed stacks are cleared.

[V] The mounted application's visibility helpers `0x1020B900` / `0x1020B930`
return the actor's torch halo and lens-flare references (+0xF5C / +0xF58), not its
head and body. Their producer is `rabbids::GPE_TorchLight` (`0x10180960`), update
`0x10180040` → `0x101800C0`. The gun hides these effects and changes the puppet's
viewport mask while aiming, then restores them for its reload.

### Registered save streams

[V] The engine now registers the DLL's 61 save/nested record classes and 279
fields (`rabbids/save/records_*.cpp`), including their scalar types, masks, fixed
array lengths and nested class hashes. The writer is the engine's
`reflx::IdentifiableServicesInterface`, reached through the same named interface
as DLL `0x101B7820`. `0xBB34A0` writes a kind-1 class descriptor (`0x420`, no field
mask), then fields in reverse registration order. `0xBB3790` / `0xBB1A70` frame
containers with a size and child count; `0x701550` / `0x700BF0` frame leaves.
`0xBB3070` / `0xBB31B0` write the array index, count, dimension count and dimensions.
`0x707FE0` writes UTF-16 strings with their terminator, including an empty string.

[V] Reads preserve absent fields (`0xBB14C0`). A same-sized vector reads into its
existing elements; changing its size destroys and reconstructs all elements
(`0xBB2570`). Constructors supply Item.type and PlayerZombie.backpackLevel = -1,
and the chosen spawn data's enum keys and invalid shape/voice indices
(`0x101B6760`, `0x101C4010`, `0x1026D870`). EnumRef's null key is zero
(`0x102FE250`, BSS `DAT_10397C98`). Key bindings are a fixed 165-u32 record; the
live PC options copy uses its first 132 entries.

[V] Universe defaults must precede instance overrides (`0x61FCC0`, `0x704790`).
Copying only the instance node discarded the `.rflxi` profile defaults. The
snapshot now resolves both layers and their resource keys before copying them.

Native-save compatibility: the previous host-only root descriptor identifies old
files. Those files are migrated through the registered schema, including packed
CharacterSave bytes, old inventory class names and the erroneous nested
ProfileInfo.score. New files use the traced descriptors. This migration is not
part of the retail reader.

`zd_dump --check-save-stream` checks descriptors, reverse field order, UTF-16
terminators, fixed-array prefix reads, absent fields and same-sized versus resized
vector construction. `check_saves.py` checks the live inventory, door, pickup,
loot, mission and sequencer paths as well as file checksums and fresh-process
continue. The additional world-record and weapon checks are described above.


### Save operations and achievement producers

[V] `0x101BBC70` builds the save machine. `0x101C0280` ticks it before pumping
jobs (`0x101C02E0`); a completion can append more jobs. The native file service
now performs work asynchronously and publishes its result at the frame poll
(`0xB97E70`). The PC configure job has empty start/finish bodies and an always-ready
poll. The delay job needs eight polls (`0x101C02C0`). Enumeration requires both
info and data files before offering a slot (`0x101BD410`). Missing or corrupt
global files restore defaults and queue a new global write (`0x101BD680`).

[V] `rabbids::AchievementManager` (`0x102B1770`, AIManager +0x6C) produces the
profile's `achievements` mask. The snapshot `0x101C0020` copies its +0x5C only
with an active slot-zero player and actor. Restore `0x101BE4F0` clears the mask
and replays its first twenty bits through `0x102B1610`. World init `0x102B1260`
resets the old map-specific definitions without clearing earned bits;
MapOverwriter `0x10243BC0` supplies those definitions independently of its enemy
manager flag. Kill thresholds (`0x102B13D0`), head hits and special weapon kills
(`0x1025FDE0`, `0x10255510`), action 500 (`0x100FA1C0`), item pickups
(`0x1012D4C0` → `0x102B1310`), mission objectives (`0x102E83F0`), CCTV scans
(`0x101DBA40`) and score (`0x102A81E0`) now update that mask at their original
call sites. Platform award delivery is separate (T128): the EXE's
`0x464D00` → `0x462F30` uses Steam/UbiServices; the DLL sets its saved bit
regardless of that external request's success.

[V] Mission start and completion also capture mission progression immediately
(`0x102E60A0`, `0x102E83F0`, `0x102E82C0` → `0x101BFC40`), without writing a
file. These calls are now connected instead of relying solely on area snapshots.


[V] The mounted application is updated by both the DRC manager (`0x102AD010`)
and the normal object pass (`0x702FA0`) while its camera is applied. Opening
`0x1020B220` applies that camera through `0x1001AE70` / `0x1019A7C0`; the
shipped app object `A6D0260A` shares its owner with `CAM_BaseCamera`. Its AI
header has no object-pass suppression bit (`0x6ECC80`). This accounts for the
observed twenty shots per second; the host does not invent a second fire timer.
The reload camera retains the DLL's repeated x displacement in `0x10209BD0`.

[V] Mounted target selection also reaches `rabbids::GPE_Raven` (`0x10182C70`),
now mirrored: initialization `0x10182930`, damage `0x101819C0`, death/corpse
creation `0x10181620`, six-ray falling collision `0x10181B60`, pickup
`0x10181440`, and after-physics scan/sonar placement `0x101813C0` / `0x101828A0`.
`0x7055B0` duplicates its reflected values into a freshly constructed AI model;
it does not copy the original's runtime death/sonar state. The animal pickup
check kills a shipped M02 bird, follows the copied corpse to ground contact and
picks up item 211. The rat and pigeon branches use items 212 and 213.

[V] Type-3 ladders run `m_TrigLadderUnfold` on drop completion (`0x10174E60`)
and on saved restoration (`0x10175250`). Both callbacks exclude both sliding
parts from their sight rays. Shoot-down ladders install `0x101750C0` →
`0x101751A0` on the second part's destruction delegate. `GPE_Destructible`
clears that delegate at reset (`0x10140190`) and invokes it before destruction
feedback (`0x10142580` → `0x1013FD60`). These live producers accompany the save
record; restoration does not merely change a serialized boolean.

[V] Sound-output restoration (`0x1018E2C0` → `0x1018E9A0`) selects the
`SND_Menu_Option_SoundDynamic` kit: output 0 plays item 1 (TV), output 1 plays no
snapshot, and output 2 plays item 0 (DRC) and mutes the PC output. It stops the
previous instance on a selection change. `0xC320B0` calls the four output
backends; `0x5DEA00` saves/restores their gains. The native stereo output uses
one corresponding master mute, retaining the user's volume (T276).

[V] Two save-machine quirks are preserved: `0x101BD0E0` omits the delete counter
and adds the profile-load counter twice; `0xBC3500` reports successful deletion
even if an individual removal fails. The `ProfileInfo` writer `0x101BF100`
leaves version and reserved words on its stack uninitialized; they have no
runtime reader. T276 records the native zero values instead of copying stack
contents. The STMF info version remains 2.

The save-record work covers the campaign's registered data and its live capture
and restore calls. Platform achievements still use the external-service boundary
in T128, and Uplay cloud transport is not a native platform service. No retail
claim is made that every killed zombie remains dead: only a spawner with
`m_Save` records `dontRespawn`; horde waves have their own record and the
boolean-read quirk. A retail spot check can kill one saved and one unsaved
spawner, leave the area, return and compare their respawns.


### Verification (2026-10-18)

Baseline: a separate build of `17315c4a` (contains main `ae2009f0`). Only affected
cases were run, with at most two workers and scratch save/config folders; no full
suite. The viewer, player and dump tools build. The five `check_saves.py` checks,
C4/mounted/raven checks (3), CCTV/ladder/spawner/horde record checks (4), and the
registered-stream check pass. `mounted_weapon_fire` records the mounted view.

The 14 existing headless cases reviewed have these results:

| Cases | Result / baseline cause |
|---|---|
| `death_rebirth`, `notebook_newspaper`, `game_manual_book`, `quest_items_screen`, `bed_sleep` | Identical summaries; all assertions pass. The bed-refusal fixture now permits a later death's save, checks its `newCharacter` record, and still rejects any sleep. The zombie kills the player at frame 597 after refusal at 541. |
| `inventory_lost_items` | Assertions pass; the restored bag and banner occur six frames earlier because loading waits on the traced operation machine rather than the former artificial save timer. Bag trajectory and recovered items match. |
| `ressources_save` | Assertions pass; the two continued spawners draw type-101 stacks of 3 and 6 instead of 2 and 2. Restored deal and scanned flags match; the corrected world/object init ordering changes the shared random draw sequence. |
| `kill_credit` | Assertions pass; selected zombie appearances differ after the init-order correction. Score, kill counts, weapon XP and level timing are identical. |
| `horde_m03` | All nine waves finish at the same frames and both objective sequences complete. Randomly chosen appearances, resulting hit positions and one grounded spawn height differ. Twenty formerly absent gamecode instances now run (the newly registered dependencies); the old late voice-bank load is absent. |
| `scanner_hack` | Scan/door output identical. Loader diagnostics include 17 newly registered instances and omit the old late voice-bank load. |
| `player_footsteps` | Movement rows and player footstep timing/materials match. Initial TV sound snapshot is now applied (`0x1018E9A0`); gain/random sound variants and zombie incidental sounds differ with that snapshot and corrected initialization. Twenty additional gamecode instances run. |
| `sound_music_death_rebirth` | Music transitions retain their event frames. The initial TV snapshot shifts instance IDs and gains; world init changes tutorial order and the next randomized voice choice. Rebirth loading ends six frames earlier, shifting subsequent idle/footstep/breath samples and tutorial timing. The saved template's `newCharacter` is now cleared through the normal start path. |
| `video_front_end_options`, `video_front_end_remap` | Menu events identical; start-screen readiness moves from frame 6 to 24 because the registered save operation and job polls now run. |

Headless tools wait for a dispatched file worker before advancing the next
simulated frame. This prevents scheduler timing from swallowing fixed-frame test
inputs; it does not bypass gamecode job transitions or delay polls. The live
viewer retains asynchronous polling. These platform/test scheduling adaptations
are covered by T276. Baselines should be refreshed for the nine differing cases
above; this audit does not claim that unrelated cases were run.

### Save slot isolation audit

- **Outgame kit handoff [V].** The quit state's `0x1019F710` passes an empty
  kit list to `0x101B24A0` before requesting the outgame world.
  `0x101B2040` hands the state and kit keys to the loader. The port now
  makes that empty request and passes it to the existing host kit replacement
  callback, including when the request contains only the outgame key.
  A focused loader probe failed before the correction at the empty-kit
  outgame commit and passed afterward, including the next kit request.
- **Shortcut state [V].** `0x101BB750` copies the default profile on New
  Game. Both `0x101BE4F0` and `0x101BE6B0` restore discovered shortcuts
  through `0x101B3430`, which returns without changing the manager when the
  saved list is empty. The retail session lifetime must be settled before
  changing that restore rule.
- **Remaining reproduction.** Switch from an advanced Normal slot to a fresh
  Survival slot in one process and compare its manhole and shelter flags
  against a fresh process. Compare survivor cycling separately on a Normal
  slot with prior deaths. The kit handoff correction alone does not establish
  that any of those reports is resolved.

**Live slot-switch probe (2026-11-04).** With scratch saves and configuration,
the offscreen live app started a Normal session in `M02_SupermarketSASS`, used
the manhole's mashing app, and showed **TAKE SHORTCUT**. Pause → Quit loaded
`_kit_outgame.wog`. The Campaign picker then selected empty Survival and
committed `M00_Nightmare.wog` in the same process. LLDB observed the same
`GameManager` at the pre-unlock and outgame world inits. Shortcut 2 was false
before the unlock and true at outgame init. This proves the live unlock
survives the host's return to the menu. It does not prove it survives into
play in the new profile. The run reached Survival's intro. A separate run
that pressed Escape to skip it stopped in `ViewportManager::frameEnd` on
`v.camera->viewObject()` after the video closed. Shelter and survivor state
were not observed across the full switch.

**Save trace follow-up [V].** The profile-read callback `0x101BDCF0` reads the
selected payload into the active profile through `0x101B7D30`. The load
operation's exit `0x101BF9E0` frees its temporary entries through
`0x101BB5A0` and clears its request counter. Survival selection
(`0x101BE8F0`) sets the mode byte on the newly copied profile. The save's
survivor usage writer `0x101BFD30 → 0x102DC8F0` rebuilds the array from the
live name database, and the next pick `0x102D8FB0` uses those live flags.
The trace has not located a retail clear of those flags at the slot boundary.

One independent mismatch surfaced in New Game: `0x101BB750` calls
`0x101BDDF0` after copying the default profile. It sets count and capacity
to 99 for torch types `0x1F6` and `0x1F7`. The port's New Game currently
copies the profile without that call. The corrupt-save fallback and rebirth
already call the helper. This remains separate from slot isolation.
