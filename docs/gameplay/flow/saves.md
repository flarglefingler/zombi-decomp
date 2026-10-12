# The game flow: checkpoints and saves

Part 4 of [../flow.md](../flow.md) (conventions there). When the game saves, what a save holds, the files on PC, and loading back. The inventory's own content (what each slot means, the counts) is [../firearms.md](../firearms.md) 2.3 and the inventory package's; here only how the save stores it.

## 1. When the game saves [V]

Two things happen at different moments: the **snapshot** (`0x101C0020`) copies the live game into the save manager's current profile in memory; a **save request** makes the save manager write files.

**Snapshots** (`0x101C0020`: the player's state `0x101BFD50`, the game manager's part into `SM+0xD50` `0x101B34A0`, the missions into `SM+0xD60` `0x102E7850`, a manager's into `SM+0xD90` `0x102C5C90`, `SM+0xE64`): at every area change (`SynchroLoading` `0x101B46E0`, unless a life has ended; the GamePad map's shortcut travel, `rabbids::APPMacroMap` `0x10217C30`), at the bed, at death (`0x101A03E0`), after the credits (`0x1019E560`) and in `Exec_SaveAndGoToMainMenu`. Besides, objects write their own record into the current map's record as they change (3): a sequencer when a sequence with `m_Save` completes, a door when it opens or closes (`0x101BFB20`), a pickup when taken…

