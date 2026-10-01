# Navmeshes (`.nav`, `.nmo`)

The zombies find their way on navmeshes built by **Pilot** (version 3.18.01), a navigation middleware linked into the exe: Recast-style generation in the editor, A* over triangles at run time. This page is the data side: the files, how they reach Pilot, and which ones a level state ends up with. The gamecode's side (`navigation::Interface`, the path requests, the links the doors and obstacles add) is in [../gameplay/zombies.md](../gameplay/zombies.md), Navigation.

**Conventions.** [V] = read in the exe's code (address given) or checked on the data (all files unless said); [I] = inferred. Addresses are `ZOMBI.exe`. The reader is [tools/zombi/nav.py](../../tools/zombi/nav.py) (`python -m tools.zombi.nav <Data> <key>`): it reads all 120 files to their last byte, 142 Pilot meshes, 201,274 vertices, 209,782 triangles, 76 LyN navlinks, 31 master files [V].

## 1. What a `.nav` is

- A **world modifier** of class `0x50` ("ViD_ENGTYPE_NAVigation", short name "NAV", description "Navmesh by Pilot"), registered at `0x6CBC46` with resource type `0x93` (147, `NAV_` in [data/resource_types.json](../../data/resource_types.json)); the modifier object is `0xB0` bytes (constructor `0x768AB0`, vtable `0xCA57B8`) [V].
- A world's `.mdf` lists it with role `(index << 16) | 0x50` (index = its place in the `.mdf`'s list); no object references a `.nav`, and each of the 120 files belongs to exactly one world (120 of the 486 worlds have one: 86 `*_LD`, 14 `*_LA`, 11 `*_Common`, 2 `*_GEN`, 7 others) [V data].
- One Pilot navmesh per **generated layer**. The layers (the editor's names, from the files' descriptors) [V data]:

| Layer | Name | Agent radius / height | Cell size / height | Meshes in the data |
|---|---|---|---|---|
| 0 | ZombieBasic | 0.45 / 0.95 | 0.05 / 0.05 (0.045 in 2 files) | 52 |
| 1 | — | 0.3 / 1.8 | 0.125 / 0.1 | 1 |
| 2 | — | 1.1 / 2.8 | 0.2 / 0.1 | 2 |
| 3 | — | 2.0 / 3.6 | 0.2 / 0.1 | 2 |
| 4 | — | 0.3 / 2.0 | 0.2 / 0.1 | 0 |
| 5 | Rain | 0 / 100 | 0.2 / 0.1 | 3 |
| 6 | MiniMap | 0.1 / 0.75 | 0.125 / 0.1 | 35 |
| 7 | Sound | 0.2 / 0.75 | 0.125 / 0.1 | 47 |

  Layer 0 is the zombies' (the brain's requests carry `m_PathFindLayer`, 0 for zombies; [../gameplay/zombies.md](../gameplay/zombies.md)) [I: by the name and the layer value; the request's layer byte is traced, Pilot's use of it isn't]. Layer 7 carries the sound-propagation links (the doors' second `Crossable_Gen`, [../gpe/doors.md](../gpe/doors.md)). Objects' `mu8_generateNavmeshLayerMask` (bit i = layer i: doors `0xE0`, so layer 0 is generated through doorways) is read and discarded by the object loader (`0x6E9CF5`): it matters only to the editor [V].

## 2. Layout (loader `0x76A690`, version 17)

The common resource header ([world.md](world.md)), then section 1:

