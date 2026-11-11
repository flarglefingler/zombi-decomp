# Navmeshes (`.nav`, `.nmo`)

The zombies find their way on navmeshes built by **Pilot** (version 3.18.01), a navigation middleware linked into the exe: Recast-style generation in the editor, A* over triangles at run time. This page has the files, how they reach Pilot, which ones a level state ends up with, and what Pilot does with them when the gamecode asks for a path (3.2 to 3.5). The gamecode's side (`navigation::Interface`, the path requests, the links the doors and obstacles add) is in [../gameplay/zombies.md](../gameplay/zombies.md), Navigation; the engine's implementation in 3.6.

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

Shipped meshes [V data]: neighbour i shares the edge (vᵢ, vᵢ₊₁) (446,904 of 446,904 internal references), no reference to another mesh; counter-clockwise from +Z (209,777 of 209,782 triangles: 4 clockwise, 1 degenerate); a vertex's valence is the number of triangles using it (201,274 of 201,274); area type 0 ("Default Area") but 11 triangles of 1 ("Nemesis"); the mask byte 1, or 4 in two flat patches of the Tower of London (`ADD19DD8`, `ADD11AB7`). The traversal test (`0x413EDD`..`0x413F16`) makes a triangle impassable with edge-flag bit 3, compares the area type against an area mask (with edge-flag bit 4) and the mask byte against the caller's mask: a request's `AreaType` byte, the gamecode's +0x3C (3.2, 3.3) [V code].

## 3. At run time

### 3.1 Registration

