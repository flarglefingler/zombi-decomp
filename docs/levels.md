# Levels: which world group to load

A level state is a `.wog` world group (format: [formats/world.md](formats/world.md)): the list of worlds the game loads for it. `zd_viewer --wog <name>` loads one (a name, part of a name, or a key); world keys after it are loaded as well. `zd_viewer --list-wogs [text]` lists all 669 of them, or those whose name contains the text, with how many worlds each loads; given a state's exact name, it also lists that state's worlds.

**To look at one area on its own, use its `Topo` group**: it loads just that area's worlds (`_LA` art, `_LGT` lights, `_VFX`, `_SND` sound, `_LD` level design, sometimes a `_GEN` or background world), about 5 worlds. That's the same set `--map "/<Area>/MAP_Topo/"` loads, except where the area has DAY and NIGHT versions (`--map` mixes them) or extra worlds `--map` misses.

**The Buckingham front areas need one more world for their sky.** The cloud dome over the front gates, the swamp and the underground (`CloudSkyFoggy`, 1.9 km across) is in `MBukPaBF_Topo_GEN` (`5F10B844`), which the mission states load but no Topo group lists. Without it the sky shows the background fill colour of whichever render-settings volume the camera is in: black in most of the swamp, and a grey that bloom turns into a bright haze near (−111, −40). So load, for example, `zd_viewer --wog MBukPaBFS_TopoNIGHT 5F10B844`. The other shared worlds the Topo groups leave out (`*_Common`: doors, pickups, sounds) don't change how an area looks; the other areas' skies are in their own worlds.

The mission groups (`M04M05_FrontSwamptoFrontGates` and so on) are what the game loads while you walk from one area to the next during a mission: the current area, its neighbours and the mission's scripted worlds, 10 to 30 worlds.

**Sectors come with the Common and mission groups.** Only the gas station's and the Nursery's Topo groups list their sector world (`BrkLnGS_Topo_SECTO`, `BrkLnNur_Topo_SECTO`); the other ten areas with sectors get theirs through the region's Common group or the mission states (`MBukPaBFGa_Topo_SECTO` covers the front gates, the swamp and the sewers; `MSafeHouseSu_Topo_SECTO` the Safe House room and the subway; `MThaTower_SECTO` the Tower beach, castle and bunker; `MBrkLnSM_Topo_SECTO`, `MBrkLnRF_Topo_SECTO`, `MBrkLnCh_Topo_SECTO`, `MBukPaBH_Topo_SECTO`, `MBukPaPa_Topo_SECTO`, `MNightmare_Topo_SECTO`). A scene without one draws everything, as before ([formats/world.md](formats/world.md), Sectors); to see an area's culling from its Topo group, add the sector world's key, e.g. `--wog MBukPaBFS_TopoNIGHT 5F10B844 ADD19574`.

## Areas and their Topo groups

| Area | Prefix | Topo groups |
|---|---|---|
| Safe House (the room) | `MSafeHouseRo` | `MSafeHouseRo_Topo` |
| Safe House subway (tube station) | `MSafeHouseSu` | `MSafeHouseSu_Topo`, `_TopoSAS1..3` |
| Brick Lane Supermarket, outside (the markets) | `MBrkLnSM` | `MBrkLnSM_TopoDAY`, `_TopoNIGHT`, `_TopoSAS1..3`, `_TopoSASS` |
| Brick Lane Supermarket, inside | `MBrkLnSMin` | `MBrkLnSMin_TopoDAY`, `_TopoNIGHT` |
| Ravens Flat | `MBrkLnRF` | `MBrkLnRF_TopoDAY`, `_TopoNIGHT`, `_TopoSAS1`, `_TopoSAS2`, `_TopoSASS` |
| Gas station | `MBrkLnGS` | `MBrkLnGS_TopoDAY`, `_TopoNIGHT` (12 worlds), `_TopoSAS1`, `_TopoSAS2`, `_TopoSASS`, `_TopoSASshelter` |
| Nursery | `MBrkLnNur`, `MBrkLnNu` | `MBrkLnNur_TopoDAY`, `_TopoNIGHT`, `MBrkLnNu_TopoSAS1`, `_TopoSASS` |
| St George's Church | `MBrkLnCh` | `MBrkLnCh_TopoNIGHT` |
| Church catacombs | `MBrkLnChCa` | `MBrkLnChCa_TopoNIGHT` |
| Church sewer | `MBrkLnChSe` | `MBrkLnChSe_TopoNIGHT`, `_TopoSAS1`, `_TopoSASS` |
| Buckingham Palace, front gates | `MBukPaBFGa` | `MBukPaBFGa_TopoDAY`, `_TopoNIGHT`, `_TopoSASshelter` |
| Buckingham, front swamp (and the crypt) | `MBukPaBFS` | `MBukPaBFS_TopoDAY`, `_TopoNIGHT`, `_TopoSAS1`, `_TopoSAS2`, `_TopoSASS` |
| Buckingham, front underground | `MBukPaBFU` | `MBukPaBFU_TopoDAY`, `_TopoNIGHT`, `_TopoSAS1` |
| Buckingham Palace (inside) | `MBukPaPa` | `MBukPaPa_TopoDAY`, `_TopoNIGHT`, `_TopoSAS1`, `_TopoSASS` |
| Buckingham bunker: hub | `MBukPaBH` | `MBukPaBH_TopoDAYNIGHT`, `_TopoSAS1..3`, `_TopoSASshelter` |
| Buckingham bunker: lab | `MBukPaBL` | `MBukPaBL_TopoDAYNIGHT` |
| Buckingham bunker: doctor's lab | `MBukPaBDL` | `MBukPaBDL_TopoDAYNIGHT`, `_TopoSASS` |
| Buckingham bunker: RQ | `MBukPaBRQ` | `MBukPaBRQ_TopoDAYNIGHT` |
| Tower of London: beach | `MThaToBe` | `MThaToBe_TopoDAY`, `_TopoNIGHT`, `_TopoSAS1` |
| Tower of London: castle exterior | `MThaToCE` | `MThaToCE_TopoDAY`, `_TopoNIGHT`, `_TopoSASS` |
| Tower of London: castle interior | `MThaToCI` | `MThaToCI_TopoDAY`, `_TopoNIGHT` |
| The Nightmare | `MNightmare` | `MNightmare_TopoDAYNIGHT` |

