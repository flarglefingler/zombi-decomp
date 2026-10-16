# The minimap

The Prepper pad's map of the floor the player stands on: on the Wii U the GamePad's screen, on PC a picture in picture at the TV's bottom right, its own 3D view of the level's floor plans with the HUD's minimap movie over it: the player's arrow, the sonar's dots, the objectives, the dangers and the exits. Conventions as [flow.md](flow.md); the GamePad's framework (`rabbids::DRCApplication`, the DRC manager) is [inventory.md](inventory.md) 9, the views manager [../player.md](../player.md) (Camera, The views).

What's built: the level's minimap objects and the players list's lists (2), the game manager's markers and the scanner's marks on the map (5). What isn't mirrored is T220 in [../deviations.md](../deviations.md); the checks are 8.

## 1. On PC [V]

The minimap is the DRC manager's application 11 (`rabbids::MiniMap`, `DRC_AppMiniMap.obj`), the one the manager turns on when no other is current. Its object carries the minimap's camera (its second AI, a `CAM_BaseCamera` of context 2 that its on puts in the game player's camera slot 1), which the views manager gives the GamePad's views: the main view (2), the picture in picture (1) and the second (3). While the minimap shows (the game player's `+0x27`, which its update sets, `0x1019A900`, with the gauges of the HUD shown), the layout gives view 1 the rectangle (0.68, 0.68, 0.28, 0.28), mode 5: the TV shows it, its displays 0x100000 | 0x200 | 2, so only what's in the minimap's viewports draws there (the floor plans, `rabbids::NavGeometryGhost`, whose viewports leave the TV's view), with the minimap's render parameters (`MiniMap.rdp`, viewports 0xF6: the vignette `MAP_BACKGROUND.tex`), and FIRe's player 7 (`HUD_MENU_COMMANDER`, screen 1) over it: the floors' indicator (`setZMinimapEvent`), the sonar's button and gauge, the player's arrow, the exits' names (`dps_minimap_sortie1..4`).

## 2. The level's objects and the players list's lists [V]

The minimap draws from the players list's lists (`rabbids::PlayerManager`, `DAT_103952F4`, the minimap's part of it `player_manager_minimap.cpp`), which the level's objects fill:

| List | Entries | Filled by |
|---|---|---|
| `+0x1124` objectives | {object, `rabbids::MiniMap_Objective`, 0}, 0xC bytes | the objective's start (`0x101E0630`), its `ApplyOn_CB` / `ApplyOff_CB` (`0x101F01B0`, `0x101F0180` → `0x101E11E0`) |
| `+0x1134` dangers | {object, `rabbids::MiniMap_Danger`} | its start (`0x101F09F0`), `ApplyOn_CB` unless gone (`0x101F09C0`), `ApplyOff_CB` and its destructor (`0x101F0AD0`) |
| `+0x1144` area texts | {object, `rabbids::MiniMap_AreaText`} | its start (`0x101F1BD0`), `ApplyOn_CB` / `ApplyOff_CB` (`0x101F1B20`, `0x101F1AF0` → `0x101F1CD0`), its destructor |
| `+0x1154` sonar | the address of a sonar entry (`zd_SonarActor`, 3) | the entry's registration (`0x101F10D0` → `0x101F0F60`: not twice for an object) and its removal (`0x101F12C0` → `0x101F1150`) |
| `+0x1168` floors | {ghost, `m_pathFindLayer`, `m_FloorID`, hub, `rabbids::NavGeometryGhost`}, 0x14 bytes, by floor | the ghost's start (`0x102DC3B0`: not twice for a floor and hub, before the first higher floor) and its destructor (`0x102DCAD0`) |

Each add takes a reference to the object and compares the objects the references resolve to. The apply callbacks are the AI modifier's (0x14FFFF on, 0x15FFFF off: [../engine.md](../engine.md), Modifier callbacks), hooked by the classes' starts (`0x1000B280`).