1. **Start**: `navigation::Implementation` (constructor `0xB99A30`, vtable `0xD1242C`, the gamecode's interface) makes Pilot's `NavMeshManager` (`DAT_00DF8320`), `ActorManager` (`DAT_00DF831C`), `Pathfinder` (`DAT_00DF8318`), `GlobalNavLinksManager` (`DAT_00DF8314`) and a thread pool (`0x403980`), and builds the spatial partitioner around the origin, 1,500 m (`0x40AE10`) [V].
2. **Resource load** (`0x76A690`): each navmesh of the blob is created and registered at once; the ids go to the modifier's list (`+0x8C`) [V].
3. **AfterLoading** (vt+`0xC0` = `0x769160`, when the world loads: `0x60E2F0`): the owner reference resolved; the meshes placed by the owner's matrix, or the identity (EditorInterface vt+`0x3C`); then, **when `m_isMasterNavmesh` is 0**, every mesh without an actor is destroyed (EditorInterface vt+`0x20` = `0xB9EEF0` → `NavMeshManager::DestroyNavMesh`, `0x40B2F0`), its id remembered as "gone but valid" [V].
4. **Attach** (vt+`0xC4` = `0x7691C0`): the LyN navlinks added through EditorInterface vt+`0x60` (`0xB9EE40` → `0xB9A5F0`, the same descriptor the gamecode's links use), transformed by the owner's matrix; the dead ids pruned [V].
5. **Reinit** (vt+`0x1C` = `0x769410`) places again and sets the time slice; **destroy** (vt+`0x10` = `0x769320`) releases the meshes [V].

So a level state's navigation is the union of its worlds' **master** `.nav` meshes, plus any mesh attached to a moving actor [V mechanism].

**Owner placement (Nursery and glass room).** `0x769160` resolves the `.nav`'s owner reference, and `0x833CC0` reads that object's matrix before EditorInterface vt+`0x3C` / `0x58` places its meshes. Five shipped master `.nav` files name an owner; two have non-identity placements. `AFD08378` (`BrkLnNur_Topo_LD`'s `ProtoMap.nav`) owns `COL_Nursery_F1.obj` (`AFD04C98`, translation 37.7125, 202.6239, −6.5977). Its layer-0 blob box, x −214…23 / y −26…99, is *local* to that object: placed it becomes x −176…61 / y 177…302, on top of `BrickLane_CommonNursery`'s level geometry. The old host ignored the owner and stranded all four of this master file's layers near the origin, leaving the Nursery without its layer-0 zombie navigation. `81D0C268` (`Map_SasMapWorld.nav`) likewise owns `COL_Room_Verriere.obj` at (−298.624, 75.500, 8.750). The host now places each static mesh by its shipped owner's full matrix and transforms that file's LyN link endpoints with it. Baking the static mesh into world-space vertices instead of retaining Pilot's placement relationship is [I, T110]; the source matrix and load path are [V]. The five owner-bearing master files have no parented owner, and all 120 `.nav` owner references resolve in the shipped archives [V data]. `tools/check_nursery_gas.py` projects a point inside the Nursery onto its placed layer 0.

The full suite against the starting `1e2ef2bd` baseline changes 24 Palace cases. The 10 renders are `palace_armored_helmet`, `palace_spitter_body`, `palace_spitter_spit`, `zombie_floating_head`, `zombie_hair_band`, `zombie_hair_explosive`, `zombie_hair_nurse` and the three `zombie_jammer_ghost*` frames. The 14 text cases are `pistol_critical_jammer`, `player_ladder_unfold`, `streaming_palace_kitchen`, `zombie_sleeper_bat`, `zombie_sleeper_bat_getup`, `zombie_sleeper_shove`, `zombie_sleeper_walk`, `zombie_type_armored`, `zombie_type_armored_attack`, `zombie_type_armored_voice`, `zombie_type_jammer`, `zombie_type_jammer_death`, `zombie_type_spitter` and `zombie_types_palace`. The Palace layer-0 box was x −23…71 / y −88…45 near the origin; with `COL_Room_Verriere.obj`'s shipped matrix it is x −322…−227 / y −13…121, where the Palace geometry and navlinks lie. Most former `Navlink … Source not found` warnings in the kitchen trace disappear. The zombies can now acquire waypoints on that mesh, changing their paths, poses and sound/event order; their downstream random draws also differ. The other render and text cases match. This comparison establishes the consequence of owner placement, not a retail pose match for each changed zombie frame.

The Gas Station park's navigation was already present: `BrkLnGS_Topo_LD`'s master `AFD03DD7` has layer 0 over x −304…−56 / y 22…158, including the park's Square near (−140.1, 91.6). A projection there succeeds. The old live debug overlay kept the initial Safe House mesh after an area swap ([devconsole.md](../devconsole.md)); it could therefore make the park look unmeshed even when Pilot held its triangles. The park ambience was separately absent for the sound-field parser reason in [sound.md](sound.md), Sound fields.

**Script natives** of the class: `NAV_BuildNavmesh` (a no-op in the shipped exe) and `NAV_enableNavlink` (`0x833410` → `navigation::Interface` vt+`0x20`); the DLL calls neither [V].

A mesh gets the next index of `NavMeshManager` when its id is first seen (vt+`0x30` = `0x40CD50`); a triangle's id is `(mesh index << 16) | triangle`, and the triangles' neighbour references hold such ids (`0x4066A0`) [V]. EditorInterface vt+`0x10` (`0xBA0530`), which Attach asks, answers true for an id destroyed as above and for a mesh that exists and whose actor, if any, exists [V].

### 3.2 A path (the path object's compute, `0xBC4820`) [V]

The gamecode's request (`0x58` bytes, [../gameplay/zombies.md](../gameplay/zombies.md) 6.1) becomes Pilot's (`0xE0` bytes, constructor `0x4011D0`, filled by `0xBC4D90`): two **endpoints** (`0x50` bytes each, constructor `0x401510`; the field names are the navlink side's serializer's, `0x401620`):

| Endpoint field | Offset | Default (`0x401510`) | From the request |
|---|---|---|---|
| position | +0 | 0 | the start / the destination (w 0) |
| direction | +0x10 | (0, 0, −1) | −up (each lane's sign flipped) |
| `Surface` | +0x20 | −1 | +0x38 (1): tested against a mesh's kind (+0x11C, 1) |
| `Backlength` | +0x24 | 1.0 | — |
| `Length` | +0x28 | 2.0 | 2.0 |
| `Radius` | +0x2C | 0.5 | +0x34 |
| `NavlinkType` | +0x30 | −1 | (sign-extended +0x40 << 32) \| +0x44 |
| `NavLinkState` | +0x38 | −1 | (+0x48 << 16) \| 1 |
| `HintNavIndex` | +0x3C | −1 | the path object's last path's first / last triangle (+0x44 / +0x48, set after each compute by `0xBC5170`) |
| `MinHeight` | +0x40 | 0 | — |
| `Layer` | +0x44 | 0 | +0x3D |
| `PatchType` | +0x45 | 0xFF | 0 |
| `AreaType` | +0x46 | 0xFF | +0x3C (a mask the triangles' mask byte must share) |
| flags | +0x47 | 0x0C | — (bit 0 `RejectBackface`, bit 1 `InactiveMesh`, bits 2–3 `HintTriSide`) |

Then the request's +0xA0 = the gamecode's "partial" byte, +0xA1 = 1 (the start located whatever its triangle's area type and mask), +0xA4 a list of triangles to avoid (empty). `0xBC4060` would build a **cost filter** (`0xBD3620`) from the request's entries when the request's vt+4 says so; the DLL's request answers false (`0x1000B910`), so the Pathfinder's own filter (+8, vtable `0xD23E1C`) is used: its cost between two points and its estimate to the goal are both the straight 3D distance (`0x413CD0`), its goal the destination's triangle ([../known-bugs.md](../known-bugs.md) #44). The custom filter would multiply a step's distance by an area entry's factor when either triangle's mask byte shares its mask, and by each "zone" entry's own factor (`0xBD39C0`); its link-state entries price links (vt+0x10, `0xBD3D00`).

`Pathfinder` vt+0 (`0x4166F0`): both ends located (3.3; the start fails: 3, the destination: 4), the filter's goal set, the A\* run (3.4), its result mapped (the table at `0x4168AC`): reached → **0**, no path → **1** (with the partial flag, a partial path in the result), out of nodes → 7, a path that couldn't be built → 8. Then vt+0x14 (`0x4142C0`) turns the result's corridor into the points (3.5); the path object keeps them and their length, and "has a path" when there's a corridor and it converted.

### 3.3 Locating an end (`NavMeshManager` vt+`0xB8`, `0x40D810`) [V]

1. **The hint's mesh** first (`0x4111A0`): the mesh of the hint's high half, located on without the near search.
2. **The meshes near it** (`0x40F9B0` → the NavMeshOrganizer, `0x423590`): those of layer mask `1 << Layer` met by the endpoint's segment, `Backlength` behind it to `Length` ahead. Each is located on (`NavMesh` vt+`0x84`, below) with the near search; the hint's mesh, already tried, is only near-searched, and last (moved to the list's end). The nearest point a ray found and the nearest the near search found compete by their squared distance to the endpoint, the ray's winning ties. (The candidate's "inside" flag isn't reset between meshes, so a near point after another mesh's ray hit counts as inside.)
3. **On one mesh** (`0x428110`): the endpoint is moved `Backlength` back along its direction and its `Length` grown by as much (`0x42C8B0`, which skips a mesh whose kind shares no bit with `Surface`, or without triangles), so for a request the ray runs from 1 m above the point to 2 m below it.
   - **The ray** (`0x4286F0`): with a hint, its triangle (the hint's low half, taken as a triangle of whichever mesh is searched) then its three neighbours (`0x428800`, `0x428350`), the first hit kept, at any distance along the ray (`Length` isn't tested there: in a sweep of 3,000 paths with one path object, one start 4.85 m above a floor snapped down to it through the last path's hint). Otherwise the TrianglePartitioner's quadtree gives the triangles near the point (a square of half-size `Radius` when the direction is within 5° of vertical, `0x428970` → `0x44A2D0`), and each passable one (below) is hit-tested (`0x428C80`): a point that is one of its vertices is taken as it is (its distance along the ray left unset, so the point comes out at FLT_MAX along the ray: an edge case); otherwise a box test in XY when the direction is straight up or down (`0x434500`), then the ray against the triangle, projected on its plane's dominant axis (Badouel, `0x4078C0`; parallel within 1e-6 refused). The nearest hit within `Length` wins; a later one must be nearer by 1e-4. The point is the endpoint plus the direction times that distance.
   - **The near search** (`0x429260`, when the ray found nothing and the caller allows it): among the same candidates (or, without them, the quadtree's cells around the point, `0x429700` / `0x4297D0` / `0x429910`), the passable triangle at the smallest squared distance from the (moved) endpoint (`0x407B00`, Eberly's region test); the point is the nearest point of **its edges** (`0x434450`, not of its interior) moved toward its centre by half the way or 0.02 m, whichever is less (`0x429470`); it's kept when within `Radius` of the endpoint's segment (`0x4075D0`).
   - **Passable** (`0x428CB6`): edge-flag bit 3 clear; with bit 4, the area type within `PatchType` (`(area ^ p) & ~p` zero); the mask byte sharing a bit with `AreaType`.

The projection the gamecode asks for (the path object's +0x30, `0xBC45B0`) is this locate (`NavMeshManager` vt+`0xB4`, `0x40DCE0`) of its position with its layer, area mask and radius (5 m by default), the located point returned.

### 3.4 The A\* (`AStarWithFanning`, `0x418FB0`) [V]

A node is a triangle reached at a point, its **apex** (`0x60`-byte nodes from a pool of 2,000, in 128 buckets by the triangle's low 7 bits, `0x41A460`; out of nodes: code 3). g is the length of the way through the apexes, f = g + the straight distance from the apex to the goal. The start's node (the located start, never in the open list) is expanded at once (`0x434E60`): the edge the line to the goal leaves the start's triangle by (`0x434BE0`: the first of edges 0, 1, 2 it crosses, `0x413610`) is entered at the start's apex (at the crossing when the next triangle's mask byte differs); each other edge at its vertex on that edge (with no such edge, at its vertex nearer the goal in XY); a fresh node each. Then, until the open list is empty or something ends it, its head is taken and expanded (`0x4192D0`, `0x419830`): the goal's triangle → the corridor built from the parents (`0x41A220`), done; otherwise each of its three edges (`0x4355F0`), when the neighbour can be entered (`0x436CE0`: it exists, isn't avoided, isn't impassable, its area and mask allowed as in 3.3 but from the current triangle, and isn't the parent's triangle):

- the node's apex is a vertex of the edge (`0x436240`) → the neighbour keeps the apex, at the node's g and f (`0x436330`);
- the line from the apex to the goal crosses the edge (`0x413610`, in XY, ends included) → the neighbour keeps the apex (`0x4364D0`), or, where the mask byte changes, the apex moves to the crossing (`0x436620`);
- otherwise the apex moves to the edge's vertex with the smaller cost plus estimate (the second on a tie, `0x436880`).

A neighbour's existing node is updated only when the new f is lower by more than 0.001, or within it and with a parent shorter by more than one node; at a crossing the parent's f is compared, not the new one ([../known-bugs.md](../known-bugs.md) #45). A node that keeps its parent's apex goes to the **head** of the open list (`0x436FA0`; one already in it isn't moved, [../known-bugs.md](../known-bugs.md) #46); the others are inserted by f, before those of equal f (`0x436F10`). The goal is recognised when its node is taken: the straight crossings run depth first and the turns best first. No path: with the request's partial flag, the reached triangle whose centre is nearest the goal (squared; the first of equals, bucket by bucket) gives a corridor that ends at that centre (`0x4198F0`).

Navlinks are edges of the A\* too: after its three edges a triangle's node offers the links that leave its triangle (`0x435BE0`), and a link's node, when taken, reaches the far triangle (`0x4357E0`); 3.7.

### 3.5 The points (`Pathfinder` vt+`0x14`, `0x4142C0`) [V]

The located start is the first point; the corridor is cut at its point links, each run of triangles string-pulled from the last point to the next link's near end or the end (`0x417D40`), and a link gives its far end as the next run's start (`0x4165D0`, 3.7). Its **portals** (`0x418640`): the start, the edges between consecutive triangles (`NavMeshManager` vt+`0xCC`: the shared edge's two vertices in the first triangle's winding, `0x40E620`), the end; each carries the normal of the triangle before it (`NavMesh` vt+`0x74`: (v2 − v1) × (v0 − v1) normalised, `0x429C60`) and the triangle beyond it. **The funnel** (`0x415750`, the simple stupid funnel): an apex and two sides a and b; each portal's b is tested against the funnel about the apex portal's normal (`0x418540`: inside when strictly between the sides, within 1e-6 counting as outside): inside, b tightens; over side a, a's point is emitted and becomes the apex, and the scan restarts after its portal; then its a likewise (over side b, b's point). A side equal to the apex (within a squared 1.0000001e-6) always tightens; a point equal to the last one emitted isn't emitted again. The end is added unless the last point is it (within 1e-6, in the same triangle). Points carry the triangle beyond their portal. The length is the sum of the segments (`0x4181D0`).

The side tests are 3D, about the normal of the apex's triangle, so where the corridor climbs a slope from a tilted apex triangle the path's XY projection can cut a corner of the corridor slightly (on the Safe House's subway stairs, about 0.1 m past the edge from (−19.45, 6.24) to (−17.83, 3.29)) [V by running the engine's transcription].

### 3.6 In the engine

`engine/src/engine/navigation/nav` is LyN's NAV modifier (the file, `nav_file.cpp`; the world modifier with its AfterLoading and Attach, `modifier.cpp`; the `.nmo` reader, `nmob.cpp`, and its object modifier, `nmob/modifier.*`); `engine/src/engine/navigation/navigation` LyN's glue (`navigation::Implementation`, the gamecode's interface; the path object, `path.cpp`; `navigation::EditorImplementation`); `engine/src/engine/navigation/pilot` the middleware (the mesh and its locate, the manager, the A\*, its open list and node map, the Pathfinder and its corners, the links' registry), compiled without fused multiply-adds, in the exe's lane order (`pilot/vec4.h`). What isn't reproduced, [I] in the code ([../deviations.md](../deviations.md) T31): the quadtree and the mesh organizer (the triangles or meshes whose box meets the query stand in, in index order: only ties between equal hits can differ), segment navlinks (kind 1: none on layer 0), the RSQRTPS estimate, and the point–triangle distance's operation order. `zd_nav` loads a level state's `.nav` files and asks paths of the interface ([../engine.md](../engine.md)); `ZD_SHOW_NAVMESH` draws a layer and a path in ZOMBI.

**The Safe House subway** (`M01M02_SafeHouseSUBtoSafeHouseSAS1`) [V engine]: `5111458B`'s three meshes registered (layer 0: 3,216 triangles in 128 connected pieces, the largest of 1,146 holds the subway, the hub and the room), `ADD112CB`'s destroyed. From the roaming spawner (3.992, 2.135, 56.021) the start is triangle 1700 at z 55.55; to (−20, 8, 61.3) on the hub, up the stairs, 7 points and 29.698 m; to (−60, −5, 58.5) in the room, 123 triangles, 414 nodes, 17 points, 73.237 m. 200 random pairs in the largest piece: all reached.

### 3.7 Links [V]

**Made** (`navigation::Interface` vt+`0x10`, `0xB9A580` → `0xB9A5F0`; the `.nav`'s own LyN links come through EditorInterface vt+`0x60` to `0xB9A5F0` too): each end of the gamecode's descriptor ([../gameplay/zombies.md](../gameplay/zombies.md) 6.1, 6.2) becomes an endpoint with `0x401510`'s defaults (the ray from 1 m above to 2 m below, the 0.5 m near search, no hint, area and mask `0xFF`), its direction the normal reversed, its surface and the link's layer; the Pilot descriptor (`0x170` bytes, `0x401EE0`) takes the type (low word; high 0), the one-way flag, the client id (the descriptor's id) and the state 1 (enabled); `NavMeshManager` vt+`0x7C` (`0x40E910` → `0x433B90` → `0x433CB0`) locates both ends as a path's (3.3, with the near search) and fails on the first it can't find, logging `Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) Source not found` (or `Destination`); then the **Pilot id** (`0x40EB20`): the two meshes' indices over the CRC32 (`0x59EEB0`, seed 0) of a 78-byte key (`0x406370`, `0x406440`: the meshes, the four points × 100 truncated and sorted, the type, kind, one-way flag and layer). `GlobalNavLinksManager::add` (`0x41C150`) refuses an id it holds ("Link [...] already registered") but vt+`0x7C` returns true all the same ([../known-bugs.md](../known-bugs.md) #69); the interface keeps the client's layer (`+0x30`) and its id (`+8`).

**The record** (`NavLink`, `0x1D0` bytes, `0x437650`): the Pilot id, the type (low, high), the client id, the kind, the state (bit 0 enabled, the high 16 bits the gamecode's flags), the layer, `+0x25` bit 0 one-way and bit 1 active (set, and nothing in LyN clears it), and two sides {the located point in the mesh's frame, a second point (0 for kind 0), the endpoint, the triangle}. **The manager** (`0x41BD30`) keeps them by Pilot id (main map), by client id per layer (8 maps), and per mesh and triangle in two lists in registration order: all of a triangle's links, and its **departures**: side 0's triangle always, side 1's unless one-way, so a one-way link runs from side 0 to side 1 only. Removal by client (vt+`0x84`, `0x41C660`) erases each link from its lists keeping the others' order (`0x41D4A0`; "Links not found" for none). The interface's info, enable, state set and get read the client's first link and set every one (vt+`0x94`), as [../gameplay/zombies.md](../gameplay/zombies.md) 6.1 lists.

**Searched** (`0x435BE0`, after a triangle node's edges and the start node's): each departure of the node's triangle, in order, that is active, of a type the request allows (its `NavlinkType`, the actor's link types), with the state bits it needs, not one-way from side 1, whose far triangle's mesh exists, has the request's surface and is active, and whose far triangle isn't avoided. The far triangle's area, mask and impassable bit aren't tested, nor the link's layer ([../known-bugs.md](../known-bugs.md) #68). The link's node (one per Pilot id, bucketed by its low bits) is made or improved at the near end: g = the node's g + the way to the near point, f = g + the straight jump to the far point + the estimate from there (no fixed cost: the Pathfinder's filter, the request's cost entries never apply, #44); it goes into the open list by f. **A link node taken** (`0x4357E0`; its mesh is its first triangle ancestor's, `0x413D80`) reaches the far triangle at the far point: g + the jump, f = that + the estimate; an existing far node is tested against the link node's f (#66) and the far node's vertex id takes the departure mesh's index (#67). Its apex is a link's end (flag 2), so the edges after it don't test it against their vertices.

**The points** (`0x417D40`): a run of triangles ends at the next point link's near end, which the funnel emits with the link's Pilot id (E); the link gives its far end as a plain point on the far triangle (X, `0x4165D0`; "Navlink [...] not found" if it went), the next run's start. So a point link is two consecutive points, E and X, and the length counts the jump. The path object's point (`0xBC40E0`) marks E a link point (`+0x1C`), with the link type's high word (`+0x20`, 0 for every link `0xB9A5F0` makes) and, when that's 0, the client id (`+0x28`: the `Crossable_Gen`'s).

**Not traced** (no layer-0 link needs them, [../deviations.md](../deviations.md) T31): a segment link (kind 1, all 18 in the data on layer 7: `0x44CA90`'s sub-links, `0x418640`'s link portals, `0x416040`, `0x418BB0`), the pending map (`+0x48`, a link one of whose meshes is missing). Moving frames are applied as in §4.

**In the Safe House** [V engine]: the subway state's `Crossable_Gen`s make 102 links: on layer 0, 28 doors' (`0x200`), 18 obstacles (type 2), 13 climbs (4, one-way), 11 drops (8, one-way) and 2 of type `0x20` (one-way); 30 on the sound layer 7. Two of layer 7 aren't made, their source not on a layer-7 mesh (a door's sound link at (−36.09, 4.15, 60.91), a type-1 link at (−65.79, 19.82, 57.95)): the log's two "Source not found" lines. The roaming zombie sent after the player at (−10.5, −1.5) takes the obstacle link (type 2) between (−5.35, −1.52) and (−7.35, −1.52), and to the bathroom at (−11, −14.28) the door link of `GPE_Door_WoodSafehouse($DAD)_0` ([../gameplay/zombies.md](../gameplay/zombies.md) 6.2).

## 4. `.nmo`: moving navmeshes

An **object** modifier of class `0x51` ("Navmesh Mobile Obstacle", resource type 148 `NMOB`, loader `0x76C890`): u16 `m_id` (a Pilot actor id), f32 `m_MinimumDelayToCheckToApplyToNavmesh`, f32 `m_MaxAllowedErrorBeforeApplyToNavmesh`, f32 `m_MinimumDelayToApplyExactPositionToNavmesh`, u32 `m_affectedLayerMask` (36 bytes) [V]. At AfterLoading it creates a Pilot actor with that id (EditorInterface vt+`0x28`) and pushes its object's matrix (vt+`0x3C`) [V]; navmeshes whose actor id matches ride it (`0x42B440` returns the actor's matrix). Four files: the Ravens Flat elevator (`GHE_Asc_Base_Motion_1.nmo`, id 31349, mask `0x41`: the two moving meshes of `BrickLane_CommonRavensFlat.nav` on layers 0 and 6) and three multiplayer puppets [V data].

**Actor lifecycle and frames (2026-11-05).** Pilot's ActorManager (`0x403980`, singleton `DF831C`, vtable `D23B78`) registers an id once (`0x413A60`, duplicate refused), looks it up (`0x413A20` / `0x4139D0`) and removes it (`0x413BA0`). NMOB's AfterLoading/reinit (`0x76C700`, `0x76BFC0`) registers through `0xB9FB10`; its owner-matrix callback (`0x76BE80` → `0x76CA70` → `0x76C5B0`) immediately places that actor through `0xB9FAD0` → `0xBC5700` → `0x405210`. Destruction removes it (`0x76BE20` → `0xBA0290`). Modifier deactivation (`0x76BEA0`) stops the delayed obstacle update, but keeps the registered actor. The component's active query (`0x833FA0`) tests its affected-layer mask, modifier apply and owner control bit 8. Copies get a new id from CRT `rand()` (`0x76C630` → `0x76C080`); the host uses its CRT draw [I, T31].

The mesh's frame (`0x42ADE0`, inspected in disassembly) starts with the actor's matrix (`0x42B440`), or identity without an actor; kinds 2/4 compose the stored mesh matrix after it, kind 1 uses the actor alone. Moving vertices stay local. Locating an endpoint applies the backlength first, then the inverse frame to its point/direction (`0x42C8B0`); the result returns through the frame (`0x428110`). The A* keeps apexes both local/world (`0x436620`, `0x436880`) and remaps its goal on a mesh change (`0x41A320`). Point-link costs transform each side through its own frame (`0x435BE0`, `0x4357E0`); funnel portals retain local points alongside world points/normals (`0x418640`). ABI points are transformed when read (`0x405460`, `0xBC40E0`), including the mesh's up vector and actor flag. The nav debug mesh also follows the live frame.

**Ravens Flat [V engine].** `ADD1306E GHE_Asc_Base_Motion_0.obj` owns actor 31349. Its two kind-1 meshes (`98B4310EE17BACB4`, layer 6; `74EAB8F147DD6C43`, layer 0) pass `0xBA0530`'s actor-exists check once the actor registers. `nav_moving_lift` exercises real call/lift interactions: triangle projections and ABI path points follow the lift's 24 m rise. Shaft zombies play a drop (512 or 514, a random variant) and landing 515, then ride the car. Area exit/return removes and restores the actor and both meshes.

**Remaining boundary [I, T31].** The host defers NAV Attach to the first frame after selective loading has registered NMOBs; the EXE completes both during world loading. The organizer uses candidate AABBs (eight transformed corners for movers), rather than Pilot's trees.

**Delayed refresh audit (2026-11-05) [V].** `0x76BFC0` asks EditorInterface vt+0x30 (`0xB9F440`) whether meshes ride the actor; only those actors take the exact-placement branch of `0x76CA70`. Its second branch (`0x76CC10`) is gated by registration and activity. It uses the high-resolution wall clock (`0x462670`, QueryPerformanceCounter; native steady clock here), with both delay comparisons strictly `>`: after `minimumDelayToCheck`, compare the latest owner matrix to the second stored matrix at +0x88. `0x76C090` compares the 3x3 basis, translation and basis-w lanes to `maxAllowedError`, excluding the homogeneous bottom-right value. Above the error, publish immediately. Within it, wait until `minimumDelayToApply`, then publish only if the exact matrix differs (`0x75D7B0`). Even an unchanged exact check advances that second clock. `0x76C850` resets both clocks to zero on reinit.

**This is not triangle carving.** Both publication paths call `0xB9FAD0` → `0xBC5700` → `0x405210`: store the actor frame, then `0x40C950` collects meshes with that actor id (`0x4125A0`) and calls `0x40CAC0` on each. That removes its old organizer entry (`0x423470`) and reinserts its new one (`0x423340`). The loop at `0x40CA25` is present in disassembly even though Ghidra incorrectly eliminates it as unreachable in its C output. No triangle edit occurs on this path. The host's live transformed candidate bounds remain its explicit T31 replacement for the spatial tree; no new obstacle-cutting system is warranted by this trace. The other NMOB callbacks supply its cached object bounds (`0x833E10`, `0xBC55F0` → `0x405600`) and current center (`0x833F40`).

`nav_nmob_delay` checks strict delay/error boundaries, deferred small movement, immediate large movement, unchanged-clock advancement, rotation and reset. `nav_moving_lift` covers moving meshes and area return; `nav_check`, `nav_paths` and `nav_sweep` cover static navigation.

## 5. The Safe House

| Level state | The master `.nav` | Layer 0 |
|---|---|---|
| `M01M02_*` | `5111458B` in `MSafeHouseRo_M01a_ActivateLights_LD` (752,176 bytes; layers 0, 6, 7) | 3,386 vertices, 3,216 triangles (5,067 m²), x −96.5…55.5, y −52.5…54.8, z 41.2…65.0: the room, the hub and the subway |
| `M03M04_*` | `DAD00B9D` in `MSafeHouseRo_M03_ResistHorde_LD` (layers 0 and 7) | the same layer-0 mesh (3,386 / 3,216) |
| `M09_*`, `M11_*`, `M15_*`, `M16_*`, `REVISIT` | `ADD11F5F`, `ADD11F90` (+ `ADD11FC1`, master too), `ADD1201F`, `ADD11B77`, `ADD12BC1` | the same layer-0 mesh; layers 6 and 7 differ |

The other Safe House worlds' `.nav` (`SafeHouse_Common`'s `ADD12BEF`, `MSafeHouse_Topo_LD`'s `5111271B`: 1,797 bytes, empty; `MSafeHouseSu_TopoSAS1_LD`'s `ADD112CB`: three small meshes owned by `DEC_SAS_Metro_SurfaceExit.obj`, not master) contribute nothing at run time [V data + 3.3]. The spawner the first zombie stage uses, `LD_Spawner_Scripted_Roaming_00` at (3.992, 2.135, 56.021), is on `5111458B`'s layer 0 [V].

## 6. Open questions

1. Pilot's post-load building (`0x42B590`, `0x42C5F0`, `0x40BBD0`: the TrianglePartitioner's quadtree among it), the triangles' mask byte (what sets the 4s, what the gamecode's masks mean) and edge flags, and the mesh fields that are empty or constant in the data (`+0x118`, `+0x11C`, the lists). These only build the structures T31 (1) replaces and name flags the data already carries; the one observable of the trees, the order of equal hits, is settled for the shipped pair in 6.3 and is the engine's index order otherwise. Not transcribed (2026-11-11 audit, NAV-03 / NAV-05 / NAV-06): the octree and its walk, the owner-placed meshes' live relation (the five owners are static: T110), NAV Attach's one-frame deferral, the missing-mesh pending map (no layer-0 link needs it) and the NMOB copies' CRT ids (T31 (3)); no shipped file reaches a different result.
2. Segment links (`0x44CA90`, `0x416040`'s crossing points, `0x418BB0`'s frames) and the id key's byte order (`0x406440`).
3. Two master navs loaded together (the M11 Safe House state: `ADD11F90` and `ADD11FC1`, both master, with the same layer-0 triangles under different mesh ids) both stay registered, so layer 0 holds two copies of the mesh. **Traced 2026-11-11 (which copy a request lands on)**: the candidates come from the NavMeshOrganizer (`0x423590` → `0x4236F0` / `0x424230` / `0x424340`), whose meshes are put in by `0x423340`: a mesh with an actor id sits in a flat list (+0x44, count +0x40), every other one in a loose octree (`0x4233C0` → `0x424BD0`: the node whose box holds the mesh's, children made on demand, **the mesh appended to the node's item array**, `items[count++] = mesh`, count +0x48). Two copies with the same box land in the same node in the order they were registered, the query reads a node's items in array order, and the locate keeps the first of equal hits (a later mesh's must be nearer: 3.3, the ray's win on a tie), so **the first-registered copy (`ADD11F90`, the world list's order) always answers** and the engine's index-ordered candidates give the same. The order between meshes of different nodes (a loose octree's walk) is the engine's index order [I, T31 (1)]: it can differ only for two meshes of one layer whose hits tie, which only the duplicated pair does.
4. The registry entry's `0xFF` / `0xA` / 1 fields and the header flags `0x5`.
