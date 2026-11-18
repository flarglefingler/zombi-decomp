# The Prepper pad's upgrades

Every upgrade of the Prepper pad (the GamePad / DRC: the scanner, the minimap and its sonar, the notebook, the workbench) and the other gear the pad carries, enumerated from the DLL and the data, with how each is obtained, what it persists, what reads it and what we have checked. Conventions as [flow.md](flow.md): `0x10…` the DLL (`Rabbids.win32.f.dll`), `0x4…`–`0x7…` the exe, [V] read in the DLL or the data, [I] inferred (listed in [../deviations.md](../deviations.md)); `GP+0x…` the game player (`rabbids::PlayerManager`'s player 0). The systems themselves: the scanner [scanner.md](scanner.md), the minimap [minimap.md](minimap.md), the inventory and the GamePad's framework [inventory.md](inventory.md), the quest items [quest_items.md](quest_items.md), the workbench [workbench.md](workbench.md), the notebook [notebook.md](notebook.md), the doors [../gpe/doors.md](../gpe/doors.md).

How this was enumerated: the DLL's strings and reflection (every `Test_` / `Exec_` method and every field with "upgrade", "hack", "decipher", "jammer", "sonar", "scanner", "lockpick" in its name, 2026-11-10), every reader of the pad level (the getter `0x1019A070` has eight callers and a scan of the whole `.text` for the field's displacement `+0x45C` finds the rest: all on the game player), every pickup record of the data (246 `rabbids::PickableObject`s by their item type), every `ExecDRCUpgrade` / `Exec_InventoryAddItem` / `Exec_AddItem` in the level scripts (`tools/level_scripts.py`), and the 719 scanner pickables. Each family that turned up is a row below.

## 1. The one track: the pad's level (0 to 5) [V]

The pad's upgrades are one number, `GP+0x45C` (read by `0x1019A070`). The DLL names the steps itself, in the developer cheat menu (`0x10124BE0`, strings at `0x1032C7xx`; the menu's setting `m_CheatMode_DRCUpgradeLevel` only shows the level and refreshes the applications, `0x10124250` → `0x1019A390`, it overrides nothing):