**Save requests** (the counters `SM+0xEB8`…`+0xED4`, each served by a state of the save manager's machine, 2): the profile is written (`0x101BE7D0`, `SM+0xEC8` += 1, only while saving is enabled, `SM+0xAF4`) by:

- **the beds** (`rabbids::InteractiveBed`, 4: `WP_LD_Trigg_REST` in `SafeHouse_Common` and the three shelters `MBukPaBFGa_TopoSASshelter_LD`, `MBukPaBH_TopoSASshelter_LD`, `MBrkLnGS_TopoSASshelter_LD`). The bed (registration `0x1017CCB0`, 0x340 bytes: `m_interactiveCallback` `+0x30`, `m_TriggerTest` `+0x2A0` (`Test_PivotInBV` inverted, `m_KeyType` 1, `m_LifeType` 2: no living enemy in its zone [I: the fields' meaning]), `m_ResumeWogByMission` `+0x320`, `m_CineToActivate` `+0x330`) offers "rest"; the player's sleep behaviour (`0x101030C0`) runs its animation, then (`0x100F5150`) **refills the health and the torch** (`0x1001E290`: the maximum health, the battery `PA+0xEC0` = 99, the torch item's count 99), takes the snapshot, stores the bed's picked resume state with the current map (`0x101BFC20` → `SM+0xB80`, the player state's `loadedWog` / `loadedMapId` [I: the names by position]) and requests the save; it waits for the save and the bed's cinematic before handing back;
- **death** (`0x101A03E0`, when the rebirth rule has bit 2: the campaign's 0x6F has it): the zombie record, the rebirth state and the rebirth's resume state, then the request (death.md 2);
- **`Exec_SaveAndGoToMainMenu`** (`0x10022080`: the campaign's two final cinematics).

**Area changes and checkpoints don't write**: an airlock, a lift or a shortcut only snapshots; `rabbids::CheckPoint` only records itself (streaming.md 5). So quitting without sleeping loses everything since the last bed or death [V by the callers; retail check plan.md 3]. The front end's request `0x101BE7F0` (`SM+0xED0`) comes from `0x101A0760` in multiplayer only. While a save runs, the HUD shows the saving text (the game flow's update `0x101A0D00`, text 7 lines `0x32` / `0x33`, at least `m_MinimumSavingDisplayDuration` 1.5 s) and `0x101BD0E0` reports busy (the loading state waits for it).

## 2. The save manager (`SM`, `U+0xA4`) [V]

`rabbids::SaveManager` (hash `0x81459685`; its fields, registration `0x101C2460`: `m_GlobalSave`, `m_VersusSave`, `m_DefaultProfile` `+0x340`, `m_DefaultAsymmetricProfile` `+0x6B8`, `m_RebirthState` `+0xA30`, `m_HasProfile` `+0xAF4` (saving enabled), `m_CurrentProfile` `+0xAF8`). Init `0x101BCE60`: the file names (`ZombiU_global`, `ZombiU_versus`, `ZombiU_info_0` / `_1`, `ZombiU_data_0` / `_1`: two slots, `slot0` / `slot1` in `0x101BB890`), then its state machine (`SM+0xE88`, built by `0x101BBC70`; updated by `0x101C0280` with `TIME_GetDT`). Its idle state 9, on event 2, goes to the first operation with a pending counter, in this order:

| Counter | State | Enter / exit | Operation |
|---|---|---|---|
| `+0xEB8` | `0x11` | `0x101BF480` / – | [I] |
| `+0xEBC` | `0xA` | `0x101BED50` / `0x101BF900` | the global file: `rabbids_save::Global` serialised (`0x101B76C0`), the slots refreshed |
| `+0xEC0` | `0xB` | `0x101BEA60` / `0x101BF890` | [I] |
| `+0xEC4` | `0xC` | `0x101BEAE0` / `0x101BF8D0` | a slot's files [I] |
| `+0xEC8` | `0xD` | `0x101BF100` / `0x101BFA10` | **the profile**: `rabbids_save::Profile` serialised (`0x101B7820` into `SM+0xEF8`) and its summary `rabbids_save::ProfileInfo` (`0x101B7980` into `SM+0xEE8`: `gameover`, `easyMode`, `survivorMode`, play time, score, the date, deaths, a bit mask of a profile list's set entries (`SM+0xCCC`) [I: which], the visited level parts), written as `ZombiU_data_N` and `ZombiU_info_N` |
| `+0xECC` | `0xE` | `0x101BF010` / `0x101BF9E0` | a slot's data file [I: loading it] |
| `+0xED0` | `0xF` | `0x101BF5B0` / `0x101BF900` | `rabbids_save::Versus` (`0x101B7AE0`) |
| `+0xED4` | `0x10` | `0x101BF500` / `0x101BFA60` | a slot's data file [I] |

The front-end slot list calls `0x101BCD90` for each `ProfileInfo`; the host's
`SaveManager::slotInfo` reads `ZombiU_info_N` through the save interface and
reflected reader. A missing or invalid STMF record is an empty slot
(`0x101BD250`). This is separate from restoring `ZombiU_data_N`.

Each operation queues jobs (`SM+0xF0C`, objects with vtables `0x10337690`, `0x103376C0`, `0x103376D0`, `0x10337710`: wait, write, read [I]) that call `savegame::SaveInterface` (DLL global `0x1039A114`: vt+`0x34` an operation on a named file, vt+`0x44` the read buffer, vt+`0x48` its release, vt+`0x4C` the list of saves, vt+`0x50` busy).

## 3. What a save holds [V]

The serialised classes (the engine's reflection writer, `reflx::IdentifiableServicesInterface` vt+`0x2C(object, stream, classHash, 1, 0xFF)`), field names from their registrations:

- **`rabbids_save::Profile`** (`0x53E993C4`, 0x378 bytes, registration `0x101C7030`): `version`, `gameover` (`+4`), `easyMode` (`+5`), `survivorMode` (`+6`), `allowFriendZombies` (`+7`), `player` (`+8`), `worlds` (`+0x248`), `shortcuts` (`+0x258`), `missionProgression` (`+0x268`), `playerManager` (`+0x278`), `tutorials` (`+0x288`), `ressourceDistribution` (`+0x298`), `HUBStatus` (`+0x2AC`), `gamemanual` (`+0x2BC`), `notebook` (`+0x30C`), `achievements`, `reserved1/2`. The current profile is `SM+0xAF8`, so `SM+0xAFC` / `+0xAFD` / `+0xAFE` are `gameover` / `easyMode` / `survivorMode` ([../zombies.md](../zombies.md) 3.1 reads the last two as the difficulty: they're the profile's).
- **`player`** (`rabbids_save::Player`): `state` (`rabbids_save::PlayerState`: `newCharacter`, `character` (`rabbids_save::PlayerDna`: `profileName`, `idInfos` (`rabbids::CharacterIdInfos`: first and last name, job, age, woman), `m_SpawnData` (the body: family, template, head, skin set and colour, upper and lower body materials and colours, shape)), `loadedMapId`, `loadedWog`, `health`, `kills`, `playTime`, `inventoryLayout` (`rabbids_save::InventoryLayout`: `nb_slot` 10, `nb_holster` 6, `items` [{`type`, `count`, `countMax`}], `hotkeyAssignments`), `inventoryState` (`currentItem`), `score`); `stats` (`deaths`, `combinedPlayTime`, `highScore`); `questItemsState` (`missionItems`, `lostItems` (`rabbids_save::QuestItemLost`: `world`, `position`), `backPackItem`, `items`); `weaponProgression` (per weapon `weaponType`, `known`, `perks`); `lastZombie` (`rabbids_save::PlayerZombie`, death.md 4); `zombifiedMapId`, `zombifiedWog`; `macromapState` (the map's visible parts, shelters, sewers, links, names, pins, the levels, the current shelter and level); `DRC_Level`.
- **`worlds`**: one `rabbids_save::World` **per map id** (`0x101BCB90`: the current map is `GF+0xA8`; records of `0xD8` bytes at `SM+0xD44`), each a list per class of records keyed by the object's key (`0x101B7600`: the object's vt+`0x60`, a record made on first use): `lootInventories` (`rabbids_save::LootInventory`), `sequencerLDComplete` (`rabbids_save::SequencerLD`: `complete`, `details`; scripts.md 3), `doors` (`rabbids_save::Door`: its state, `unlockedBlockers`), `spawnerTemplates` (`dontRespawn`), `activatorEvents`, `pickableObjects` (`taken`), `ladders` (`unfold`), `C4Walls` (`explosed`), `mountedWeapons` (`ammoRemaining`), `hordes`, `scannerPickables`, `dialogsByMission` (`index`), and the CCTV hubs (`rabbids_save::HUB_CCTV` `scanned`); each record names its object (`rabbids_save::AIModelRef` `ownerKey`).
- **`missionProgression`**: per mission {`missionId`, `active`, `validated`, `objectives` [{`objectiveId`, `active`, `validated`}]}.
- the rest: `shortcuts` (`unlockedShortcuts`), `playerManager` (`characters`), `tutorials`, `ressourceDistribution` (`deeLettersUnlocked`…), `HUBStatus` (`scannedHub`), `gamemanual`, `notebook` (the pages found).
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
| Files and operation counters | `0xBC3470`/`0xBC3420`, `0x101BBC70`, `0x101C0280` | The three named files, their STMF versions and checksums round-trip; a corrupted checksum is rejected |

The Mac save directory is `~/Library/Application Support/zdecomp/saves` (or `ZD_SAVE_DIR` for an isolated run). The header matches the exe's 16-byte envelope. **The payload's node stream remains [I]**: its exact PC reflection-writer framing needs a retail `ZombiU_data_0` header and payload sample (plan.md retail check 7); the current writer uses the engine's reflection-node encoding. The host serves file jobs synchronously while the manager presents the exe's counter/state transitions for a frame. See deviations T86.

Applying the shipped `m_DefaultProfile` on a direct start also changes earlier tool captures: its torch slot is type 503 (on) with battery count 0, so the beam switches off during the flow's startup frames unless M01's script refills it. A direct subway scope test without a battery fixture is therefore darker than the old tool stand-in, which started with a full torch. The scope reticle, chevron, vignette and HUD gauge are unaffected.
Torch-specific and scope render regression cases use the tools-only `--torch-full` / `--play-torch-full` fixture after the flow reaches play. This restores their intended lit, full-battery starting condition without changing the new-game profile. The tools' `--profile rebirth|new` chooses the SaveManager's template before loading-end restore, so the override's inventory and torch survive it.

## 4. The files on PC [V code; I where marked]

- **Where**: the exe's `0xBC32F0` builds `<Saved Games>\Ubisoft\<name>\Player_<n>\` with `SHGetKnownFolderPath` (the known folder `DAT_00D21394` [I: FOLDERID_SavedGames]) and creates it; `<name>` is the save implementation's `+0x18` [I: the game's name, "ZOMBI"], `<n>` the user index. The fallback without `SHGetKnownFolderPath` (`SHGetFolderPathA(CSIDL_PERSONAL)` + `\Saved Games\…`) never formats its path: the test after the call reads the failed earlier result (an XP-only path; a platform-layer bug, not carried over, [../../fidelity.md](../../fidelity.md)). The exe also imports `UPLAY_SAVE_*` (`uplay_r1_loader.dll`) [I: which build uses them].
- **The file**: a 16-byte header (`0xBC3470`) then the payload: `u32 'STMF'` (`0x464D5453`), `u32` the sum of the payload's 32-bit words (`0xBC3420`), `u32` the version (by the name: `global` → the resource type `0x9E`'s version, 8; `info` → `0x9F`'s, 2; `data` → `0xA0`'s, 2; `0xBC3570`), `u32` the payload's size. The payload is the reflection writer's stream of the class [I: the stream's format: the reflection's node tree as in [../../formats/reflection.md](../../formats/reflection.md) and the triggers' buffers, without a `KUHC` header; no `KUHC` magic exists in the exe].
- The save jobs (`savegame::SM_Saving`, `SM_Loading`, `SM_LoadingInPlace`, `SM_SelectingDevice`, `SM_Enumerating`, `SM_Deleting`, `SM_CommittingWork`: `0xBC25C0` and its siblings; `0xB98690` an in-place load, `0xB98740` a save) run on the exe's side.

## 5. Loading back [V; I where marked]

- **Continue** (the main menu, [campaign.md](campaign.md) 2): the slot's profile read; the state to load is the menu's `+0xA8`, the profile's resume state (the bed's or the rebirth's, `loadedWog`) [I: where the menu reads it isn't traced], with mode 1, or 2 when the survivor is a new one (`SM+0xB00`, the player state's first byte, `newCharacter` [I]); the loading screen plays `m_LoadingCine`.
- **After the load** (state `0xF`): `0x101BE4F0` restores the session from the profile (`0x101BE380`, the game manager's part `0x101B3430` from `SM+0xD50`, `0x102B1610`), then the set-up and the start place the player at the state's player start. The objects read their own records as they initialise: the sequencers' (`0x10248F40` → `0x101BE640` → `0x10248CA0`: the done sequences marked done and their bypass lists replayed, scripts.md 3), the doors' `m_InitialState`, the spawners' `dontRespawn` and the pickups' `taken` (the mirrored record paths and remaining callback timing are in the table above and T86).
- `Test_PlayerResumeSavedGame` (`GF+0xDC` is 1) starts the resume cinematics: the shelters' (`CineEVT_RTC_BckLaneGS_Shelter`, `…_BuckBkHUB_Shelter`, `…_BuckFG_Shelter`) and the Safe House's (`CineEVT_RTC_Rebirth_Load`, in `REBIRTH_Cine.wor`): the survivor waking in the bed he slept in.
- **`Exec_ReloadWorldBeforeDying`** (`0x10021DE0`): when the game flow keeps a state (`0x1019F8D0`) whose map (`0x1019F8C0`) isn't the current one (`GF+0xA8`), loads it with mode 4 (`0x101A0C00(…, 4, 1)`) [I: what the two getters return]; `Test_CanReloadWorldBeforeDying` (`0x100303B0`) tests the same. No data uses either [V data].