| Field | Size | Kept by the engine? |
|---|---|---|
| modifier header (`0x6ECC80`): `0xC0DEC0DE`, u16 4, u32 flags (`0x5` in all files), u16 type `0x50`, u16 id 0, u32 prefab key 0 | 18 | |
| u8 `maxNbLayers` (8) | 1 | loop count |
| per layer: a 172-byte generation descriptor | 8 × 172 | skipped |
| `tileSize`, `mergeTiledMeshWhenPossible`, `usePhysicsModifiers`, `useColmapModifiers` | 16 | skipped |
| settings template reference (`0x96D003C9` in 116 files, a key no archive holds) | 4 | skipped |
| `updateCapturedNavmeshGeometryAfterNavmeshBuilding`; u8 n + n captured-geometry references; `includeMovingNavmeshInCapturedNavmeshGeometry`; `navmeshSurfaceFilterForNavmeshGeometry` | 13 + 4n | skipped |
| owner object reference (`big::RefSerializer`) | 4 | `+0x44` |
| `m_NavLinkDefaultParams.uniDirectional`, `.type`; `mb_nextNavLinkId` | 12 | skipped |
| u32 n + n LyN navlinks (below) | 4 + 101n | `+0x34`, when the link's layer < 8 |
| u32 n + n untraversable pins: vec3 position, vec3 normal, u32 layer mask | 4 + 28n | skipped |
| `m_isMasterNavmesh` | 4 | `+0xA4` |
| u8 n + n area names, char[32] ("Default Area", "Nemesis", "<area 2>"… in every file) | 1 + 32n | skipped |
| f32 `m_DynNavmeshUpdateSuggestedTimeSlice` (1.0) | 4 | `+0xA0` |
| `mb_NavmeshAvailable` | 4 | `+0x9C` |
| the Pilot blob, when available (3) | | mesh ids at `+0x8C` |

Every generation value is read with a null destination (the `xor reg, reg; je` pairs from `0x76A787` on): the engine throws them away [V]. Versions below 6 have older single-layer layouts; none is shipped.

**The layer descriptor** (172 bytes, `0x76AFF8`..`0x76B639`) [V]: 27 words (`useThisLayer`, `agentHeight`, `agentRadius`, `agentMaxClimbIn`, `agentMaxSlopeIn`, `voxelCellSize`, `voxelCellHeight`, `voxelAreaBlurDist`, `voxelFilterLedges`, `squareErosion`, `erodeLedges`, `regionMinSize`, `regionMergeSize`, `regionUseMonotonePartioner`, `genContoursWithHoles`, `edgeMaxLen`, `edgeMaxSimplificationError`, `borderEdgeSimplificationError`, `borderSimplifyMaxSegLength`, `borderSimplifyLedges`, `maxVertsPerPoly`, `useDetailMeshAsOutput`, `detailInteriorSampleDist`, `detailInteriorSampleMaxError`, `detailBorderSampleDist`, `detailBorderSampleMaxError`, `useWall`); from version 9 `numberOfwalls`, `wallInitialAngle`, `autoGenerateWallNavlinks`, `maxNavmeshEdgeDistance`, `minNavmeshEdgeLength`; below 17 a `dummy`; `maxConvexAngle`; 0x20 bytes without a label, the layer's name [I: ASCII names]; from 8 `generateCoverInfo`; from 11 `useUNTR`. Which words are integers isn't said by the loader, which only skips [I: by name and value].

**A LyN navlink** (101 bytes, `0x76B89E`..`0x76B9FC`; a 0x68-byte record in memory, `0x768C60`) [V]: u64 `navlinkDecr.id` ((owning world key << 32) | a running index), u32 `navlinkKind`, u32 `type`, u32 `isUniDirectional`, u8 `layer`, then two extremities of {u32 `surfaceType`, vec3 `position`, vec3 `position2`, vec3 `normal`}. Kind 1 (18 links) uses `position2` (a segment-to-segment link); kind 0 (58) leaves it uninitialised [V data; I the meaning]. Data: 76 links in 13 files, all type 1, bidirectional, layer 0 (16) or 7 (58).

**Sizes.** A 1,797-byte file is the editor's default settings for a world whose navmesh was never built (`mb_NavmeshAvailable` 0, no blob): 32 such files; 1,801 bytes is "available" with an empty blob (19) [V byte count].

### 2.1 The Pilot blob [V]