| Level | The DLL's name | What it adds (the readers, below) |
|---|---|---|
| 0 | "NO DRC" | no GamePad application at all: no backpack, no map, no scanner (`0x102AA510`) |
| 1 | "basic Sonar (NO Scanner)" | the backpack, the minimap with the manual sonar |
| 2 | "add basic Scanner" | the scanner (20 m): detects everything, analyses the CCTV hubs, the blockers (locked doors) and the Prepper's hack doors |
| 3 | "add auto Sonar + improved Scanner" | the automatic sonar; the scanner analyses the pickups, the containers and the zombies (25 m) |
| 4 | "add decipher black light" | the scanner analyses the messages (Tower's code decals); Dee's letters in the notebook turn into their black-light pages |
| 5 | "add door hacking + high rande scanner" | the door hacking device (key-card readers and card locks open to a 5 s scan), range 30 m |

### 1.1 How it is obtained [V]

The level is only raised from these places; every other write is the save's restore:

| From | By | Object / script and where | DLL | Status |
|---|---|---|---|---|
| 0 → 2 | Item 521 (`0x209`) picked up: the level is **set** to 2 | `PFB_Pick_Quest_THE_DRC` (key `DAD01CA1`) in `MSafeHouseRo_M01a_ActivateLights_LD`, the Safe House workbench's pad at the start of M01 (kit prefab `GPE_DRCPickable`) | `0x10249EC0` (the inventory's add) → `0x1019A820(2)`; the quest items' add ignores `0x209` (`0x10210870`) | implemented, checked (`front_opening_generator`: the probe picks the pad, level 2) |
| (any) → 2 | `ExecDRCUpgrade` `m_level` 2 in `LD_MissionObj_SEQ_M01` sequences 4 and 5 (the objective validated, the pad held) | the Safe House's mission sequencer | `0x1001B190` → `0x1001E300` → `0x1019A820` (sets, not adds) | implemented, checked (it is why a level of 1 given in the Safe House is 2 a second later: `pad_upgrades` notes it) |
| n → n + 1 | Item 520 (`0x208`) picked up: **+1**, clamped to 0..5 | `PFB_Pick_Quest_DRC_UpgradeAutoSonar` (`E6D06A0E`, `MBukPaBH_GEN`): M06's lab drawer, after the book; `PFB_Pick_Quest_DRC_UpgradeHackDoor` (`AFD0A53C`, `MBrkLnGS_M11_BringFuel`): M11's Gas Station; the kit prefab `PFB_Pick_Quest_DRC_Upgrade` (`36000457`) is placed nowhere | `0x10249EC0` → `0x1019A280(1)` | AutoSonar: implemented, checked (`bunker_progression`: 2 → 3). HackDoor: implemented, **checked now** (`pad_upgrades`: 4 → 5, objective 4 and the scan tutorial) |
| below 4 → 4 | A scanner pickable of type `0x4D` analysed: Dee's cypher (`Dee_Cypher`, key `1100011A`, M10's Tower; `SEQ_ScanCypher` / `SEQ_ScanCode` wait on it with `Test_BlueLight_MsgLD_IsAnalyzed`, `0x10030310`) | the scan's result | `0x101DFB80` case `0x4D` → `0x1019A820(4)` | implemented, checked (`tower_decipher`: 3 → 4; `tower_bunker_code`) |
| (any) → 6 | `ExecDRCUpgrade` 6 in `SEQ_LD_GameHack` (`MBukPaBF_Topo_GEN`, with a lockpick, a shotgun and 200 shotgun shells) | a debug sequence nothing activates | `0x1001E300` | present, inert: the Front Gates states load it and never run it (level stays 0); a 6 would read as 5 everywhere (`4 < level`) |
| (saved) | The save's restore | `DRC_Level` of the profile's player record | `0x101BE380` → `0x1019A420` (a raw write: the applications aren't told; the scanner reads the level every frame it is asked, the minimap at its next refresh) | implemented, checked (`pad_upgrades`, `death_*`) |

The order the retail flow gives them is 2 (M01), 3 (M06), 4 (M10), 5 (M11). A level of 1 is never reached by retail's data (the pad item sets 2); it is reachable with the test switches only. The cypher sets 4 only from below 4: scanned after the M11 pickup it does nothing; the M11 pickup after a skipped cypher would make 4, and the device would then wait for the cypher (the cypher is on M10's mandatory route, so the data cannot produce it).

### 1.2 What persists [V]

