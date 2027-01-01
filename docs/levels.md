# Levels: which world group to load

A level state is a `.wog` world group (format: [formats/world.md](formats/world.md)): the list of worlds the game loads for it. `ZOMBI --wog <name>` loads one (a name, part of a name, or a key); world keys after it are loaded as well. `ZOMBI --list-wogs [text]` lists all 669 of them, or those whose name contains the text, with how many worlds each loads; given a state's exact name, it also lists that state's worlds.

**To look at one area on its own, use its `Topo` group**: it loads just that area's worlds (`_LA` art, `_LGT` lights, `_VFX`, `_SND` sound, `_LD` level design, sometimes a `_GEN` or background world), about 5 worlds. That's the same set `--map "/<Area>/MAP_Topo/"` loads, except where the area has DAY and NIGHT versions (`--map` mixes them) or extra worlds `--map` misses.

**The Buckingham front areas need one more world for their sky.** The cloud dome over the front gates, the swamp and the underground (`CloudSkyFoggy`, 1.9 km across) is in `MBukPaBF_Topo_GEN` (`5F10B844`), which the mission states load but no Topo group lists. Without it the sky shows the background fill colour of whichever render-settings volume the camera is in: black in most of the swamp, and a grey that bloom turns into a bright haze near (−111, −40). So load, for example, `ZOMBI --wog MBukPaBFS_TopoNIGHT 5F10B844`. The other shared worlds the Topo groups leave out (`*_Common`: doors, pickups, sounds) don't supply that missing sky; the other areas' skies are in their own worlds.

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

The Topo groups are area views: they leave out the area's **Common world** (`SafeHouse_Common`, `BrickLane_CommonGasStation`, `BrickLane_CommonNursery`, `Buckingham_CommonFront`, `Thames_Common`, …), and that world holds the area's ground and wall collision (`COL_*_Ground`, `COL_WasteGround`, `DEC_MAP_SafeHouse_*`: [formats/physics.md](formats/physics.md)). Each Common world has its own group (`BrickLane_CommonGasStation.wog`), which only the mission level states (`M##_…`) include. So to walk an area, load one of those; in a Topo group the player falls through the ground (the viewer warns after 50 m below the spawn; a rebirth's new actor has a spawn of its own: it waits at its template's place, 55 m under the Safe House, through the loading's states `0x10`–`0x12` before the start places it, which isn't a fall).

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

The Safe House's M01/M02 states (the first mission's) also load `MSafeHouseRo_M01a_ActivateLights_LD`. Its objective placeholders, `LD_Place_Holder_CCTV_Objective` (over the CCTV desk), `LD_Place_Holder_Upgrade_DRC_Objective` (over the Prepper Pad workbench) and `LD_Place_Holder_KeyCard_Objective`, each carry a green spot (0.21, 0.63, 0.16) and a red one (0.62, 0.11, 0.02), 3.1 m, straight down. Neither is lit: their `.lig` headers lack the render bit (2), so the lights don't register though the objects render ([formats/world.md](formats/world.md), Rendered from load), and nothing renders them (their gamecode class, `rabbids::InteractiveObjects`, doesn't, and no trigger or other file names them). The maintainer's retail screenshots of the arrival agree: the workbench is lit by the player's torch only (`references/reference-photos/safehouse_arrival_workbench_retail.webp`; the engine had lit both spots, a yellow pool on the CCTV desk and the workbench, until 2026-10-15). Later states don't have them (M09's `LD_Place_Holder_CCTV_Objective` has no lights), so the desk is blue there: `M09_SafeHouseRoomSASS`. The workbench itself (`AI_Workbench`, `rabbids::GPE_Workbench`, in `SafeHouse_Common`) isn't applied from the load (its AI's flags 4): `LD_Seq_COmmon`'s sequence 3 applies it once mission 1's objective 7 (the Prepper pad equipped) is validated ([gameplay/workbench.md](gameplay/workbench.md) 3).

Only the Safe House's states have a `Player_Start_LD`; elsewhere the player spawns at the camera. Start without `--play`, fly to a spot and press Enter (or pass `--camera`). `ZOMBI --list-wogs <text>` lists the other states.

## Streaming: rooms behind doors

A level state's slot-0 groups are what the game loads with it; its later slots (`role >> 2` 1–7, [formats/world.md](formats/world.md), World groups) name the rest of the area, which the game streams in while you play, when you walk up to a door to it ([gpe/doors.md](gpe/doors.md) 11.3, stage 5). `--wog` loads slot 0, as the game does at the state's start, so **the rooms behind those doors are missing**. The area's Common world, which every state loads, holds the collision, the doors and the loading objects of the whole area, so their floors are there without the rooms around them [V data, 2026-09-30].

