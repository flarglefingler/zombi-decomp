# The minimap

The Prepper pad's map of the floor the player stands on: on the Wii U the GamePad's screen, on PC a picture in picture at the TV's bottom right, its own 3D view of the level's floor plans with the HUD's minimap movie over it: the player's arrow, the sonar's dots, the objectives, the dangers and the exits. Conventions as [flow.md](flow.md); the GamePad's framework (`rabbids::DRCApplication`, the DRC manager) is [inventory.md](inventory.md) 9, the views manager [../player.md](../player.md) (Camera, The views).

What's built: the level's minimap objects and the players list's lists (2), the sonar's entries (3), the application (4), the game manager's markers, the scanner's marks on the map (5), the scripts (6) and the picture in picture on PC (7). What isn't mirrored is T220 in [../deviations.md](../deviations.md), the PiP's render T222; the checks are 8.

## 1. On PC [V]

The minimap is the DRC manager's application 11 (`rabbids::MiniMap`, `DRC_AppMiniMap.obj`), the one the manager turns on when no other is current. Its object carries the minimap's camera (its second AI, a `CAM_BaseCamera` of context 2 that its on puts in the game player's camera slot 1), which the views manager gives the GamePad's views: the main view (2), the picture in picture (1) and the second (3). While the minimap shows (the game player's `+0x27`, which its update sets, `0x1019A900`, with the gauges of the HUD shown), the layout gives view 1 the rectangle (0.68, 0.68, 0.28, 0.28), mode 5: the TV shows it, its displays 0x100000 | 0x200 | 2, so only what's in the minimap's viewports draws there (the floor plans, `rabbids::NavGeometryGhost`, whose viewports leave the TV's view), with the minimap's render parameters (`MiniMap.rdp`, viewports 0xF6: the vignette `MAP_BACKGROUND.tex`), and FIRe's player 7 (`HUD_MENU_COMMANDER`, screen 1) over it: the floors' indicator (`setZMinimapEvent`), the sonar's button and gauge, the player's arrow, the exits' names (`dps_minimap_sortie1..4`). The minimap shows once the player holds the Prepper pad (its quest item, the DRC manager's `+0x6DA`) at a level above 0 (below it, black: `dps_blackMiniMap`); below level 3 the sonar is manual, on **T** (action 0x12), from level 3 automatic.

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

**`rabbids::MiniMap_Danger`** (hash `0x452DC1DA`, `0x40` bytes, registration `0x101F0CA0`, vtable `0x1033C478`): a danger's circle (the gas tanks' prefabs, `GPE_GazTank_Danger.reflx`: `m_RadiusComputationType` 2, `m_CircleRadius` 3). Its reset (`0x101F0C60`) the icon's state 3 (`+0x3C`), not gone (`+0x38`); its start (`0x101F0BA0`) lists it and, with `m_RadiusComputationType` 0, takes its zone's radius when it's a sphere (`ZDE_TypeGet` 0, `ZDE_SizeGet`). A `rabbids::GPE_Destructible_Gen` (the barrels and tanks, [throwables.md](throwables.md) 11) applies it while hit, alerts it at each accepted hit (`0x101F0EA0`: state 7) with its radius from its damage effect's player curve (`0x101F0ED0`), and retires it once out of health (`0x101F0EC0`): `tank_leak` lists the subway's tank at its first hit and drops it at its explosion.

**`rabbids::MiniMap_AreaText`** (hash `0x3E429644`, `0x50` bytes, registration `0x101F1EA0`, vtable `0x1033C5C8`): an exit's name (`LD_MiniMap_AreaText_BrickLaneMarkets` and the like). Reflected `m_MacroMapLink` (`+0x30`), `m_AreaText` (`+0x34`: a name the minimap's `m_AreaTextNameToOasis` turns into a text), `m_TextAlign` (`+0x38`: 0 left, 1 right, else centre), `m_CCTV_Hub` (`+0x3C`), `m_Use_Specific_MiniMap_Floor` / `m_Specific_MiniMap_Floor_ID` (`+0x44`, `+0x48`), `mb_Visible` (`+0x4C`). Shown (`0x101F1B50`): with `mb_Visible`; else its macro map link open (the macro map's links, `+0x6B8 + 8 × link`; past 9 closed) and its hub analysed (true without either).

**`rabbids::MiniMap_Sector`** (hash `0x87DCD0FD`, `0x50` bytes, registration `0x101EFBB0`, `LD_ZDE_MiniMap_n_NavAreaID`): reflected `m_defaultVisible`, `m_graphVisual`, `m_heightOffset`, which nothing in the DLL reads.

**`rabbids::SonarActorMdl`** (hash `0x307F8C2F`, `0x58` bytes, registration `0x101F1570`, vtable `0x1033C528`): an object the sonar finds by its entry (`+0x30`): its reset (`0x101F1500`) hooks the apply callbacks and resets the entry; its init (`0x101F1470`) and `ApplyOn_CB` register it, `ApplyOff_CB` and its destructor take it out; its update (`0x101F1490`) moves the entry to its object's position, detectable. No object of the PC data carries one.

## 3. The sonar's entries [V]

`zd_SonarActor` (`0x1C` bytes, constructor `0x101F0F30`, reset `0x101F12E0`): the object (`+0`), detectable (`+4`), its position (`+8`), the sonar cycle that last found it (`+0x14`), registered (`+0x18`); its owner's byte past it (`+0x20`) lets the sonar find it without a sonar running. Its registration (`0x101F10D0`) takes a reference to its owner's object and puts its address on the players list's sonar list; its removal (`0x101F12C0`) takes it off. The zombie actor (`rabbids::BunnyActor`) embeds one (`+0xEB8`): registered on its object at its start (`0x1009B4D0`), kept at its object's place and detectable while it's alive with a puppet not in category 6 by its command update (`0x10094640` → `0x1009AFF0`), out when a loss kills it (`0x10097500`), at its teardown (`0x10097E10`) and its end (`0x10093C00`). Nothing sets a zombie's owner byte (`+0xED8`).

## 4. The application [V]

**`rabbids::MiniMap`** (hash `0xFC747EA2`, `0x448` bytes, registration `0x101EE9D0` over `rabbids::DRCApplication`, constructor `0x101E7130`, vtable `0x1033B920`; `rabbids/drc/minimap/`). Its tuning (`DRC_AppMiniMap.reflx` over the class's): the camera's distances (`m_cameraDistanceClose` 15, `m_cameraDistanceFar`), the zoom's and the recal's durations and curve, the floors' height deltas by kind, the icons' scales and their display mode (`m_IconDisplayMode`: 0 by height, 1 by floor index, 3 every icon), the new icon's grow (`m_crvNewIconScale`), the dots' lifetime (`m_sonarDotDisplayDuration` 0.4 s), and the two sonars (manual: radius 23, 2 s, reloaded in 1 s; automatic: radius 23, 2 s, 0.5 s).

### 4.1 Its life

- **Reset** (`0x101EE830`): the base's, then visible (`0x101E85B0(1)`). **Init** (`0x101EDDC0`): off, not ready, no touch zones, not shown, no render parameters, the trust rectangles, no sonar, not black, no floor (666, 666, −1), no exit. **Start** (`0x101EDC20`): ready; the game player's camera slot 1's camera kept, its own put there (`0x1001AE70`, `0x1019A7C0`); its object above the player by the close distance, looking along −Y.
- **Ready** (`0x101EB950`, the base's readiness first): placed (`+0x444`'s 8), its sound helper on its object (`+0x278`, its own list `+0x2BC`), the icons forgotten (`0x101E8260`), `dps_blackMiniMap` made, the exits' elements made, visible unless a cinematic hides the HUD (`0x10288C10`).
- **On / off** (`0x101EBEF0`, after the base's `0x101CF350`): on, unless shown, its two touch zones (`0x10196AF0`: (0.87, 0.8)–(1, 1) and (0.35, 0)–(0.65, 0.15)), shown (`+0xC4`) and the DRC manager's elements laid out for it (`0x102AF880`: player 2's `+0x674`, player 7's `dps_application_minimap`); the slot 1's camera kept (`+0x1E0`) and its own put there. Off, the kept camera given back, the zones freed, the popup closed. The DRC manager turns it on whenever no application is current (`0x102AD010`: on, then off by the same frame's loop since nothing is current yet, then on the next frame as the current one).
- **Visible** (`0x101E85B0`): `+0x43C`; the worlds' `MiniMap.rdp` (`WOR_MDFGetByID(0x28, 0x76)`, `+0x1DC`) applied while not visible; the level read (`0x101EDA10`); with a level above 0 and the inventory not naked, black while not visible; else black with `dps_blackMiniMap` shown. A cinematic made current hides it, its end shows it (the game manager's `0x10289660` / `0x10289730`); the script's `Exec_MiniMap_VisibilitySet` sets it.
- **The level** (`0x101EDA10`, also when the game player's pad level changes, `0x1019A390`): the game player's pad level (`+0x16C`); below 3 the manual sonar's values, else the automatic's (`+0x15C`); black without a level or with the inventory naked.

### 4.2 Its update (`0x101EDF30`)

1. **The picture in picture**: the game player's `+0x27` (`0x1019A900`, the views manager's layout on a change) while it's on, the inventory isn't naked, the Prepper pad is held (`0x102AC040`), the game flow plays (`+0x84`'s 1) without its life ended (`+0x14`), the pause (0x10), 8, FIRe's videos (`+0x2C` 0x240) or the cinematic camera (0x200). Nothing more without it.
2. The camera's banking kept (`+0x37C`); the level read; black: the PiP off again, `dps_blackMiniMap` shown, the end. Else it's hidden; the player's place in view 1 (`CAM_View3Dto2D(1)`, `+0x238`) and the render parameters looked up again.
3. While on, or the inventory shown (`0x102ABDD0`), and the pad not jammed (the manager's `+0x670`): the camera (4.3) unless the inventory's shown, the trust question (4.11); the icons' counters cleared; `+0x444`'s 0x80000 (the minimap current, `0x102ABD10(0xB)`, with no request, `0x102ABF40`) and 0x40000 (that or the inventory shown); the sonar (4.4); not jammed, the sonar's sound and, outside the pause (0x10) and 0x100, after its first 0.1 s on: the objectives (4.5), the player, the doors' list (`0x101E91D0`: the players list's `+0x1114` copied, nothing drawn), the markers (4.6), the trust question, the floors' indicator (4.8), the dangers (4.7), the exits (4.9); the marker icons past those used removed.
4. The exits' elements updated.

### 4.3 The camera (`0x101EC570`)

The zoom (`+0x444`'s 2: its time over `m_cameraZoomDuration`, then the close bit 1 toggled) between the far distance (bit 1 clear, the start) and the close one. The player's place and sight against the last frame's: a move closes the popup. Unplaced (bit 8 clear) the camera stays, moved by the touch's scroll (`+0x22C`), at the distance above the player's last height, until the player moves or turns (8 set). Placed, above the player at the distance + the zoom's part, looking down (−Z) with the player's sight as its banking; after it was left (`+0x444`'s 0x10000) blended from where it was over `m_cameraAutoRecalDuration` through `m_cameraAutoRecalCurve`. So the map turns with the player: up is ahead. Nothing in the PC DLL starts the zoom (only its end clears `+0x444`'s 2) or moves the scroll (`+0x22C`, zero from the constructor): on PC the camera stays at the far distance over the player.

### 4.4 The sonar (`0x101ECBE0`, `0x101EC160`, `0x101EC200`, `0x101ED8F0`)

- **Its radius**: `m_defaultRadius` (0) idle, `m_sonarRadius` while a sonar runs (`+0x444`'s 0x800), times its progress (its time over its duration, at most 1).
- **The entries** (the players list's sonar list): each detectable one within the radius (in the plane, from the player), while a sonar runs or by its owner's byte, shown on the floor (4.5) with its icon's frame (7 a zombie, 6 a previous survivor's zombie, 0x19 another), is found once a cycle (`+0x14` against `+0x1EC`): a new dot (`+0x2EC`, `0x20` bytes), or its dot's time back to 0 with `m_sonarDotDisplayDuration_MatchCycle`.
- **The dots** (with the pad not jammed): out after their lifetime (`0x101EB730`) or with their object; the others keep their entry's place while in the radius; drawn while the minimap is current as STR text in view 1 (`/jxcyc//F8//A%02X` with the alpha (1 − its age) × 256, then `//C000000FF/C` in the radius, `//C00888888/C` out of it: font 8's `C` centred), a scanner pickable known for good left out; counted when on the map; the closest to the camera kept (`+0x2FC`, `+0x300`). The count on the map rose (0x20) or fell (0x10).
- **The wave** (`dps_sonarWave`): hidden without a sonar; else at the player's place, scaled (the radius + 0.5) × 0.09 (or `m_DBG_SonarForceGreenCircleScale`), faded out over the last `m_sonarGreenCircleDurationFadingRatio` of the duration.
- **The cycle** (outside the pause and 0x100): the time counted; manual (`m_sonarAutoReload` clear: level below 3): `dps_button_sonar` and its gauge shown, the gauge's frame the reload's progress (1..100, truncated), just reloaded both at frame 1 and the sound 0x10; reloaded, shown, **T** (action 0x12, set 0) just pressed with the inputs allowed: used (`+0x440`, which `Test_HasUsedSonarSinceLessThanOneSecond` reads), the DRC manager's sonar tutorial hidden when shown (`+0x6CC`: 2 or 3 to 5), a sonar started, the button's frame 0x1B playing. Automatic: the button and gauge hidden, a sonar each cycle. A running sonar ends after its duration.
- **Its start** (`0x101EC160`): the sounds 5 (and 0xF for the manual) of its object's kit, the next cycle (back to 0 past 100), the sounds' count and the dots' count cleared; its end (`0x101EC200`) the sound 6.
- **Its sound** (`0x101ED8F0`): when a dot was found and fewer than 16 were played this cycle: 2 for the first with the timer run out, else by the closest dot: farther than `m_sonarSoundZombieAggressiveRadius` 1 (first) / 8, closer 3 / 7; the timer 10 s; played on its object's sound kit (`OBJ_MDFGet(object, 0x16)`, `SND_Play`).

### 4.5 The icons (`0x101EBAA0`, `0x101E9F10`, `0x101EAF60`, `0x101EB450`)

- **Shown on the floor** (`0x101EBAA0`): every one with `m_IconDisplayMode` 3. Else by its AI instances: a `MiniMap_Objective`'s own floor or its object's floor's ID against the player's (`+0x3E4`); a scanner pickable's floor (but a zombie's or a destructible's), found once from its door's or its point's place (`0x101DF420`); an area text's specific floor. Else with mode 1 its floor's index against the player's (666 none); with mode 0 its height (its sonar entry's place with one) against the player's within its kind's deltas (the zombies' for 5..7, the fake zombies' for 0x19, an objective's, the others').
- **The objectives** (`miniMapObj_%d`, `AddMiniMapObjectiveEvent`; one per listed objective, made or removed to the count): hidden while a cinematic hides the HUD; an objective with `m_icon` 1 on the floor is a circle of `m_CircleRadius` (frame 2, scaled by `m_UI_ObjectiveCircleScale`) at its centre while its edge toward the player is on the map (0.13..0.87, 0.02..0.98), else an icon at frame 1 kept within the map's ellipse; the others an icon within the ellipse, frame 8 off the floor, 1, or 4 for `m_icon` 2. Shown while its object's AI applies; a new one grows (`m_crvNewIconScale` over the list entry's time). Outside the ellipse an arrow (`miniMapObjArrow_%d`) at the icon's place turned toward it (frames 9, 5, 6).
- **The player** (`0x101EAF60`): `dps_player` at its place in view 1 within the ellipse (0.05..0.95, 0.2..0.95); outside, frame 1 and `dps_playerArrow` turned toward it.
- **The ellipse** (`0x101EB450`): the offset from the centre in view 1, its size √(1.5·dy² + 2·dx²) × 2.5 brought to 1 when above; the angle of an arrow the signed angle from X about Z + π/2.

### 4.6 The markers (`0x101E9450`, `0x101EC270`, `0x101EC3A0`)

The game manager's markers (5) on the floor, while the minimap is current: kind 0 as "???" (STR in view 1); the others an icon (`miniMap_%d`, `AddMiniMapItemEvent`, made when too few) at the marker's object (its sonar entry's place with one), its frame the kind; a CCTV camera's (9) 0x16 / 0x15 with its hub on a higher / lower floor, else turned toward its hub; scaled by the zoom (the far / close ratio when close); a new one grows. A marker whose object is gone or whose container is empty has the list cleaned (`0x10289120`).

### 4.7 The dangers (`0x101E8BB0`)

One icon per listed danger (`miniMapDanger_%d`): on the floor with the HUD shown and its object's AI applying, its circle's edge toward the player on the map: its icon's state as the frame (3, 7 alerted), at its centre, scaled `m_UI_DangerCircleScale` × its radius; else hidden.

### 4.8 The floors' indicator (`0x101E9990`)

The player's floor (`0x102DAE30`: its index `+0x3DC`, its ID `+0x3E4`, the hub's floors' index `+0x3E0`). With the HUD shown: the objectives per floor (by their own floor or their object's, ranked from the lowest ID); a change of them or of the floors (the players list's `+0x1194`) or the player's floor sends `setZMinimapEvent` (the floors' count, at most 6, the player's rank + 1, the IDs) and each floor's `setZMinimapObjectiveEvent` (0 none, 1 on the player's floor, 2 another); with fewer than two IDs, the indicator reset (`0x1012A920`). Hidden by a cinematic, reset, to send again after.

### 4.9 The exits (`0x101E86E0`)

The first four area texts shown (`0x101F1B50`) with the HUD shown, on the floor: `dps_minimap_sortieN` at the text's place in view 1, its text `dps_minimap_text_sortieN` (`<p align="left|right|center">` the name from `m_AreaTextNameToOasis`, the menu bank's file 9, "??? oasis(-1)" without one) turned by the camera's banking and the object's sight; the other pairs hidden.

### 4.10 The jamming

A jammer zombie within her `m_RadarJammer_Radius` (her command update, `0x10094640`: while her death isn't handled) jams the pad with her `m_JammerType` (the DRC manager's `0x102AC2E0`, called twice: the mask `+0x670`, 1 the minimap, 2 the scanner, 3 both; the closest source and its distance). The manager's jamming (`0x102AE7A0`, its update after the close) makes the pad jammed (`+0x660`) when the minimap is on with the mask's 1 or the scanner with its 2 — the scanner's raise is refused (`0x102ACAF0`) — plays the jam's loop (0x23) at its start and 0x24 at its end, shows `dps_jam` (player 2) while jammed, then clears the mask. The minimap's update reads the mask itself (the camera, the dots, the icons stop while it's set).

### 4.11 The GamePad's touch

The touch's zoom and scroll, its popup over a touched icon (`DisplayPopUpMinimapEvent`, `dps_minimap_popup`, `+0x428..+0x430`) and its selection (`+0x410`, `+0x418`) belong to the GamePad: on PC nothing touches, the camera stays at the far distance and placed over the player. The online loot's trust question (`0x101ECB50`, `0x101E98E0`: "Trusted" / "Not trusted") is never asked: nothing in the DLL sets its flag (`+0x444`'s 0x200000).

## 5. The game manager's markers [V]

The game manager's list (`+0x4D8`, `0x1C` bytes: the object, the kind, −1, a target, the object's and the target's floors, the grow's time; `rabbids::GameManager::zd_Marker`), emptied with the scannables' list by the manager's world init (vt+`0x48`, `0x10289080`, at every world reinit, which also sets the shortcuts' state from the save: [flow/macro_map.md](flow/macro_map.md) 5). In (`0x102889A0`: not twice for the same object's and target's references); out (`0x102893A0`: the first of the object with that target), a CCTV camera's of a hub (`0x10289280`), the gone and emptied ones (`0x10289120`).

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
| an animal (0x50, `rabbids::GPE_Raven`), others | 0x19, 0xD |

**A CCTV camera's analysis** (`0x101DFB80`): with the scanner's `m_Display_CCTV_Camera_Arrow` and its hub not analysed, a marker 9 of the camera pointing at its hub (or `m_FakeCCTVCameraHub`), with their floors; then, its hub's cameras all known, the hub's objective on the minimap (`0x101DF500`). The hub's analysis takes the cameras' markers of it out (`0x10289280`).

**Out of the list**: a door opening (`0x10155140`), a pickup used (`0x10169B50`), a zombie's puppet's end (`0x10085E60`), a container closed emptied (`0x101E0720`: its pickable retired, a zombie's marker out); the animals' (`rabbids::GPE_Raven`, `0x101813D0`, `0x10181440`, `0x10181620`, `0x10183C90`: the class isn't mirrored).

## 6. The scripts [V]

`sharedLib::TriggerExec`'s `Exec_MiniMap_VisibilitySet` {`m_visible`} (`0x100212F0`: the minimap's visibility), `Exec_MiniMap_NavGeoGhost_VisibleSet` {`navGeoGhost`, `visible`} (`0x10021140`: a floor plan's `mb_Visible`, and rendered or not when it's on the minimap's floor), `Exec_MiniMap_Objective_Set_Floor_ID` (`0x10021240`); the minimap's `Test_HasUsedSonarSinceLessThanOneSecond` (`0x101E7100`).

## 7. The picture in picture on PC [V, the render I]

The TV's display entries after view 0's (`0x63BD40`, `0x480830`): view 1 in mode 5 is drawn in its rectangle with its own view of the level (its camera, the minimap's; its displays as the masks, `0x47D820`; its render parameters' view, `0x607270` → `0x6A6940` for index 1), then the FIRe players of screen 1 (player 7, `HUD_MENU_COMMANDER`: the icons, the wave, the floors' indicator, the exits) and STR's viewport 1 (the sonar's dots). The viewer's `pcPlayerDisplays` makes the entry and the renderer's `encodeDisplayView` draws it (T222: at the window's size, filtered into the rectangle). The HUD's GamePad part makes its elements at the HUD's start (`0x1012C310`) and updates the minimap's in the campaign (`0x10130975`).

## 8. Checks

zd_player `--minimap` prints the minimap's lists as they change (an object on or off one), the floors added and taken out, the player's floor and the ghosts rendered or hidden, the markers on and off, the minimap's visibility, the sonar's starts and ends, its dots and sounds, the floors' indicator sent and the exits shown. `tools/regress.sh` texts: `minimap_lists` (the Safe House room: the 16 objectives listed at their start and off as their objectives aren't active, the four floors from −4 to −1, the six area texts; the player's floor −1 from 0.5 s, its plan rendered; objective 1 listed again when M01 activates it), `minimap_sonar` (the Safe House's basement with the pad at level 2: T after the 3 s cycle starts the manual sonar, the zombie's dot and the sonar's sound, its end 2 s later), `minimap_markers` (the same zombie analysed with the pad at level 3: its marker, the automatic sonar's cycles); renders `minimap_pip` (the floor plan under the minimap's camera at the TV's bottom right, the player and the floors' indicator) and `minimap_pip_sonar` (the wave and the dot).