- **`GP+0x45C`** is written to the profile as `DRC_Level` (`0x101BFD50` → `0x1019A920`, the player record's field at `+0x23C`, type 5; `Rabbids/Save/Records/RecordsProfile.cpp`, `RecordsWorld.cpp`) and restored at the continue and after a rebirth by `0x101BE380` → `0x1019A420`.
- **The quest items' pad**: item 520 is held as a quest item whose count **is the level** (`0x1019A820` → `APPQuestItems::countSet` `0x10211820` → `0x10210870`; a count of 0 removes it). The screen shows `min(level − 1, 4)` for it (`0x10210D90`, `0x10211890`). The `rabbids_save::QuestItemsState.items` holds `{520, level}`; the restore (`0x102111E0`) puts it back, and `Test_IsItemInInventory(520)` (the M01 scripts) reads it. A saved level and a saved count that disagree are possible only in edited saves.
- Nothing else of the pad's level is stored: the scanner's flags, the minimap's sonar values and the notebook's page names are recomputed from it (`0x101DCFF0`, `0x101EDA10`, `0x1021A5C0`).

`pad_upgrades` sleeps each level 1 to 5 into the Safe House's bed, reads `DRC_Level` and the quest items' pad count from the save, continues it in a fresh process and checks the level and the scanner.

### 1.3 What reads the level (the gate checks) [V]

| Reader | DLL | What it does | Status |
|---|---|---|---|
| The applications' use | `0x102AA510` (`DRCManager::appsUsable`) | level 0: none of the applications can be opened, including the backpack (Tab) and the map | checked (`pad_upgrades` gates, level 0: no scanner; `ui_*` backpack cases) |
| The scanner's levels | `0x101DCFF0` (`APPAim::levelsUpdate`) | above 1: enabled, detection of CCTV, blockers, pickups, zombies, messages, analysis of CCTV hubs and blockers; above 2: analysis of pickups and zombies (`+0x191`, `+0x195`) and the range 25 m; above 3: analysis of messages (`+0x193`); above 4: the door hacking device (`+0x196`) and 30 m (`+0x39C`, `+0x178`) | checked: 2 `scanner_hack`, `scanner_*`; 3 `scanner_virucide`, `scanner_container_hud`; 4 `tower_bunker_code`; 5 `pad_upgrades` |
| Which type each flag decides | `0x101D8A10` (`analysable`) | blockers (`0x101DA430`: types 0xE, 0x10, 0x12, 0x14, 0x16, 0x18, 0x1A, 0x35–0x37, 0x52, 0x53): `+0x18F`; a zombie `+0x195`; types 0xB, 0x4D, 0x4E `+0x192`; 0xC, 0xD `+0x18D`; 0x4B `+0x193`; 0x56 always, 0x57 never; the rest `+0x191` | mirrored |
| The door hacking device | `0x101DB2D0`, `0x101DAFF0`, `0x101D82E0`, result `0x101DFB80` (case `m_type` rewritten to 0x1A, then `0x10155F40`) | with `+0x196`, a pickable of type `0x12` (card lock) or `0x16` (key card) scans for `m_DoorHacking_Duration` (5 s) and its door's locks go off | checked now: the Gas Station's `GPE_Door_MetalGridCardLock` (`pad_upgrades`: 299 frames, lock off, objective 5; level 4 keeps it locked) |
| The minimap's level | `0x101EDA10` (`MiniMap::levelRead`, also each `0x1019A390`) | below 3 the manual sonar's radius, duration and reload (`m_ManualSonar*`), from 3 the automatic's (`m_AutomaticSonar*`, `+0x15C`); black with level 0 or a naked inventory (`0x102ABDB0`) | checked: 2 `minimap_sonar`, 3 `minimap_markers`; level 0 `pad_upgrades` |
| The quest items' pad icon / count | `0x10210D90`, `0x10211890` | `min(level − 1, 4)` shown for item 520 | checked (`quest_items_screen`) |
| The notebook's Dee pages | `0x1021A5C0` (`APPNotebook`'s activation) | a Dee letter's page is `dee_<n>` below 4, `dee_<n>b` from 4 (each with `dee_<n>illu`) | checked now (`pad_upgrades` decipher) |
| The debug HUD | `0x10124BE0`, `0x101250B0` | the cheat menu's names and its cycle | not mirrored (a developer menu; the roadmap's developer cheats) |

`m_BlueLight_DecipherDuration` (APPAim `+0x170`) is reflected and defaulted but no code reads it (a scan of `+0x170` in `0x101D…`–`0x101E0…`): the decipher has no timer of its own; the black light is the scanner's look (`ScannerBlueLight`, [scanner.md](scanner.md) 3) and a scan's usual duration.

## 2. The other upgrade families [V]

Everything else called an upgrade in the game, with the same columns.