| State | Missing (slot) | Where | Door | Loaded by |
|---|---|---|---|---|
| `M01M02_SafeHouseRoomSASS` | the tube station, `MSafeHouseSu_Topo` (1: `MSafeHouse_Topo_LA` `D70211A2`, `_LGT` `6804F776`, `_VFX` `06D10016`, `_SND` `8B00FD8C`, `_LD` `51112713`) | sectors `Subway_*` (22), x −54..58, y −51..61 | the shutter `PFB_GPE_MetalShutterDoor($ADD)` (−34.90, −0.85, 60.91; a DRC-hack lock, opened 1 m in M02 and slid under, [gpe/doors.md](gpe/doors.md) 8.4) | `AI_DL_SafehouseRoomtoSafehouseSUB` → `M01M02_SafeHouseRoomToSUB`; dormant (not applied) until M02's objective sequence switches it on |
| | the airlocks `MSafeHouseSu_TopoSAS1`, `SAS2`, `SAS3` (2–4) | `SAS_toSupermarket*`, `SAS_toVictoriaMemorial*`, `SAS_toBrickLaneFlats*` | `GPE_Door_MetalClassicBlue` (−37.45, −41.01) and `…($DAD)` (−38.98, −48.14); `…($ADD)` (−29.08, 40.61); `…($ADD)_0` (14.17, −14.65), all in the subway | `AI_DL_SafehouseSUBtoSafehouseSAS1..3` → `M01M02_SafeHouseSUBtoSafeHouseSAS1..3` |
| `M06_PalacetoPalaceSAS1` | the storage room behind the kitchen's back door, `MBukPaPa_TopoSASS` (1: `_LA` `E3901C7B`, `_LD` `ADD18044`, `_LGT` `7DD05537`, `_VFX` `5800C4AE`, `_SND` `CE900B08`), with the manhole shortcut | `SCT_SASS` (−242..−225, 108..122) | `GPE_Door_MetalClassic` (−238.97, 107.96, 3) | `AI_DL_PalacetoPalaceSASS` (its zone in front of the door) → `M06_PalacetoPalaceSASS` |

Every M01M02 Safe House state names the same 69 worlds over its slots and every M06 Palace state the same 59: only slot 0 differs. The Palace lift (`MBukPaPa_TopoSAS1`) is already in slot 0.

**How the game does it** [V; details and addresses in [gpe/doors.md](gpe/doors.md) stage 5]:
1. An `AI_DL_*` object (`rabbids::DynLoading`, 93 of them) tests every frame whether player 0 is in its own zone (`Test_PivotInBV`, through `ZDE_OverlapBvPos`). The `.zde` is only the trigger's volume: zones are trigger volumes, not loading zones, and nothing in the zone's runtime loads anything.
2. When it fires, the object asks the Universe's loading manager for its target level state, which hands it to the exe (`loading::Interface`). The exe loads that state's slot-0 worlds in its loading thread, keeping the current ones.
3. When the gamecode commits, the worlds the new state doesn't name in any slot are unloaded. So inside an area nothing is: every state of the area names all of its groups. The new worlds come in with their sectors and their objects are initialised a few milliseconds a frame.
4. The door that names that loading object (`m_DynLoadingObject`, 52 doors) waits in WaitLoading, with a HUD text, until the state is loaded, then opens. It closes once another state has taken over.
5. Airlock exits and lifts (`rabbids::SynchroLoading`) change area instead: a fade, then the other area's airlock state, unloading this one.
6. Retail also walks the groups the loaded state's tree names at slots 1 and up while the loader is idle and loads their worlds ahead, so that the load that asks for them finds them loaded; it changes load times only. Mirrored in the window's asynchronous loader (`LyN/World/Prefetch.h`; [gameplay/flow/streaming.md](gameplay/flow/streaming.md) 3.1).

In play, `DynLoading` streams the destination state's worlds as the door's loading object fires. For inspection without play, `ZOMBI --wog <state> --all-slots` loads every slot's worlds at once (a viewing aid, not the game's behaviour); or add the missing worlds' keys after `--wog`, e.g. `--wog M06_PalacetoPalaceSAS1 E3901C7B ADD18044 7DD05537 5800C4AE CE900B08`.

**Which state the game loads** when is the game flow's: every loading object, airlock, bed and rebirth picks its state from a table by mission progression ([gameplay/flow/streaming.md](gameplay/flow/streaming.md); the missions and their states: [gameplay/flow/campaign.md](gameplay/flow/campaign.md) 3).

## The other groups

- **Mission transitions**, `M<nn>_<From>to<To>` and `M<nn>_<Area>SAS…`: per mission (M00 Nightmare, M01–M02 Safe House and the supermarket cameras, M03 resist the horde, M04–M05 Buckingham cameras and bunker, M06 first sample, M08 Ravens Flat, M09 find ammo, M10 call for evac, M11 bring fuel, M12 bring antibiotics, M13 save the girl, M14 save your arse, M15 chase the doc, M16 escape home, M17 run to evac).
- **Mission content for one area**, `<Prefix>_M<nn>_<Mission>` (for example `MBukPaPa_M06_FirstSample`), and the free-roam states after the story, `<Prefix>_Revisit` and `REVISIT_DAY_…` / `REVISIT_NIGHT_…`.
- **Shared worlds**: `BrickLane_Common…`, `Buckingham_Common…`, `SafeHouse_Common`, `Thames_Common`.
- **Libraries, not levels**: `_kit_…` (characters, weapons, VFX, the camera rain, sounds), `MAP_kit`, `WOG_To_Bin_…` (build lists), cinematics (`…_RTC_CINE`, `09_Test_Menu_CINE`), `Zombification`, `REBIRTH_Total`.