`SAS…` groups are the small transition rooms between areas (French *sas*, an airlock): `SAS1`–`SAS3` and `SASS`, and `SASshelter` for the shelters.

## Playing (`--play`)

The Topo groups are area views: they leave out the area's **Common world** (`SafeHouse_Common`, `BrickLane_CommonGasStation`, `BrickLane_CommonNursery`, `Buckingham_CommonFront`, `Thames_Common`, …), and that world holds the area's ground and wall collision (`COL_*_Ground`, `COL_WasteGround`, `DEC_MAP_SafeHouse_*`: [formats/physics.md](formats/physics.md)). Each Common world has its own group (`BrickLane_CommonGasStation.wog`), which only the mission level states (`M##_…`) include. So to walk an area, load one of those; in a Topo group the player falls through the ground (the viewer warns after 50 m).

| Area | A level state with its Common world | Collision objects |
|---|---|---|
| Safe House | `M01M02_SafeHouseRoomSASS` (spawns at `Player_Start_LD`) | 83 |
| Supermarket | `M02_SupermarketEXTtoSupermarketSAS1` | 219 |
| Front Gates / Swamp | `M04M05_FrontGatestoFrontGatesSASshelter`, `M04M05_FrontSwamptoFrontGates` | 154 / 175 |
| Bunker | `M05_BunkerHUBtoBunkerSAS1` | 112 |
| Palace | `M06_PalacetoPalaceSAS1` | 247 |
| Ravens Flat | `M08_RavensFlattoRavensFlatSAS1` | 299 |
| Tower | `M10_TowerBeachtoTowerSAS1` | 82 |
| Gas Station | `M11_GasStationtoGasStationSAS1` | 165 |
| Nursery | `M12_NurserytoNurserySAS1` | 240 |
| Church | `M13_ChurchSewertoChurchSewerSAS1` | 103 |

The Safe House's M01/M02 states (the first mission's) also load `MSafeHouseRo_M01a_ActivateLights_LD`. Its objective placeholders, `LD_Place_Holder_CCTV_Objective` (over the CCTV desk), `LD_Place_Holder_Upgrade_DRC_Objective` (over the Prepper Pad workbench) and `LD_Place_Holder_KeyCard_Objective`, each carry a green spot (0.21, 0.63, 0.16) and a red one (0.62, 0.11, 0.02), 3.1 m, straight down. By the engine's rules both are lit from load (the objects render from load; [formats/world.md](formats/world.md), Rendered from load). Nothing traced switches them: their gamecode class (`rabbids::InteractiveObjects`) doesn't switch render or lights in anything it calls, and no trigger or other file references them. Whether retail shows them during M01 isn't known; if it hides them, that's mission logic not traced yet [I]. Later states don't have them (M09's `LD_Place_Holder_CCTV_Objective` has no lights), so the desk is blue there: `M09_SafeHouseRoomSASS`.

Only the Safe House's states have a `Player_Start_LD`; elsewhere the player spawns at the camera. Start without `--play`, fly to a spot and press Enter (or pass `--camera`). `zd_viewer --list-wogs <text>` lists the other states.

## The other groups

- **Mission transitions**, `M<nn>_<From>to<To>` and `M<nn>_<Area>SAS…`: per mission (M00 Nightmare, M01–M02 Safe House and the supermarket cameras, M03 resist the horde, M04–M05 Buckingham cameras and bunker, M06 first sample, M08 Ravens Flat, M09 find ammo, M10 call for evac, M11 bring fuel, M12 bring antibiotics, M13 save the girl, M14 save your arse, M15 chase the doc, M16 escape home, M17 run to evac).
- **Mission content for one area**, `<Prefix>_M<nn>_<Mission>` (for example `MBukPaPa_M06_FirstSample`), and the free-roam states after the story, `<Prefix>_Revisit` and `REVISIT_DAY_…` / `REVISIT_NIGHT_…`.
- **Shared worlds**: `BrickLane_Common…`, `Buckingham_Common…`, `SafeHouse_Common`, `Thames_Common`.
- **Libraries, not levels**: `_kit_…` (characters, weapons, VFX, the camera rain, sounds), `MAP_kit`, `WOG_To_Bin_…` (build lists), cinematics (`…_RTC_CINE`, `09_Test_Menu_CINE`), `Zombification`, `REBIRTH_Total`.