| Family | Obtained by | Persists in the save | What it unlocks | Gate checks | Status |
|---|---|---|---|---|---|
| **Weapon perks** (fire power 451 / `0x1C3`, firing speed 452, clip capacity 455, precision 456 / `0x1C8`; scope 453 and silencer 454 are items and perks no workbench offers) | `PFB_WeaponUpgradePerk_*` pickups: 10 / 11 / 9 / 11 placed records; the scope and silencer kits exist only as kit prefabs (never placed); the Safe House's super zombie carries a 456 | the kit in the quest items (the 15 regular slots); the fitted perk in the player's `weaponProgression` (`perks` of the weapon type, `0x10199E40`) | the Safe House's and the shelters' workbench (`GPE_Workbench`, the pad's "My Workbench" application 26) fits one kit to a held weapon type for good: damage 77 → 88, rate, capacity, spread | `0x10054CB0` (perk test, known bug 212), `0x10059B80` (the instance's init), `0x101F7B80`, `0x101FF700` | implemented, checked ([workbench.md](workbench.md); `workbench_upgrade`, `weapon_level`) |
| **Backpack sizes** (`0x214` / 532 little, `0x215` / 533 medium, `0x216` / 534 big) | `PFB_Pick_BackPack_Civil` (Palace), `PFB_Pick_BackPack_Military` (M14's church shelter, the Gas Station's topo); the little one is the rebirth loadout's | the quest items' backpack entry (`QuestItemsState.items`) | 14 / more inventory slots (`0x10210B00`, `0x10211BA0`) | `APPQuestItems::add` (a bigger one only), no level gate | implemented, checked (`inventory_backpack_*`, `backpack_capture`; known bug 196) |
| **Auto-injector** (item 507 / `0x1FB`, "Virucide Shot") | `PFB_Pick_Quest_AutoInjector` (`E6D05A0D`, M06's drawer, count 0 = empty), `RTS_Pick_AutoInjector_Generic` (the resources table's generic pickup) | the quest items; the dose count | zombie carriers show green in the scanner (virucide, [scanner.md](scanner.md) 4.1); a dose ends a crawler's / grab's counter ([zombies.md](zombies.md) 445); `Test_IsAutoInjectorIsFull` (M06 step 10) | `0x10097840` (the roll), `0x100974D0`, `0x101D6CF0`, `0x100A1BD0` | implemented, checked (`virucide_extraction`, `scanner_virucide*`, `grab_counter`); the glow's clearing is deviation 12 / known bug 216 (retail check open) |
| **Lockpick kit** (504) and **hammer** (511), planks (519) | `GPE_LockPickKitOpen` (kit prefab `100005B7`; M04–M05's `LD_MinimapDisplay_TakeLockPick` objective), `Pick_Quest_Hammer` | the quest items | a padlock (type 3) tries the pick minigame; 504 is checked and kept (`0x1016D660`); the hammer and planks a barricade (6) | `0x1016D660`, `0x10207870`; `Test_LockPickUnlockLevel` (`0x100315C0`) is never true (known bug 220, enhancements branch: **not implemented, on purpose**) | implemented, checked (`door_minigames`, `player_barricade`) |
| **Key cards, USB key** (522, 524…) | pickups; the Safe House's card readers, M15's USB | the quest items' mission slots | card locks (8), key readers (7): "USE KEYCARD"; the device of level 5 opens the same doors without the card | `0x1016D660` | implemented, checked (`door_tries`, `subway_keycard`) |
| **Radio jammer handling** | the nurses (`m_RadarJammer_Enabled`, radius 30) are the threat; the pad's answer is the scan (`Test_JammerHasBeenScanned`, `Test_JammerDeathIsFinsihed`) and killing them | the jammer's spawner state | a jammed pad cannot raise the scanner or draw the map ([minimap.md](minimap.md), [zombie_types.md](zombie_types.md) 8, 12) | `0x1023C510`, the controller's "pad not jammed" | implemented, checked (`minimap_radio_jammer`, `zombie_type_jammer*`) |
| **Sonar** (manual / automatic) | levels 1 / 3 (above) | with the level | the minimap's dots; `Test_HasUsedSonarSinceLessThanOneSecond` (M01's radar tutorial) | `0x101ECBE0`, `0x101EC160` | implemented, checked ([minimap.md](minimap.md) 8) |
| **CCTV and Dee's letters** | the CCTV hubs scanned (level 2), `Exec_CCTV_UnlockDeeLetters` (M06's lab drawer, after the first letter of Dee); letters 608–614 found | the notebook's `m_letterDeeList` | the letters' pages (deciphered from level 4) | `0x1021A5C0` | implemented, checked (`dee_letters`, `cctv_*`, `pad_upgrades`) |
| **Scanner marks** | scanning persistent pickables | `rabbids_save::ScannerPickable` records (state, marked) | markers on the minimap, doors/containers known | `0x101DF190`, `0x101DF590` | implemented, checked (`save_records`) |

Not upgrades, though the words turned up: `ADVSONAR=`, `NBJAMMERKILLED=`, `NBWEAPONUPGRADES=` are fields of a telemetry string (`0x102E14E0`, the Rendezvous tracking interface, T128: counted, never read by the game); `WeaponHandling_Upgrade` is the five handling levels of [firearms.md](firearms.md) 6; `rabbids::WeaponPerkForUpdagrade` is the perk record of the workbench row.

### 2.1 The pad's script surface that nothing uses [V]

The DLL registers more pad methods than the data calls. The ones the data calls are all registered and checked. These six are named by no object of the data; **registered since 2026-11-11** as the DLL registers them (`0x10036F60` for the tests, `0x10027890` for the exec) and pinned through `--call` by `tools/check_pad_methods.py` (regress case `pad_methods`):