**The floors.** **`rabbids::NavGeometryGhost`** (hash `0x9F7F4ACE`, `0x48` bytes, registration `0x1010C0D0` over `0x615C5E7A`, vtable `0x1032B9B8`): a floor plan's mesh, placed at its floor's height and not rendered at load (`LD_Minimap_SafehouseLevelMinus1..4`: a blue map with teal outlines, `LD_AI_MiniMap_Manager_*.mat` over `minimap02_D.tex`), with a zone that is the floor's volume. Reflected `m_pathFindLayer` (`+0x30`), `m_FloorID` (`+0x34`), `mb_Visible` (`+0x38`), `m_CCTV_Hub` (`+0x3C`). Its start (`0x1010BFF0`) puts its object in the viewports 0x300010 under the mask 0x300070 (`OBJ_SetViewportVisibility`: [../formats/visual.md](../formats/visual.md), Viewport visibility), lists its floor, and with a hub whose object has a scanner pickable, adds itself to the hub's `m_CCTVHubRelatedMiniMaps` (`0x101E0380`). Of the floors:
- **a point's floor** (`0x102DAE30`): the first entry (of a hub's, with one) whose ghost holds the point: the ghost's zone (`ZDE_OverlapBvPos`) when its object has no BV modifier (type 0x35), else its box around its position (`OBJ_BVMinGet` / `OBJ_BVMaxGet`, strictly inside). None found leaves index 0, which the callers take as the first floor;
- the lowest and highest IDs (`0x102DA990`, `0x102DA900`: 666 / −666 without one), how many IDs (`0x102DAA20`), their range (`0x102DAB00`), an ID's rank from the lowest (`0x102D9040`), the IDs each once padded with 666 to six (`0x102DABC0`), all of a hub's with one;
- **what's rendered** (`0x102DBD20`, the players list's update `0x102DD4E0` for each live slot): after the list's first second (`+0x1110`), the player's floor: when its ghost isn't the current one (`+0x1188`), it becomes current (`+0x118C` its index, `+0x1190` its ID); on another floor ID, that floor's visible ghosts rendered and kept (`0x102DC050`: the kept ones hidden first, `+0x1178`), the new ghost kept when it's hidden; on the same ID, the new ghost rendered as its `mb_Visible` says and kept. So the player's floor's plan renders, the others' don't;
- **the reveal's blink** (`m_crvMiniMapRevealBlink`, `MiniMapRevealBlink.crv`, `+0xFF8`): a floor shown with the blink (`0x102DC050(floor, 1)`, `+0x1198` 0, `+0x119C`) waits for the scanner (application 18) to be off, then renders the kept visible ghosts while the curve at its time rounds to non-zero, to the curve's end;
- **a CCTV hub's analysis** (the scanner's result for 0xD, `0x101DFB80`: with the players list, nothing before its first second, then the hub off its objectives) makes its related ghosts visible (`0x101E04B0`) and shows the current floor again with the blink, unless the analysis is the save's (`+0xE7`), the floors changed (`+0x1194`). A 0x4D's analysis raises the game player's Prepper pad level to 4.

**`rabbids::MiniMap_Danger`** (hash `0x452DC1DA`, `0x40` bytes, registration `0x101F0CA0`, vtable `0x1033C478`): a danger's circle (the gas tanks' prefabs, `GPE_GazTank_Danger.reflx`: `m_RadiusComputationType` 2, `m_CircleRadius` 3). Its reset (`0x101F0C60`) the icon's state 3 (`+0x3C`), not gone (`+0x38`); its start (`0x101F0BA0`) lists it and, with `m_RadiusComputationType` 0, takes its zone's radius when it's a sphere (`ZDE_TypeGet` 0, `ZDE_SizeGet`). A destructible (unmirrored) alerts it (`0x101F0EA0`: state 7), retires it (`0x101F0EC0`) or sets its radius from its explosion's curve (`0x101F0ED0`).