Read by `navigation::EditorInterface` vt+`0xC` (`0xBC6340`; global `DAT_00DBC3D8`, implementation vtable `0xD13528`): u16 `nbNavmeshes`, u16 `version` (3 in every file; below 3 nothing is read). Each navmesh goes through `Pilot::NavMeshManager` vt+8 (`0x40B8D0`) into the `Pilot::NavMesh` load (`0x427570`) by a stream adapter (vtable `0xD1C758`: bools are u32 on disk; all little-endian):

```
u32 version (137 in all 142 meshes; < 0x82 refused)       u64 mesh id (an id already registered: refused)
u32 areaTypeSize (must be 1)                                u32 n, n × u64                                   [empty]
u32 tile set (0xFFFFFFFF; else nx, ny, origin, size, tile x, y)                                             [none]
u16 multistate id, u16 stage (0 / 0xFFFF); with both: u32 n, n × (u16, u16)                                 [none]
u32 n stitch borders: u16 key, u32 m, m × (vec3, vec3)                                                      [none]
u32 nVerts, per vertex f32 x, y, z, i32 valence (the number of triangles using it)
u32 n, n × u32                                                                                              [empty]
u32 nTris, per triangle: u32 v0, v1, v2; 3 × neighbour {u16 triangle, u64 mesh id} (0xFFFF / −1 none);
     3 × u32 edge flags; vec3 centre (the vertices' mean); u8 area type (index into the area names); u8 mask
u32 n Pilot navlinks (0x437710, 431 bytes each)                                                              [none]
u32 n × u16; u32 n × {u16 key, u32 m, m × i32}                                                               [empty]
i32 actor id (−1, or a .nmo's), i32 kind (1), 16 × f32 matrix (identity), u32 (v ≥ 0x83), u32 n × u16 (v ≥ 0x84)
u32 n edge records (0x404780)                                                                                [none]
f32 agent radius, agent height, cell size, cell height; bool; u8 layer; bool; bool
```

Shipped meshes [V data]: neighbour i shares the edge (vᵢ, vᵢ₊₁) (446,904 of 446,904 internal references), no reference to another mesh; counter-clockwise from +Z (209,777 of 209,782 triangles: 4 clockwise, 1 degenerate); a vertex's valence is the number of triangles using it (201,274 of 201,274); area type 0 ("Default Area") but 11 triangles of 1 ("Nemesis"); the mask byte 1, or 4 in two flat patches of the Tower of London (`ADD19DD8`, `ADD11AB7`). The traversal test (`0x413EDD`..`0x413F16`) makes a triangle impassable with edge-flag bit 3, compares the area type against an area mask (with edge-flag bit 4) and the mask byte against the caller's mask [V code; the callers' masks aren't traced].

## 3. At run time