| Method | Thunk → body | What it does | Pinned |
|---|---|---|---|
| `Test_ObjectIsScannerFocused` {`m_ObjectToScan`} | `0x1002E7C0` → `0x10032B30` | the object's scanner pickable's focused flag (`+0xC2`, the scanner's current target); false without one | the Prepper door: 0 before the scanner's crosshair is on it, 1 from its focus frame, 0 after the scanner closes and with no object named |
| `Test_BlueLightEnter` / `Test_BlueLightExit` | `0x1002DF80` → `0x100302D0` / `0x1002DFB0` → `0x100302F0` | the DRC manager's events `+0x6E0` bit 22 (`0x400000`) / 23 (`0x800000`), set by the scanner's look turning on / off (`0x101D88C0`, `0x101D74B0`) and cleared at the start of the manager's next update (`0x102ACE00`: `& 0xFE3FFFFF`) | 1 in the frame the scanner's look turns on (88) and the frame after it turns off (381), else 0 |
| `Test_DRCApplicationActive` {`i_playerID`, `i_applicationType`} | `0x1002E0D0` → `0x10030770` | the manager's current application (`+0x658`) is `i_applicationType` (`0x102ABD10`); the player word is never read | 18 while the scanner is up, none before and after, 12 and 19 never |
| `Test_DRCIsPressedByPlayer` {`m_PlayerId`} | `0x1002E100` → `0x100307D0` | the slot's game player with a controller (`0x102DBCF0`'s test, record `+0x34`), then the io interface's just-released test (`vt+0xA8`) on the Xbox pad (`vt+0x20`) with mask 1 (known-bugs.md 238) | 0 with no button released, 0 for a slot not in use |
| `Exec_ActivatorEventDRCUnlockDoorPlaceholder` {`m_Source`} | `0x1001B2B0` → `0x1001EA30` (a door's activator-event scan, `0x1015FF90`, names it) | opens GamePad application 6 (`0x102AC4B0`), then writes through that null table entry (known-bugs.md 237) | the manager's current becomes 6 and nothing opens after it; the engine stops where the DLL would fault (T321) |

`--call` takes the stock's second word and an object (`W0:W1@OBJECT`, [engine](../engine.md)) for these.

## 3. Obtaining the device at M11 (the one path the other cases did not cover) [V data, DLL]

`SEQ_Mission11_13` (`AFD0991D`, `MBrkLnGS_M11_BringFuel`): step 3 "Loot ScanHack" fires when `PFB_Pick_Quest_DRC_UpgradeHackDoor` stops rendering (`Test_MultiGAORender` inverted: the pickup taken), validating objective 4 and showing tutorial 7 for 8 s (`Exec_DisplayTutorial`: the scan tutorial, "Press and hold <button> to use your scanner."); step 4 "Hack the door" waits for `Test_DoorIsUnlocked(GPE_Door_MetalGridCardLock)` and validates objective 5; step 5 hides the tutorial; step 6 "Take Fuel" (`Test_IsItemInInventory(531)`) is behind that door (the petrol at (-87.7, 154.9)). The pickup stands at (-299.7, 101.5, 0.95), 213 m west; the door at (-86.35, 152.30), its scanner point (the reader) at (-87.5, 152.3, 1.45), 1.15 m aside the door's origin.

Our run (`pad_upgrades`): level 4, objective 4 active; E on the pickup: the pad's count 5, objective 4 validated and the tutorial in the same frame, `scanner focus GPE_Door_MetalGridCardLock.obj (type 0x16)`, state 3, state 5 299 frames later (`m_DoorHacking_Duration` 5 s), the door's lock off (`door lock … active 0 on 0`) in that frame, objective 5 validated, the tutorial hidden 480 frames (8 s) after it showed. At level 4 the same scan analyses the door as a blocker and leaves it locked.

## 4. Findings of this pass

- **Was missing: a check of level 5.** The device, its 5 s scan, the M11 pickup and its objectives were mirrored but never run. `pad_upgrades` runs them (and found nothing to fix).
- **Was missing: persistence of 3, 4 and 5**, and level 0 / 1 gating (only level 2 was checked, by `death_*`). Added.
- **Was missing: the decipher's page names** at level 4 (the notebook code was there). Added.
- **Doc fix**: [zombie_types.md](zombie_types.md) called the Safe House super zombie's item 456 "the silencer perk"; 456 is the precision kit (`PFB_WeaponUpgradePerk_Prescision`), the silencer is 454.
- **Scope and silencer kits are never placed** (kit prefabs only): the game offers no way to use them either (workbench.md 5).
- **Unchanged and unmirrored by design**: the loot callbacks' "scanned" flag (`+0x230`, set by a scan of a container, `0x101DFB80` case `0xB` → `0x101D4860`, `0x1017FBF0`) only feeds the Wii U's online message store (`g_rendezvous_MessageStoreInterface`, `0x1017F5F0`, `0x1017FB30`, `0x1017FBB0`, with the minimap's trust question `0x101E8130`): no offline effect, as `MiniMapPlaces.cpp` says.
- **Noticed, not this task's**: in the regress baseline `scanner_script_scan_state` the patient (`SPW_ZombieAScanner`) walks toward an interest point (`0x11` behaviour, point (-42.36, -44.90)) and the 0.5 s analysis is lost at frame 117 (state 3 → 0), where [scanner.md](scanner.md) 8 says it was analysed on frame 127; the case no longer shows `Test_ZombieScanState` 5 completing M06's step. It looks like the interest-point work of 2026-11-10 ([zombies.md](zombies.md) 5.11); to be checked by the zombie-brain owner.

## 5. Checks

`pad_methods` (`tools/check_pad_methods.py`): the six methods of 2.1 called through `--call` in the Supermarket's scanner run; `drc_apps` (`tools/check_drc_apps.py`): the GamePad applications table ([census](../formats/census.md) 2.3).

`pad_upgrades` (`tools/check_pad_upgrades.py`, texts):

1. **gates**: the M02 Prepper door's hack at levels 0 to 5: no scanner opens below 2, the hack is armed (with the Prepper's line) and carried out from 2 on, level 5 included (the device reads only types `0x12` / `0x16`);
2. **persistence**: levels 1 to 5 slept into the bed (M09's Safe House room), the save's `DRC_Level` and `QuestItemsState` pad count equal the level, a fresh process continues with that level and its scanner;
3. **decipher**: Dee's letters are `dee_0`, `dee_1` at level 3 and `dee_0b`, `dee_1b` at 4;
4. **device**: the real Gas Station pickup, objective 4, the tutorial (shown and hidden 8 s later), the card door's 299-frame scan, its lock off, objective 5, and the level 4 control.

The steps one at a time: `front_opening_generator` (0 → 2), `bunker_progression` (2 → 3, the drawer and the injector), `tower_decipher` (3 → 4) and `tower_bunker_code`, `scanner_hack` / `door_hack_blink` (the hack door), `scanner_virucide*`, `scanner_container_hud`, `minimap_sonar`, `minimap_markers`, `quest_items_screen`, `workbench_upgrade`, `door_minigames`.

## 6. Retail checks (what the code and data cannot settle)

1. **The device at M11.** In the real game, pick up the scan-hack pad upgrade at the Gas Station, go to the grid door with the card reader, hold C on the reader: look for the scan filling in about 5 s (not 0.5 s), the door's lock going off with no card, the tutorial text and its 8 s. Compare the point you must aim at (the reader, 1.2 m to the door's side and 1.45 m up) and whether the door needs the card prompt "Keycard Required" before the hack.
2. **Level 1 and the sonar.** Whether retail ever shows level 1 (a pad with the sonar but no scanner); the data says the pad item sets 2, so it should not.
3. **Auto sonar at level 3**: compare its cadence (`m_AutomaticSonar*`) and the manual sonar's reload at levels 1 and 2 in the Gas Station (the supermarket's minimap on floor −1 starts no manual sonar here; a Safe House run does, see `minimap_sonar`).
4. **Scope / silencer kits**: none should be found anywhere in the game.
5. **Cypher before AutoSonar** (a player who skipped M06's drawer): level 2 → 4 by the cypher, then the M11 pickup makes 5: confirm the device's order is the same as the data's (the Tower's cypher is mandatory, the drawer is a mission objective, so it needs a save edit).

Nothing here is [I]; no new deviation.
