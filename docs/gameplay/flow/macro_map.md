# The macro map

The GamePad's map of London (`rabbids::APPMacroMap`, the DRC manager's application 24) as the level scripts drive it: its levels, links, shelters and manholes, the current place, and the new area's banner on the TV. Conventions as [../flow.md](../flow.md).

## 1. The application [V]

`rabbids::APPMacroMap` (hash `0xFFCCC823`, `0x1500` bytes, registration `0x10218430`, constructor `0x10212E90`, vtable `0x10340618`; base `rabbids::DRCApplication`, [../inventory.md](../inventory.md) 9.2): `DRC_APPMacromap.obj` in `_kit_PC_weapons`, `m_nameID` 6. Reflected: `m_QuickViewModeDuration` (`+0xD8`), `m_MapIdToLevel` (`+0xDC`: 10 {`m_MapId` (a map EnumRef, `A9D003BF`), `m_MacroMapLevel`}), `m_LevelToMapId` (`+0xEC`: 20 map EnumRefs, a level's map), `m_areaList` (`+0x18C`: 33 {`m_newSubArea` (an EnumRef of `6E0018CF`), `_textID`}). The map has 20 levels (two per area: 0 the Safe House, then pairs; a region each, `0x10215430`: 0 | 1, 2 | 3, 4, 5 | 6, 7 | … | 18, 19) and 10 links.

The scripts' state (the reset, vt+`0x10` `0x10218230`, after the base's): per level (`+0x1A4 + 0x40 × level`) visited (`+0x10`), current (`+0x20`), its manhole (`+0x28`), a shelter (`+0x30`) and `+0x44` cleared; the links (`+0x6B8 + 8 × link`) and the regions (`+0x704 + 8 × region`) cleared; the current place (`+0x7B0`) and `+0x7B8`, `+0x7BC`, `+0x7C0` 20 (none); the place's and the link's notices (`+0x1A4` / `+0x1A8` 20, `+0x1AC` / `+0x1B0` 10) cleared. The screen (its `dps_macromap_*` elements, the positions the constructor fills, the quick view, the travel by the shortcuts through the game manager's shortcut list) is the DRC's screens' package.

## 2. The methods [V]

Parameters: `SetPlaceParam` {`level`} (`0x10212BC0`), `SetLinkParam` {`link`} (`0x10212B40`), `NewAreaNotificationParam` {`m_newArea`, `m_newSubArea`} (`0x10212AF0`). Each setter reads the save manager first (`0x101BB530`, its result unused) and returns 0.

| Method | Body | What it does |
|---|---|---|
| `Exec_MacroMapSetCurrentPlace` (32 calls) | `0x10212CE0` → `0x10213E20` → `0x102153B0` | the old place's current flag off; the level the current place, visited and current, its region on, its notice pending |
| `Exec_MacroMapSetLink` (11) | `0x10212D10` → `0x10213E70` | a link below 10 open, its notice pending |
| `Exec_MacroMapSetSewer` (7) | `0x10212D70` → `0x10213EE0` | a level below 20's manhole |
| `Exec_MacroMapSetShelter` (1) | `0x10212DA0` → `0x10213F40` | the level (20: the current place) a shelter, the map's shelter (`+0x7B4`) |
| `Exec_MacroMapSetObjective` (2) | `0x10212D40` → `0x1005D250` | nothing (the gamecode's shared "return 0") |
| `Exec_SetNewAreaNotification` (23) | `0x10212DD0` → `0x10213FB0` | the banner: the area's and the sub-area's texts (the first `m_areaList` entry of each value, its `_textID`, 0 without one; the macro map's object's text file 0, entry `_textID`, formatted `%ls` into 127 characters) sent to the TV's HUD (FIRe's player 4) as `newAreaDisplayEvent(area, subArea)` |
| `Test_IsManholeOpened` (1) | `0x10212E00` → `0x10215A80` | a level below 20 whose map's shortcut is open: the game manager's shortcut list (`0x101B3520`: its entry of that map, `+0x14`) |

The opening's calls: `LD_Seq_COmmon` 2 ("MAP NAMES", `SafeHouse_Common`): in any of the Safe House's name zones, the banner of area 5 ("Safe House", "Safe House"); the supermarket's `LD_ZDE_SetAreaPark` and `LD_ZDE_SetAreaSM`.

## 3. In the engine

`rabbids/drc/app_macro_map.cpp` (the reflected tables, the reset's state, the setters, the banner) and `app_macro_map_methods.cpp`; the tools load `DRC_APPMacromap.obj` with the other applications. Not mirrored: the screen and the shortcut list (`Test_IsManholeOpened` false), [../../deviations.md](../../deviations.md) T89. `zd_player --hud` prints the banner: `newAreaDisplayEvent("Safe House", "Safe House")` at the Safe House's start.