1. **Start**: `navigation::Implementation` (constructor `0xB99A30`, vtable `0xD1242C`, the gamecode's interface) makes Pilot's `NavMeshManager` (`DAT_00DF8320`), `ActorManager` (`DAT_00DF831C`), `Pathfinder` (`DAT_00DF8318`), `GlobalNavLinksManager` (`DAT_00DF8314`) and a thread pool (`0x403980`), and builds the spatial partitioner around the origin, 1,500 m (`0x40AE10`) [V].
2. **Resource load** (`0x76A690`): each navmesh of the blob is created and registered at once; the ids go to the modifier's list (`+0x8C`) [V].
3. **AfterLoading** (vt+`0xC0` = `0x769160`, when the world loads: `0x60E2F0`): the owner reference resolved; the meshes placed by the owner's matrix, or the identity (EditorInterface vt+`0x3C`); then, **when `m_isMasterNavmesh` is 0**, every mesh without an actor is destroyed (EditorInterface vt+`0x20` = `0xB9EEF0` → `NavMeshManager::DestroyNavMesh`, `0x40B2F0`), its id remembered as "gone but valid" [V].
4. **Attach** (vt+`0xC4` = `0x7691C0`): the LyN navlinks added through EditorInterface vt+`0x60` (`0xB9EE40` → `0xB9A5F0`, the same descriptor the gamecode's links use), transformed by the owner's matrix; the dead ids pruned [V].
5. **Reinit** (vt+`0x1C` = `0x769410`) places again and sets the time slice; **destroy** (vt+`0x10` = `0x769320`) releases the meshes [V].

So a level state's navigation is the union of its worlds' **master** `.nav` meshes, plus any mesh attached to a moving actor [V mechanism].

**Script natives** of the class: `NAV_BuildNavmesh` (a no-op in the shipped exe) and `NAV_enableNavlink` (`0x833410` → `navigation::Interface` vt+`0x20`); the DLL calls neither [V].

## 4. `.nmo`: moving navmeshes

An **object** modifier of class `0x51` ("Navmesh Mobile Obstacle", resource type 148 `NMOB`, loader `0x76C890`): u16 `m_id` (a Pilot actor id), f32 `m_MinimumDelayToCheckToApplyToNavmesh`, f32 `m_MaxAllowedErrorBeforeApplyToNavmesh`, f32 `m_MinimumDelayToApplyExactPositionToNavmesh`, u32 `m_affectedLayerMask` (36 bytes) [V]. At AfterLoading it creates a Pilot actor with that id (EditorInterface vt+`0x28`) and pushes its object's matrix (vt+`0x3C`) [V]; navmeshes whose actor id matches ride it (`0x42B440` returns the actor's matrix). Four files: the Ravens Flat elevator (`GHE_Asc_Base_Motion_1.nmo`, id 31349, mask `0x41`: the two moving meshes of `BrickLane_CommonRavensFlat.nav` on layers 0 and 6) and three multiplayer puppets [V data].

## 5. The Safe House

| Level state | The master `.nav` | Layer 0 |
|---|---|---|
| `M01M02_*` | `5111458B` in `MSafeHouseRo_M01a_ActivateLights_LD` (752,176 bytes; layers 0, 6, 7) | 3,386 vertices, 3,216 triangles (5,067 m²), x −96.5…55.5, y −52.5…54.8, z 41.2…65.0: the room, the hub and the subway |
| `M03M04_*` | `DAD00B9D` in `MSafeHouseRo_M03_ResistHorde_LD` (layers 0 and 7) | the same layer-0 mesh (3,386 / 3,216) |
| `M09_*`, `M11_*`, `M15_*`, `M16_*`, `REVISIT` | `ADD11F5F`, `ADD11F90` (+ `ADD11FC1`, master too), `ADD1201F`, `ADD11B77`, `ADD12BC1` | the same layer-0 mesh; layers 6 and 7 differ |

The other Safe House worlds' `.nav` (`SafeHouse_Common`'s `ADD12BEF`, `MSafeHouse_Topo_LD`'s `5111271B`: 1,797 bytes, empty; `MSafeHouseSu_TopoSAS1_LD`'s `ADD112CB`: three small meshes owned by `DEC_SAS_Metro_SurfaceExit.obj`, not master) contribute nothing at run time [V data + 3.3]. The spawner the first zombie stage uses, `LD_Spawner_Scripted_Roaming_00` at (3.992, 2.135, 56.021), is on `5111458B`'s layer 0 [V].

## 6. Open questions

1. Pilot's post-load building (`0x42B590`, `0x42C5F0`, `0x40BBD0`), the triangles' mask byte and edge flags, and the mesh fields that are empty or constant in the data (`+0x118`, `+0x11C`, the lists).
2. Two master navs loaded together (the M11 Safe House state: `ADD11F90` and `ADD11FC1`, both master, with the same layer-0 triangles under different mesh ids) both stay registered, so layer 0 holds two copies of the mesh; which one a request's end lands on is NavMeshManager vt+`0xB8`'s choice [I: its tie-break isn't traced].
3. The registry entry's `0xFF` / `0xA` / 1 fields and the header flags `0x5`.