**`rabbids::MiniMap_AreaText`** (hash `0x3E429644`, `0x50` bytes, registration `0x101F1EA0`, vtable `0x1033C5C8`): an exit's name (`LD_MiniMap_AreaText_BrickLaneMarkets` and the like). Reflected `m_MacroMapLink` (`+0x30`), `m_AreaText` (`+0x34`: a name the minimap's `m_AreaTextNameToOasis` turns into a text), `m_TextAlign` (`+0x38`: 0 left, 1 right, else centre), `m_CCTV_Hub` (`+0x3C`), `m_Use_Specific_MiniMap_Floor` / `m_Specific_MiniMap_Floor_ID` (`+0x44`, `+0x48`), `mb_Visible` (`+0x4C`). Shown (`0x101F1B50`): with `mb_Visible`; else its macro map link open (the macro map's links, `+0x6B8 + 8 × link`; past 9 closed) and its hub analysed (true without either).

**`rabbids::MiniMap_Sector`** (hash `0x87DCD0FD`, `0x50` bytes, registration `0x101EFBB0`, `LD_ZDE_MiniMap_n_NavAreaID`): reflected `m_defaultVisible`, `m_graphVisual`, `m_heightOffset`, which nothing in the DLL reads.

**`rabbids::SonarActorMdl`** (hash `0x307F8C2F`, `0x58` bytes, registration `0x101F1570`, vtable `0x1033C528`): an object the sonar finds by its entry (`+0x30`): its reset (`0x101F1500`) hooks the apply callbacks and resets the entry; its init (`0x101F1470`) and `ApplyOn_CB` register it, `ApplyOff_CB` and its destructor take it out; its update (`0x101F1490`) moves the entry to its object's position, detectable. No object of the PC data carries one.

## 3. The sonar's entries [V]

`zd_SonarActor` (`0x1C` bytes, constructor `0x101F0F30`, reset `0x101F12E0`): the object (`+0`), detectable (`+4`), its position (`+8`), the sonar cycle that last found it (`+0x14`), registered (`+0x18`); its owner's byte past it (`+0x20`) lets the sonar find it without a sonar running. Its registration (`0x101F10D0`) takes a reference to its owner's object and puts its address on the players list's sonar list; its removal (`0x101F12C0`) takes it off. The zombie actor embeds one (`+0xEB8`), whose registration is the sonar's part (T220).

## 5. The game manager's markers [V]

The game manager's list (`+0x4D8`, `0x1C` bytes: the object, the kind, −1, a target, the object's and the target's floors, the grow's time; `rabbids::GameManager::zd_Marker`), which lives as long as the manager. In (`0x102889A0`: not twice for the same object's and target's references); out (`0x102893A0`: the first of the object with that target), a CCTV camera's of a hub (`0x10289280`), the gone and emptied ones (`0x10289120`).

**The scanner's mark** (`0x101DF190` → `0x101DF010`, `rabbids::ScannerPickable::mark`): the analysis of a persistent pickable (`0x101DBA40`) and a restored analysis (`0x101E1350`) mark it, the object's old marker replaced, without the grow when restored (`+0xE6`). Its kind by the pickable's type:

| Type | Kind |
|---|---|
| a door (0x1A) | 0x17, none once analysed and open or not shown |
| the door hack (0x52) | none |
| a blocker (0xE, 0x10, 0x12, 0x14, 0x16, 0x18, 0x1A, 0x35..0x37, 0x53) | 0xB (a C4 wall's, `rabbids::C4_Wall` `+0x2C4`, none) |
| a zombie (1) | 6 a previous survivor's (`+0xE7A`), 7 with nothing on it, 5 with its contents |
| a loot (0xB) | 0xE |
| a CCTV camera (0xC), hub (0xD) | 8, 0xA |
| the messages 0x4B / 0x4D, 0x4C, 0x4E | 0x12, 0x13, 0x18 |
| a container, an item | 4, 0xC |
| a destructible (0x50), others | 0x19, 0xD |

**A CCTV camera's analysis** (`0x101DFB80`): with the scanner's `m_Display_CCTV_Camera_Arrow` and its hub not analysed, a marker 9 of the camera pointing at its hub (or `m_FakeCCTVCameraHub`), with their floors; then, its hub's cameras all known, the hub's objective on the minimap (`0x101DF500`). The hub's analysis takes the cameras' markers of it out (`0x10289280`).

**Out of the list**: a door opening (`0x10155140`), a pickup used (`0x10169B50`), a zombie's puppet's end (`0x10085E60`), a container closed emptied (`0x101E0720`: its pickable retired, a zombie's marker out); the destructibles' (unmirrored).

## 8. Checks

zd_player `--minimap` prints the minimap's lists as they change (an object on or off one), the floors added and taken out, the player's floor and the ghosts rendered or hidden, the markers on and off. `tools/regress.sh` texts: `minimap_lists` (the Safe House room: the 16 objectives listed at their start and off as their objectives aren't active, the four floors from −4 to −1, the six area texts; the player's floor −1 from 0.5 s, its plan rendered; objective 1 listed again when M01 activates it).
