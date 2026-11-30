# Physics and collision (COB, DYN, ZDE; MOTION)

How ZOMBI collides and moves things. The rigid-body engine (MOTION) has its own pages, [motion.md](motion.md) (the format, the engine's layer and ragdolls) and [motion_library.md](motion_library.md) (its in-house library); the player controller that drives DYN, the torch and the player's sounds are in [../player.md](../player.md). The appendix at the end has the collision queries (ray natives, `physics::Interface`), the full game-material tables and the ZDE zones in more detail.

**Conventions**
- **[V]** means checked against code, bytes or data. **[I]** means inferred.
- Addresses are ZOMBI.exe unless they start with `0x10…`, which is Rabbids.win32.f.dll.
- "JD4:" marks names taken from `LynWiiRetail.elf` (names and structure only). Names we propose for the exe's unnamed functions are prefixed `zd_` in these tables (not applied to the Ghidra database); the C++ symbols have no prefix ([../names.csv](../names.csv)).

## Summary

1. **ZOMBI has three separate collision systems.** [V]
   - **COB + DYN is the character collision.** It comes from Jade (JD4: `COB_*.cpp`, `DYN_*.cpp`).
     - A **DYN** (`.dyn`, object role 21) is a set of spheres, boxes or ellipsoids called "ZDM". Every frame they are swept against **COB** meshes (`.coi`, role 20).
     - A COB is an ordinary `.geo` with face normals, per-triangle game-material ids and an octree. It sits in a sweep-and-prune broadphase.
     - The player walks with this system only.
   - **MOTION is the rigid-body engine** (`.mtn`, role 68; 18,780 files).
     - It runs "Physics Main World": dynamic-tree broadphase, narrow phase, island manager, gravity **−20 m/s²**, 2 substeps of min(dt, 1/15).
     - It holds physics props, ragdolls, the player's capsule and "repulsive zone", and the gamecode's ray, sweep and overlap queries through the C++ `physics::Interface`.
     - **All 108 `MOTION_*` script natives are empty stubs on PC** (0x829D80). The DLL never calls them.
   - **ZDE** (`.zde`, role 19) are trigger zones. They are phantom bodies in "Physics Zde World", tested with `ZDE_Overlap*`.
2. **The Safe House floor and walls the player walks on are 30 COB meshes**, most of them hand-made proxies:
   - `DEC_MAP_SafeHouse_MC_Home`: 2,400 triangles, octree of 733 nodes;
   - `…_MC_Home_Inside`: 809 triangles;
   - `…_occluder01`–`13`;
   - `…_MC_Home_crossablepart`, which the player crosses;
   - the loot cabinets and racks, one door, and 6 steel racks in the LA world.

   The other doors, and the subway, are COBs in **`SafeHouse_Common` (ADD09BF6)**, which `--map` doesn't load. No Safe House COB has a layer-0 list (`.gml`), so every contact uses the static default material: slide 1, bounce 0. Three `DEC_TOPO_Subway_*` COBs in `SafeHouse_Common` name `GMat_Sound.gms` for the sound layer [V: engine, 10].
3. **The player's body is a `rabbids::HumanPuppetFPS`** (kit world F6000AA9). In the story mode it's the survivor model with `Player_Fixed_Part_First`'s modifiers copied in (`0x102BC930`), so its DYN is `Puppet_HM_First($38D)_0.dyn` (the head and torso spheres wall-only, flags 0 / 4 / 4) and its values come from `Puppet_HM_First($38D)_1.reflx` (walk 3.0, run 4.9 m/s), not `Puppet_HM_First`'s (3.1 / 5.5); see [../player.md](../player.md), Objects. The sphere sizes are the same. Its DYN is three spheres on the local Z axis, with the origin at the feet:

   | Sphere | Radius | Centre |
   |---|---|---|
   | feet | 0.40 | z 0.40 |
   | head | 0.35 | z 1.40 |
   | middle | 0.35 | z 0.90 |

   Every frame the gamecode `rabbids::Steering` (0x1027FB50) pushes these designer values into the DYN (from `.rflxi` class defaults plus `.reflx` instance overrides):

   | Parameter | Value |
   |---|---|
   | friction | **(10, 10, 1)** |
   | gravity | **(0, 0, −9.81)** |
   | mass | 1 |
   | max step | **0.3 m** |
   | floor angle | **47°**, so WallCosAngle = 0.682 |
   | friction model | min speed 0.1, min traction 0.1, time to stop 1 s |
   | max collision iterations | 10 |
   | speed | the wanted velocity, set directly |
   | traction | friction × wanted velocity |

4. **The motion is integrated exactly and runs once per frame.**
   - Force F = m·g + traction, with per-axis linear drag k.
   - Speed: v(t) = F/k + (v0 − F/k)·e^(−kt/m). Position uses the exact integral of that.
   - It runs once per rendered frame with the frame dt (at most 1/6 s), in the modifier "apply pass".
5. **Collision is swept and repeated up to 10 times a frame.**
   - Each sphere is swept from the old to the new position against every candidate COB triangle, with a 1 mm skin. The earliest contact wins.
   - The velocity then keeps its tangential part × slide and its normal part × bounce, with a friction-model fade when slow on the ground. The move continues with the time left.
   - A contact is ground when |up·n| ≥ WallCosAngle, otherwise it is a wall.
   - A wall whose top (found by walking the mesh surface) is less than MaxStep above the sphere's bottom is ignored. The sphere then meets the front edge of the step's top face, and an edge of an up-facing face pushes the sphere up along that face's normal until it clears the edge (code 667): that is how steps are climbed [V: code, and the engine climbs the Safe House's 0.19 m curb and stops at its 0.37 m box].
   - The swept test is Wild Magic 2's moving sphere against triangle, which LyN extended [V].

The engine implements all of this (`cob/`, `dyn/`, `mth/`; [../engine.md](../engine.md), Physics); what it checked is in section 10, Verified in the engine.

## 1. Resources and how an object links to its collision

| Ext | Tag / ver | Role | Loader | Contents |
|---|---|---|---|---|
| `.coi` | COB 27 | 20 | 0x74CF40 (requested by 0x74CEF0) [V] | Collision object: `.geo` + 2 material lists + type + crossable |
| `.dyn` | DYN 4 | 21 | 0x7B8770 (not a Ghidra function; requested by 0x7B8720) [V] | Character dynamics |
| `.geo` | VISU | — | `zd_VISU_LoadCallback` 0x54ABC0 → `zd_K3D_geometric_Load` 0x528190 [V] | Mesh; the same class as render meshes |
| `.gml` / `.gms` | GML_ 2 | — | 0x736F70 [V] | Game-material list; `GMat_Sound.gms` is a GML_ too |
| `.mtn` | MOTI 56 | 68 | 0x7C8320 [V] | MOTION physics object (§4) |
| `.zde` | ZDE 7 | 19 | 0x80B220 [V] | Zone (§3.3) |
| `.tbl` / `.shp` | TBL 0 / SHP_ 9 | 7 | 0x73B780 / 0x73BB40 [V] | **Not physics**: the character outfit and part tables |

The object's reference-table roles map to the modifier `u16Type` in each file's header [V: headers of all Safe House and kit files]. Collision-only objects (`DEC_MAP_*`, `COL_*`) carry a `.coi` and usually a `.mtn`, but no `.vii`.

### 1.1 Modifier header: 18 bytes, read by 0x6ECC80 [V]

| Off | Type | Label |
|---|---|---|
| 0 | u32 | `magicnum` 0xC0DEC0DE |
| 4 | u16 | `mu16_MDF_Version`, 4 (if 3, 2 extra bytes follow) → mdf+8 |
| 6 | u32 | `mu32_Flags` → mdf+0xC (the loader ORs in 2 and 8) |
| 10 | u16 | `u16Type`: class and role (COB 0x14, DYN 0x15, ZDE 0x13, MOTI 0x44, TBL 7) → mdf+0x10 |
| 12 | u16 | `mu16_ID` → mdf+0x14 |
| 14 | u32 | prefab-original modifier key (reference flags 0x10000001) |

The resource version (file header +0x18) goes to mdf+0xA and controls which fields follow.

### 1.2 `.coi` (COB v27) [V: loader 0x74CF40; all 2,029 unique files]

After the header:

| # | Type | Field | Mem |
|---|---|---|---|
| — | 4 bytes | skipped only if 1 ≤ v ≤ 0x1A | |
| 1 | u32 key | collision `.geo` | cob+0x30 |
| 2 | u32 key | layer-0 material list `.gml` (0 = none) | cob+0x34 |
| 3 | u32 key | layer-1 list (v ≥ 3), in practice `GMat_Sound.gms` 0x08026C4F | cob+0x38 |
| 4 | u16 | `mu16_Cob_Type` (v ≥ 2) | cob+0x3C |
| 5 | u32 | `mu32_Crossable` (v ≥ 0x1A) | cob+0x40 |

Then:
- `0x7B1E90(type)` stores the type. Type 1 also drops the COB's broadphase reference, so DYN never finds it.
- For 4 ≤ v ≤ 0x1A, `0x7B1D60` reads and discards legacy navmesh data. This is where the ElemData, TriangleData, StaticWall, CrossableWall and Link labels come from. Shipped files never have it.
- A null key is 0.

The COB class is 0x50 bytes: constructor 0x6B3C40, vtable 0xC9AE48, create 0x6B9FF0; +0x20 owner, +0x2C broadphase reference. (The 0x320-byte class at 0x74D300 is DYN.)

Game data: all 2,029 files are v27 and type 0. Crossable is 0x2 in 2 files and 0 in the rest. 36 files have `GMat_LD_Basic.gml` in the layer-0 slot, and 300 have `GMat_Sound.gms` in the layer-1 slot.

### 1.3 The collision `.geo` (a `K3D_geometric`) [V: loader 0x528190; users 0x7BB470, 0x7BA650, 0x512940]

- **Points**: geo+0x30, 12 B each, count at +0x2C.
- **Elements**: geo+0x6C, 0x1C B each, count at +0x68. Each has:
  - +0 triangle count;
  - +4 u16 visual material id;
  - +6 flags;
  - +8 triangles, 30 B each (15 × u16; the first three are the point indices);
  - +0xC face normals, 12 B per triangle, present on disk when the mesh flags have 0x4000.

  The face normals equal normalize((B−A)×(C−A)) on 2,398 of the 2,400 `MC_Home` triangles, with 0 flipped.
- **Per-triangle material ids** (geo+0x8C) follow the CPU mesh and its per-point streams:
  1. u32 list terminated by −1 (geometry modifiers);
  2. u32 flag (a 400-byte normal-blend block when nonzero);
  3. u32 → geo+0xC0, then 4 skipped bytes;
  4. **u32 present**, then per element: u32 n and n × {u16 layer0, u16 layer1}.

  Checked on `MC_Home` and `occluder01`: all ids are 0/0. `0x511E00(layer, elem, tri)` returns the id.
- **Octree** (geo+0x84, JD4 `K3D_geometric_Octree`): stored after the GPU data (mesh v ≥ 0x20) as a u16 node count and the nodes (0x52AF40):
  - a vec3 min and vec3 max;
  - per node, u8 qmin[3], u8 qmax[3] and u16 info. `info & 3`: 0 = leaf holding lists of {elem, n, tris}; 1, 2 or 3 = 2, 4 or 8 children.

  The counts: `MC_Home` 733 nodes, `_Inside` 251; the small meshes have none and are brute-forced.

  A node's box corner is `(max − min) · (q · (1/255)) + min` per axis, with 1/255 the float `0x3B808081` (0x5121C0 multiplies the byte by it first) [V]. The loader reads the octree after the GPU part whether or not the mesh has GPU buffers; collision meshes have none (the vertex-buffer and index-block flags are 0), and the engine reads through to the octree either way [V: 83 Safe House COBs, 3,072 nodes].
- **Face normals** are snapped in place by the DYN the first time it tests a triangle: components below 1e-5 become 0 (0x7BA650) [V].
- **Edge adjacency** (geo+0x88) is built at run time (0x52A5D0) [V]: for each triangle and each edge k (its points k and (k+1) % 3), a record `{u32 triangle[3], u16 element[3], u32, u32}` (0x1C bytes) names the neighbour across it: every point keeps the list of the corners that use it, in element and triangle order, and the edge takes the **last** other triangle in its first point's list that has the second point too (a later match overwrites an earlier one). The mesh reaper walks it (2.4, Max step).

### 1.4 Game materials: `.gml` / `.gms` (GML_ v2) [V: 0x736F70]

The file is `u32 count`, then count × 0x70-byte records on disk. In memory each record is 0x2C bytes, in file order (the loader doesn't sort them), and found by a binary search on the id (0x737480), which expects the file sorted [V].

| Disk | Type | Label | Mem |
|---|---|---|---|
| 0x00 | u32 | `m_id` | +0x00 |
| 0x04 | f32 | `m_slideFactor` (DYN) | +0x24 |
| 0x08 | f32 | `m_bounceFactor` (DYN) | +0x28 |
| 0x0C | u32 | `m_soundId` | +0x04 |
| 0x10/0x14 | u32 | `m_param1`, `m_param2` | +0x08, +0x0C |
| 0x18 | u32 | `m_crossable` (mask) | +0x10 |
| 0x1C/0x20 | f32 | `m_friction`, `m_restitution` (MOTION) | +0x14, +0x18 |
| 0x24 | u32 | `m_queriesFlags` | +0x1C |
| 0x28 | char[0x40] | name (skipped) | |
| 0x68/0x6C | u32 | editor flags, colour (skipped) | |

- In memory, +0x20 holds the physics-library material (0x736EE0 → `physics::Interface` vt+0x78).
- Version 0 files force slide 1, bounce 0.
- **When the lookup misses** (null list, id −1, or an id not in the list), the result is the static `DAT_00D33B78`: id −1, slide **1.0**, bounce 0, everything else 0 [V bytes].
- `GMAT_DefaultLibrary` in `default.cfg` = `GMat_LD_Basic.gml` (0x08025E1E), 29 materials [V]:

  | Id | Name | Crossable | Slide | Friction / restitution |
  |---|---|---|---|---|
  | 0 | Beton | 0 | 1 | 1 / 0.1 |
  | 1 | Player Only Crossable | **0x40000000** | 1 | |
  | 2 | NPC Only Crossable | **0x80000000** | 1 | |
  | 5 | Slide | 0 | 0.8 | |
  | 9–13, 19–21, 23–34 | "Physics …" and similar | 0 | 0 | e.g. Physics default 1 / 0.2 |
  | 15 | Death | 0 | 1 | |
  | 16 | Climb Allowed | 0 | 1 | |

  Sound id equals id.
- `GMat_Sound.gms` holds 54 surface names (Generic, Dirt, Gravel, Concrete, Metal_*, Wood_*, Water_*, Carpet …). Its sound id equals its id, except Ladder (→60) and Flesh (→41). The full tables are in the appendix, A.1.8.

### 1.5 `.dyn` (DYN v4) [V: loader 0x7B8770; all 11 game files parse to the last byte]

After the header:

| # | Type | Label | Mem |
|---|---|---|---|
| 1 | 4 bytes | skipped (v ≥ 1) | |
| 2 | u8 | `mu8_RecCount`: max collision iterations | +0x30C |
| 3 | 16 bytes | skipped | |
| 4 | f32 | `mf32_WallCosAngle` | +0x2B8 |
| 5 | f32 | `mf32_MaxStep` (v ≥ 2) | +0x2B4 |
| 6 | 8 bytes | skipped | |
| 7 | u32 | `NumShapes` (v ≥ 3; before that, exactly one shape) | +0x2A4 |
| 8 | ×n | u8 type, u8 `u8_ZDMFlags`, then the shape | +0x2A8, 0x28 B each |
| 9 | u32 | `mb_ControlZSpeedAfterWallCollision` (v ≥ 4) | +0x2C0 |

**Shape types**:
- 0 sphere (0x548850): f32 radius, vec3 `t_Center`, 4 skipped bytes. In memory the centre is at +4 and the radius at +0x10.
- 1 box (0x548740): vec3 `t_Min`, vec3 `t_Max`, vec3 `t_Center`, 4 skipped bytes.
- 2 ellipsoid (0x7B8E60): vec3 `t_Radius`, vec3 `t_Center`, u32 `u32_Flags`.

**ZDM flags** [V]:
- 1: don't scale the radius by the object's scale;
- 2: disabled (skipped everywhere);
- 4: wall-only (a floor-like contact is dropped).

Shape coordinates are object-local, with the origin at the feet.

**DYN constructor defaults** (0x74D300, 0x320 B, vtable 0xCA3BF0) [V]:
- mass +0x2C4 = 1;
- gravity +0x2E4 = (0, 0, −9.81);
- WallCos 0.5, MaxStep 0, RecCount 5;
- TimeToStop +0x2D0 = 1;
- everything else 0.

| File | Rec | WallCos | MaxStep | Shapes (type·flags z r) | ZCtl |
|---|---|---|---|---|---|
| **Puppet_HM_First.dyn** 0xA8D00499 | 10 | 0.8192 | 0.3 | s·0 0.40 0.40; s·0 1.40 0.35; s·0 0.90 0.35 | 1 |
| Puppet_HM_First($38D)_0.dyn (on `Player_Fixed_Part_First`) | 10 | 0.8192 | 0.3 | as above, flags 0/**4**/**4** | 1 |
| Puppet_Daren_Third.dyn | 5 | 0.8192 | 0.3 | s·2 0.5 0.5 | 0 |
| Zombie_puppet.dyn | 5 | 0.6971 | 0.3 | s·1 0.5 0.5 | 1 |
| Fixed_Part.dyn | 5 | 0.6971 | 0.3 | s·3 0.5 0.5; s·6 1.35 0.35 | 1 |
| PJ_FPS_AnnexeDyn_0.dyn | 5 | 0.5 | 0 | s·0 0.5 0.5 | 0 |

### 1.6 Where the gamecode's tuning numbers come from

The player's physics values live in reflection data (`.rflxi` class defaults, `.reflx` instance overrides): format and name hash in [reflection.md](reflection.md). For example, `rabbids::Steering` hashes to `0xC2EA4284`, the class id used at `0x1027D810`.

### 1.7 The Safe House collision set [V: the worlds' objects and their files]

| World | COB objects | Geometry |
|---|---|---|
| LA `ADD0ED19` | 6 `PFB_Pr_BrL_Sta_Fur_SteelRack*` | 10-triangle proxy geos |
| LD `ADD10603` | `DEC_MAP_SafeHouse_MC_Home` (0x5111421E) | pos (−60.02, 7.09, 62.05) |
| | `…_MC_Home_Inside` (0x51114A03) | |
| | `…_occluder01–13` | |
| | `…_crossablepart` (0xDAD037A9, **crossable 0x2**) | |
| | `GPE_Loot_*` ×6 | |
| | `GPE_Door_MetalClassicBlue($DAD)_0` | |
| Common `ADD09BF6` | 53 COB objects: every `GPE_Door_Wood*` and `GPE_Door_Metal*`, shutter doors, `DEC_TOPO_Subway_*`, `COL_SAS_*`, shelves, `MountedWeaponM2` | |

In the LA world, the render-mesh `.mtn` bodies (group 7) only matter to projectiles and gamecode rays. The player never touches them.

## 2. DYN: the character controller

### 2.1 Runtime fields (0x320 B) [V: natives 0x7B2180–0x7B69D0, 0x7BEC80]

| Off | Field | Script access |
|---|---|---|
| +0x20 | owner object | |
| +0x2C | broadphase (SnP) reference | |
| +0x30 / +0x34 / +0x3C | reports (0xE8 B each), count, capacity (grows by 10, 0x74FFA0) | |
| +0x38 | first report of this pass | |
| +0x40 | bit 1 wall, bit 2 ground | `DYN_HasWallReport` / `DYN_HasGroundReport` |
| +0x44 / +0x48 / +0x4C | first and last kept report, kept count (linked through report+0xE4) | |
| +0x50 / +0x54 | current / old transform during a sweep | |
| +0x58..+0xA4 | per-shape sweep scratch; +0xA4 = the COB being tested | |
| +0x1C8 | inverse of that COB's matrix | |
| +0x2A4 / +0x2A8 | ZDM count / array | `DYN_ZDM*` |
| +0x2B4 | MaxStep | `DYN_MaxStepSet` |
| +0x2B8 | WallCosAngle | `DYN_WallCosAngleSet` 0x7B5510 |
| +0x2BC | crossable mask | `DYN_CrossableSet(set, clear)` 0x7B2460 |
| +0x2C0 | ControlZSpeedAfterWallCollision | |
| +0x2C4 | mass | `DYN_MassSet` |
| +0x2C8 / +0x2CC / +0x2D0 / +0x2D4 | friction model: MinSpeed, MinTraction, TimeToStop, timer | `DYN_FrictionModel_*Set` |
| +0x2D8 | friction k (vec3) | `DYN_FrictionSet` |
| +0x2E4 | gravity (vec3) | `DYN_GravitySet` |
| +0x2F0 | traction (vec3) | `DYN_TractionSet` |
| +0x2FC | speed (vec3) | `DYN_SpeedSet/Get` |
| +0x308 | flags | `DYN_FlagsSet(set, clear)` |
| +0x30C | RecCount | `DYN_MaxRecSet` |
| +0x310 | ground latch: a ground report was taken in this apply (cleared at its start; while clear, each pass puts the start rotation back) [V] | |

The script natives take 64-bit integers: each int argument is two dwords.

**Flags at +0x308** (bits [V], meanings [I]):

| Bit | Meaning |
|---|---|
| 1 | kinematic: pos += v·dt |
| 2 | integrate in the object's local frame (nothing sets it: the files carry no flags and the DLL's two `DYN_FlagsSet` calls set 0x40 and 0x200; not implemented) |
| 8 | skip the rest and tiny-move checks; set by `OBJ_PosSetCut` (`0x6D0730`) and never cleared, so a puppet placed once keeps it: its `moveLen` (`local_30`, filled by the tiny-move loop) stays 0 and the remaining time isn't reduced after a contact |
| 0x10 | resting (output) |
| 0x20 | on ground (output) |
| 0x40 | always collide |
| 0x100 | integrate z only |
| 0x200 | stop when the move reverses |
| 0x10000000 | iterations exhausted (output) |

### 2.2 Scheduling [V]

The frame is 0x603290. In order:

1. TIME (0x469930): dt = wall-clock delta, clamped to ≤ 0.1666661 s; 1/60 on the first frame.
2. **The object pass** (0x601010): the active objects by apply rank (`mu8_ApplyPrio`, 64 ranks), and for each 0x63D530 applies its components in list order: vt+0x38, unless the component has flag 0x800, which queues it for the apply pass instead. The DYN's is 0x74DA20 → **0x7BEC80** (JD4 `DYN::Apply` → `BasicApply`); the AI's runs the gamecode's update; the action kit's (0x805DE0) the animation.
3. **Apply pass (0x601280)**: vt+0x38 on the components 0x63D530 queued (flag 0x800). Component flags are the file's `mu32_Flags` | 0xA (0x6ECC80), and none of the 8,548 `.dyn`, `.ai` and `.aci` files has 0x800, so the DYN applies in step 2, at its place among the object's components.
4. Passes 6 and 3.
5. **Old position := current** (0x610BE0).
6. **Physics worlds step** (0x647E00).

The apply pass can sub-step: the step length is `SCR_ApplyPassDT` (world+0x4224, default 0) and the step count is capped by `SCR_ApplyPassMaxSteps` (world+0x422C, default 4). Both are read in 0x600630, and **`default.cfg` sets neither**.

The player object's control flags (0x2400DC3) include 0x100 ("keep old transform", read through 0x633B20; `0x102BC930` turns it on with `OBJ_ControlOldPosSet`). The player's puppet applies its DYN first, then its AI (which turns it), then its action kit, whose callback runs the steering that sets the DYN's speed for the next frame ([player.md](../player.md), Objects and frame order). The turn survives because the old transform (step 5) is taken after it: a ground contact puts the old transform's rotation back (2.4).

### 2.3 `DYN::BasicApply` (0x7BEC80) [V: decompile, checked against the disassembly]

The engine's `dyn::Dyn::apply` follows it line by line. In the exe's names (`cur` = the object's transform, obj+0x74; `old` = its old transform, 0x633B20):

```
latch(+0x310) = 0 ; save the report state (count, flags, first, kept list)
startCur = cur ; startOld = old ; v0 = speed
rep0 = Collide(prePass=1)             // 0x7BE260: InitReportList, then the moving-COB carry (below)
speed = SpeedAfterDt(frameDt, v0)     // 0x7C0850 (flag 1: unchanged; flag 0x100: z only)
speedAfter = speed
flags &= ~0x100 ; stopOnReverse = flags & 0x200 ; flags &= ~(0x200 | 0x10000000)   // one-shot flags
dtLeft = frameDt ; lastDisp = 0 ; moveLen = 0 ; lastRep = −1 ; first = true
for i in 0 .. RecCount−1:
    if first:  cur.t = PosAfterDt(dtLeft, cur.t, v0) ; first = false
               disp = lastDisp = cur.t − old.t
    else:      disp = v0·dtLeft ; cur.t = disp + cur.t
    if i == 0 and !(flags & 8):
        if (flags & 0x20) and !(flags & 0x40) and |gravity| > 1 mm per axis and !stop and !rep0:
            g = normalize(gravity) ; d = g·disp
            if d > 0 and every |disp − g·d| < 0.001:          // resting
                flags |= 0x10 ; cur.t = startCur.t ; speed = 0
                put the report state back (last frame's reports stay) ; return
        flags &= ~(0x10 | 0x20)
    if !(flags & 8):                                        // a tiny move
        for each enabled shape: moveLen = |cur·c − old·c| ; stop looking at the first with moveLen > 0.03·frameDt or flag 0x40
        if every enabled shape moved less: cur = old ; (no ground latch) rotation = startCur's ; break
    rep = Collide(prePass=0, i)                              // 2.4
    if stop: break
    if !rep:
        if no father or i != 0: break
        speed = speedAfter ; old.t = cur.t = startCur.t ; first = true ; continue      // parented: start over
    vzBefore = speed.z
    if !(rep.flags & 0x80000000):                            // not embedded
        lastRep = rep
        speed = disp·(1/dtLeft)
        moved = |cur.t − old.t|                              // cur is now the report's matrix
        if moved != 0 and moveLen != 0: dtLeft = dtLeft − (moved/moveLen)·dtLeft
        v0 = speed ; UpdateLinearSpeedAfterCollision(rep)    // 2.5
        if ControlZ and speed.z > 0 and vzBefore < speed.z and rep is a wall: speed.z = vzBefore
        if stopOnReverse and speed·lastDisp ≤ 0: speed = 0 ; break
    v0 = speed ; old = cur                                   // 0x62FA10: the next pass sweeps from here
    if !latch: rotation = startCur's                         // 0x62FA40
if i == RecCount:
    if lastRep == −1: flags |= 0x10000000 ; cur = startOld  // only embedded contacts: back to last frame's end
    else if rep != lastRep: cur = lastRep.matrix
old = startOld                                               // 0x62FA10
```

- The integration (0x7C0BB0, 0x7C0850, 0x7C03A0), per axis with F = mass·gravity + traction: speed `F/k − (F/k − v0)·e` with `e = exp((−k·dt)/m)`, or `(F/m)·dt + v0` where k is 0; position `(p0 + (dt/k)·F) + (((e − 1)·m)/k)·((1/k)·F − v0)`, or `(p0 + ((dt·dt)/(m·2))·F) + v0·dt`. Flag 1 (kinematic): speed unchanged, `p0 + v0·dt`. Flag 2 (local frame) turns F and v into the object's frame first; the engine doesn't do flag 2.
- `lastDisp` is measured from the old transform, not from where the frame started.
- A contact transform or restored rotation goes through the object change queue
  (`0x62F880` / `0x62FA40` → `0x62F3F0`). The host publishes the final changed
  matrix through the object setter [I, T288]. Its flush updates the owner's
  skin placement (`0x6382C0 → 0x63DAC0`) as well as linked transforms.
- The world sets old := current for every object after the apply pass (0x610BE0), so the next frame sweeps from where this one ended.
- The player's flags have 0x40, so the resting and tiny-move shortcuts never apply to it.

### 2.4 Contacts: JD4 `DYN::Collide`, `ComputeShapeGlobalVars`, `TestAndCollideTriangleIfNeeded`

**Collide** (0x7BE260) [V]: the pre-pass calls `InitReportList` (counts to 0, the kept list emptied, +0x40 &= ~3); a pass sets the pass's first report (+0x38) to the count. Reports accumulate over a frame's passes. With no new report, the pre-pass puts the old position back; otherwise one report is selected (below) and taken.

**Candidates** (0x7B8F60) come from the pairs of the DYN's sweep-and-prune reference: ref+0x6C, count +0x70, manager `DAT_00DBC3CC` (JD4 `SnP_Manager`). The manager's flush (0xB85B00) runs at each DYN query, after the changed objects' boxes are taken again (0x60FF40); a reference's box is swept over the frame when it follows an old position (0xB85430, 0xB85380). The pairs are read in the manager's order, which ties between COBs decide. The engine mirrors the manager function by function and checks it against the exe's own under an emulator ([sweep_and_prune.md](sweep_and_prune.md); deviations.md T378 for what is [I]).

A pair is kept only if [V]:
- the pair flag 4 is clear;
- the object is active (0x602FE0: runtime flags clear of 0x300000, one of its sectors active unless it's in none or the world updates everything, control flag 0x400 without 0x20000000) and isn't the DYN itself. The 0x400 is the run-time one: the object's initialisation sets 0x8 from the file's 0x4 and then 0x400 from 0x8 and its fathers' (0x632250 → 0x632BA0), clearing it otherwise, and scripts change it through `OBJ_ControlApplySet`; when it changes, 0x630A10 calls the COB modifier's vt+0x9C (0x6B9830), which makes or frees its sweep-and-prune reference. The file's own 0x400 doesn't count: 22 objects with a COB carry it without 0x4 (the Safe House subway's never-applied fake shutter `GPE_MetalShutterDoor_SafeHouse_FAKE LEF`, the second Safe House shutter, six commode shelves (`PFB_GPE_Shelves*`), `COL_M15_Bloqueur`, `COL_Passerelle_Collapse`...), and until 2026-10-14 the engine counted them as active ([../gpe/doors.md](../gpe/doors.md) 8.4) [V];
- the modifier is applied (mdf+0xC & 2), **is of type 0x14 (COB) and has Cob_Type 0**;
- the object isn't in the UnCol list (`0x74F610`: the DYN modifier's list of objects at `+0x2AC`, count `+0x2B0`; `DYN_UnColAdd` `0x7B50E0` appends the object (`0x74D940`, the array grown by 5) and, when the object has a DYN (its first, `0x6339A0(0x15, 0)`), the DYN's owner to that DYN's list; `DYN_UnColRemove` `0x7B5260` removes them, the last entry moved into the gap, `0x74E4B0`) [V];
- it isn't the father object, except in passes after the first (not in the pre-pass).

**So DYN ignores MOTION bodies, other DYNs and ZDEs.**

**For each COB** (0x7BAD20) the shapes are collided in order **while** they're enabled: the first disabled shape ends the loop (known-bugs.md #23) [V]. For each (0x7B90F0 → 0x7BB470):
1. For shape 0, the COB's matrix is copied (+0x1C8; a non-uniform scale is dropped, 0xB649C0 / 0x62FD20) and inverted (+0x138, 0x4E3CC0).
2. The shape's centre at the current and old transforms, into COB space: new (+0x58) and old (+0x64); disp (+0x7C), its length (+0x94) and direction (+0x88, 0 without a move). The radius (+0x98) is scaled by the object's largest scale unless the shape's flag 1 is set, and divided by the COB's (+0x9C).
3. The swept cube: centre `(new − old)·0.5 + old` (+0x70), half-size `|centre − old| + radius` (+0xA0; 0x7BA230 gives min and max).
4. Spheres test the old centre and radius (+0x258, +0x264); ellipsoids the old centre divided by the radii, with radius 1.
5. Skip the whole COB if `cob.crossable & dyn.crossMask`.
6. Walk the octree from node 0 (0x7BB370: the node's box against the swept cube by the sign bits of six differences, 0xBBA470; then its leaf lists, then its children in order), each triangle once per shape (a visited bitset); or every triangle of every element with face normals when there is no octree. The walk order decides between two triangles giving the same contact (a shared edge), so the engine walks it the same way.
7. If the DYN has a crossable mask, also skip a triangle whose layer-0 material has `crossable & mask`. The material is looked up in the COB's `.gml` (a 4-entry cache in front of the lookup doesn't change the result).

**For each triangle** (0x7BA650):
- Snap normal components below 1e-5 to 0 (in place); skip a zero normal.
- If n·dir > 1e-7, set the back-face bit (4) in the pass's flags (the sphere test never marks its reports with it, so for spheres the back-face rules below never apply).
- Reject it with an AABB test against the swept cube.
- Test by shape: sphere 0x7BD850, box 0x7BB9F0, ellipsoid 0x7BD2D0 (no shipped `.dyn` uses the last two; the engine doesn't do them).

**The swept test is Wild Magic 2's** `FindIntersection(Triangle3, velocity, Sphere3, velocity, tFirst, tMax, quantity, points)` (0xBBA750; JD4 has the Wml symbols, `IntrTri3Sph3`), unoptimised template code, with LyN's changes [V: every function below, and the vector operations' order: `Dot` is `((0 + a0·b0) + a1·b1) + a2·b2`, `Normalize` zeroes a vector of length ≤ `Math<float>::EPSILON`, 1e-7]. The triangle moves by 0, the sphere by dir·length, tMax ≈ FLT_MAX. With V the vertices, E0 = V1 − V0, E1 = V2 − V1, E2 = V0 − V2, N = E1 × E0 (**the opposite of the face normal**) and the edge planes' normals Ei × N:
- **The sphere clear of the plane now** (dist² > |N|²·r²): no contact if it moves away; else the time its leading point (centre ∓ r·N) reaches the plane, and where: inside all three edges → **the face**, quantity 1, that point and time; beyond one edge → **that edge** (the segment test); beyond two → **their vertex** (0xBBC2B0).
- **The sphere across the plane now**: the centre inside all three edges → **LyN's code 666** (Wml reports nothing here): time −1, the point the centre projected on the plane. Beyond one edge → that edge; beyond two → Wml's coplanar case (0xBBC5F0): no contact if that vertex is inside the sphere (known-bugs.md #27) or the sphere moves away from it; else the edge before or after the vertex, by where the path crosses the edge's plane.
- **The vertex test** (0xBBC2B0) solves for the time the centre is r from the vertex, without checking the direction (known-bugs.md #26).
- **The segment test** (0xBCDFD0): a sphere already overlapping the segment (Wml's `FindDeepestIntersection`, 0xBCDB20) is **code 667 at time −1**, with the deepest point; else the path against a capsule round the segment (0xBE3EC0 → 0xBE3430, Wml's line–capsule `Find`, whose unclipped times the caller reuses: known-bugs.md #25), the first time, and the segment's point closest to the centre then. LyN's change at the end: **if the normalised N has z < −0.9, the quantity is 667** (with a time ≥ 0). N points against the face normal, so this is **an edge of an up-facing face**: floors and step tops.

**Sphere vs triangle** (0x7BD850) takes a result with time ≤ 1 (so a negative one too); 0 < t < 0.001 becomes 0; dist = t·length − **0.001** (the skin). Then [V]:
- **666**: new centre = point + normalize(face normal)·(r + 0.001): out of the face, on the face normal's side. Local flag 1, report flag 0x80000000.
- **667**: d = point − the target centre (+0x58), n = the face normal, s = √((n·d)² + r² − |d|²) + n·d; no contact if s < 0 or isn't finite; new centre = target centre + n·(s + 0.001): **the sphere where it was going, pushed along the face normal until it clears the edge point**. On the top edge of a step this lifts it onto the step. Local flag 2, report flag 0x20000000. (The code meant to push from the start centre when the time is −1, but tests the distance instead of the time: known-bugs.md #24.)
- Otherwise: new centre = old centre + dir·dist, a report per point.

**Report** (0x7BBF60, 0xE8 B, JD4 `DYN_tt_Report_`) [V]:

| Off | Content |
|---|---|
| +0x00 | COB |
| +0x04 | contact point (world: the COB matrix +0x1C8) |
| +0x10 | speed when built |
| +0x1C | object matrix at the contact: the **old** transform with its position moved by the centre's move, `old.t + COB·(new centre − old centre)` (+0x9C) |
| +0xAC | response normal: triangle normal for boxes, normalize(COB·(new centre − contact)) for spheres and ellipsoids |
| +0xB8 | triangle normal (world, normalised) |
| +0xC4 | distance |
| +0xC8 / +0xCC | triangle / element |
| +0xD0 | flags |
| +0xD4 | ZDM index |
| +0xD8 | layer-0 material |
| +0xDC | layer-1 (sound) material |
| +0xE0 | "taken" |
| +0xE4 | link to the previous kept report |

- The local flags map to the report's: 1 → 0x80000000 (embedded), 2 → 0x20000000 (edge), 4 → 0x10000000 (back face).
- When the centre moves less than 1 mm and the contact isn't embedded, the report keeps the old transform and the old centre (the caller's new centre too), with flag **0x40000000** and local flag 8.
- The contact point of a face hit is the sphere's leading point at the contact time, while the new centre is 1 mm short of it; so a sphere's response normal leans 1 mm against the move. Walking, that gives a floor contact a small upward speed (0.0066 m/s at 3 m/s) [V: engine].
- Before the first ground contact of the frame, a shape off the object's Z axis by more than 0.1 turns the object about the contact (another branch of 0x7BBF60, when the move isn't along the speed); no shipped `.dyn` has such a shape and the engine doesn't do it.

**Ground or wall.** Let up = −normalize(gravity), or +Z if gravity is 0.
- **Ground (flag 2) if |up·n_tri| ≥ WallCos, otherwise wall (flag 1).** Because of the absolute value, a ceiling counts as ground.
- A ZDM with flag 4 drops floor-like contacts (up·n ≥ WallCos) and turns everything else into a wall.

**Max step**, for walls when MaxStep ≠ 0 [V]:
1. The reaper's parameters (the `RAY_Reaper*` globals at 0xDAC4A8, reset by 0x63D1E0 after each use; `RAY_ReaperParamSetI/F(index, value, flag)` write a value and a flag): `SetI(2, 1, 1)` stops on a floor-like triangle, as a success; `SetF(3, r, 1)` stops once the walk is more than the sphere's world radius above the start (|Δz|), as a success; F0 = √(1 − MaxStep²) is the floor threshold (a triangle is floor-like when its world normal's z > F0, or < F4 = −1). The other rules keep their reset values: off (element change, non-floor, distance), crease cosine −1, 100 iterations.
2. `COB_b_LaFaucheuse_StartOnDynCol` (0x6B87A0) walks the COB's surface from the contact point on the contact triangle. On each triangle (0x6B57E0) the direction is whichever of (−triangle normal, up) lies more in its plane, pushed into the plane along the other (so, on a wall, straight up the wall); in a frame on the triangle it finds the edge the walk leaves through (0x6B4E90, excluding the edge it came in by) and moves to it; then it crosses to the neighbour across that edge (0x6B7530, through the adjacency) unless a stop rule fires there. It ends when the neighbour is floor-like (the point is on the top edge of the wall), when the walk has risen more than r, at an open edge, or after 99 triangles. Its end point is at 0xDAC560.
3. If (end point − (old centre − r·up))·up < MaxStep, **drop the contact**: the top of the wall is less than MaxStep above the bottom of the sphere.

The sphere then meets the step's front edge on the top face, an edge of an up-facing face: a 667 ground contact that lifts it (above). This answers open questions 2 and 3.

**Checked against the exe** (2026-11-11) [V: emulator]: `tools/reaper_golden.py` runs the exe's own walk (`0x6B87A0` with `0x6B57E0`, `0x6B4E90`, `0x6B7530`), its edge adjacency (`0x52A5D0`, with a bump allocator in place of the memory manager) and the sphere-against-triangle sweep (Wml `FindIntersection`, `0xBBA750`, called as `0x7BD850` calls it) under Unicorn on invented meshes (grids of cells with steps, ramps and vertical faces, in two elements, under random object transforms) and invented triangles and moves; `zd_physics --reaper-check tools/reaper_golden.txt` (regress `reaper_golden`) runs the engine's on the same input: 1,780 walks (the DYN's own settings, floor cosine √(1 − MaxStep²) and the height rule, and random mixes of every rule), the adjacency of 29 meshes (6,384 edges) and 5,000 sweeps (2,559 hits: faces, edges, vertices, starts embedded in a face or an edge) agree **to the bit**. `0x7BBF60`'s test was re-read from the decompile (the walk's end point against the sphere's old centre minus its radius along the up axis, under MaxStep: drop).
- **What a step is, then.** The walk up a wall's face stops at the first floor-like triangle (a normal with z above √(1 − 0.3²) = 0.954, a slope under 17.5°), once it has risen more than the sphere's radius, at an open edge or after 99 triangles, and the contact is dropped only if the end point is under MaxStep above the sphere's bottom; a wall whose top edge is the side of a steeper slope is not stepped on, however low the wall is at the contact. Example (Buckingham's Front Swamp, `TOPO_Col_Swamp_ALL`): triangle 936 is a vertical face at x −98.392 that tapers to 0 at y −46.935 (7 to 13 cm high around y −46.75); across its top edge lies triangle 752, a 23° slope (normal z 0.9215), so the walk goes on up the slope (and over the next faces) and ends 1.2 to 2.0 m above the ground, whatever y on the edge it starts from, for the zombie's radius 0.5 and the player's 0.4 (the exe's walk, run on that mesh): **the lip is a wall for the exe too**, and neither a zombie nor the player steps onto the slope there ([../gameplay/zombies.md](../gameplay/zombies.md) 5.11).

**Selection** (0x7BE260), over this pass's reports (t = distance, d = distance of the report's position from the old position when the pass started):
1. If any contact is embedded (local flag 1 in the pass), take the 0x80000000 report with the smallest d.
2. Otherwise take the smallest t, ignoring back-face reports (0x10000000), with two tie rules:
   - a 0x20000000 report replaces a normal one only if its t is more than 1 mm smaller;
   - a 0x20000000 best is replaced by a report whose t is within 1 mm and whose d is smaller.
3. Fall back to back-face reports only if nothing else was found (and the pass saw a back face).
4. Nothing selectable although there were reports: the object goes back to the old position and the apply stops.

Then:
- Apply the chosen report's matrix (0x62F880); a ground report sets the latch (+0x310); the report is marked taken and linked into the kept list.
- **Ground**: +0x40 |= 2 and flags |= 0x20. If the COB's modifier has flag 0x20000, the character is parented to the COB object (lifts): with no hierarchy `zd_OBJ_CreateHierarchy(0, the COB's object)` (`0x62ED80`), else `0x62F1D0(the COB's object)` (the father changed: out of the old father's children, into the new one's, the local recomputed from the object's matrix, `0x62EC80`); otherwise any father is dropped (`0x62F1D0(0)` when it has a hierarchy). Mirrored since 2026-11-11 (`dyn::ObjectLayer::groundOn`, `Dynamics/DynamicsModifier.cpp`; deviations.md T316). **Which COBs carry the flag** [V census, `zd_physics --cob-census`, all 2,029 `.coi`]: two, `GHE_Asc_Base_Motion_0.coi` (flags `0x2002F`: Ravens Flat's lift car, an AI object that animates up its 24 m shaft) and `GPE_Secret_Door.coi` (`0x2000F`); all 2,029 are type 0. So the player and the zombies that ground on the lift car are carried rigidly by their father (`dyn_lift_ride`: the player's feet stay 0.1259 m over the car's origin through the ride, to 0.0007 m; the ordinary contacts had left them 0.033 m, a frame, behind), a zombie that stood on the car's top frame rides to the car's top, and the father's COB is left out of the pre-pass and the first pass (`0x7B8F60`: `(param_2 == 0 && param_3 != 0) || no hierarchy || the COB's object isn't the father`); a parented character whose first pass found nothing starts over (`0x7BEC80`).
- **Wall**: +0x40 |= 1; in the pre-pass the position keeps its old height.
- In the pre-pass the old transform becomes the report's.

**Moving COBs** (the pre-pass, 0x7BAD20): the character's position relative to the COB's old transform is carried to its new one (the offset through the old transform's inverse rotation, 0xB65330, then the new transform). If that is more than 1 mm from where the character is (per axis), the character's old position becomes the carried one and the COB is collided normally: the character is swept from where the COB carried it to where it is.

The COB's old transform is its owner's (0x633B20), which is the **current** transform unless the object has control flag 0x100. No collision object in the game has it in its file (2,027 checked) and the DLL sets it (`OBJ_ControlOldPosSet`) only on the player's objects, so the carry is zero for every COB, doors included [V]. A door moves its object (its AI sets the matrix at apply rank 30) and its COB with it; the next DYN apply meets the leaf where it now is, and a sphere the leaf swept into is pushed out by the ordinary contacts (the embedded 666 case, the report with the smallest move) [I: the DYN's rules applied to a moving box]. In the engine (`cob::Modifier`: the instance's matrix, old matrix and world box are its object's after the flush) the bedroom door closed onto the player in its arc carries them back through the doorway, 1.07 m over 40 frames ([../gpe/doors.md](../gpe/doors.md) 8.1). The door places an actor whose DYN ran out of iterations beside it when it stops ([../gpe/doors.md](../gpe/doors.md) 8).

**A parked puppet keeps the car as its father (2026-11-11).** The player has two puppets, the first person's and the third person's (the GamePad's backpack and every loot swap them: the interactions' third-person view, [../gameplay/loot.md](../gameplay/loot.md) 4); the one in use is the DYN's, so the car's ground report makes it the car's child, and the one parked keeps its father and its local in the car's space when the other comes out (`dyn_lift_puppets`, `tools/check_lift_puppets.py`). The swap places the puppet at the actor with `OBJ_PosSetCut` (`0x6D0730`: the object's matrix with the position through `0x62F880(m, 1, 1)`, the chain of every position set, which keeps a child's local in its father's space, `0x62EC80`, queues the change and places its children; then the old transform, `0x62FA10`, and the DYN's flag 8). The engine's native wrote the translation into the matrix alone: the parked child's local stayed at the spot it was last placed, the next object pass (`wor::Objects::pass`, a child at its local in its father as he is now) put it back there, and the actor followed the puppet: a player who had opened the backpack in the car, walked out and opened it again, or looted a body outside the lift after one inside, was taken back into the car (a live report). `OBJ_PosSetCut` now goes through `posSet`. [I] That a parked puppet keeps its father is the engine's reading of the same chain (the gamecode never calls `OBJ_HieResetFather` on a puppet, only the DYN's ground report changes a character's father, 0x7BE260), not a traced fact of the exe's swap; with the placement right it makes no difference where the player is. Retail check: open the backpack in the Ravens Flat lift, walk out, open it again.

### 2.5 Velocity response (0x7C1B30, JD4 `UpdateLinearSpeedAfterCollision`) [V disassembly]

```
slide = gmat.slideFactor (1 without a list) ; bounce = gmat.bounceFactor (0)
n = (flags & 0x20000000) ? triNormal : responseNormal
if ground:  if |v| > MinSpeed or |traction| > MinTraction: timer = 0
            else: timer = min(timer + frameDt, TimeToStop); slide = ((TimeToStop − timer)/TimeToStop)·slide
vn = −((n.x·v.x + n.y·v.y) + n.z·v.z) ; b = (vn ≥ 0) ? bounce : 1
v  = (n·vn)·b + (v + n·vn)·slide
```

The timer advances by the frame's dt at every ground contact, so up to RecCount times a frame. A contact taken while the sphere moves away from it (vn < 0, possible for pushes) turns the normal part around (b = 1).

### 2.6 The player's parameters

`rabbids::Steering` (0x1027FB50; `this+0x1BC` = DYN) runs every frame while DYN is on. In order [V]:

1. `FrictionSet(Cv_DYNAMIC_FrictionGround)`, `MinSpeedSet`, `MinTractionSet`, `TimeToStopSet(1)`.
2. `FlagsSet(0x40)`, `MaxStepSet`, `WallCosAngleSet(cos(MaxFloorAngleDegree·π/180))`.
3. `TractionSet(friction ⊙ wanted)`. wanted = Steering +0x1C8 × +0x1F8; this is the movement layer.
4. If every |wanted| component ≤ MinSpeed: on the ground, clamp v.z to ≥ 0, and set MinSpeed = 2·dt·|g_z|.
5. `FlagsSet(0x200)`.
6. **`SpeedSet(wanted.x, wanted.y, v.z + wanted.z)`**.
7. `GravitySet(factor · DYN_GRAVITY)`. The factor is 1, or `SlopeGravityCurve(acos(n_ground·up) / maxFloorAngle)` from the ground report's triangle normal, and on a slope (the normal's z past 1e-4 and 1e-4 short of 1) the larger of that and how much the steering's direction goes along the slope's horizontal normal (`FUN_100110E0`, a maximum; mirrored 2026-11-11, OT-0355: downhill adds weight, uphill doesn't; the three BunnyPuppet instances that name the curve are the zombies on slopes, whose positions it moves by millimetres, e.g. the Tower Beach); special states make it 0.
8. `ZDMFlagsSet`: ZDM 0 is disabled in special states; **ZDM 1 (the head) is disabled in states 7 and 4**, presumably crouch [I].

The values [V: the reflection data]:

| Field | Class default `rabbids_HumanPuppetFPS.rflxi` (0x46D02605) | `Puppet_HM_First.reflx` | Used |
|---|---|---|---|
| Cv_DYNAMIC_FrictionGround | (10, 10, 1) | — | **(10, 10, 1)** |
| Cf_DYNAMIC_MinSpeed | 0.01 | 0.1 | **0.1** |
| Cf_DYNAMIC_MinTraction | 0.01 | 0.1 | **0.1** |
| Cf_DYNAMIC_MaxStep | 0.3 | — | **0.3** |
| Cf_DYNAMIC_MaxFloorAngleDegree | 35 | 47 | **47° → 0.6820** |
| SlopeGravityCurve | none | — | factor 1 |
| DYN_GRAVITY | (0, 0, −9.81) | — | **(0, 0, −9.81)** |
| STEERING_SPEED_MAX_NORMAL / RUN | 2 / 6 | 3.1 / 5.5 | walk **3.0**, run **4.9** m/s (the live puppet's `($38D)_1.reflx`; see the note above) |
| STEERING_ACCEL_MAX / DECEL_MAX | 4 / 6 | 12 / 18.5 | (movement layer) |
| mass | DYN default 1 | — | **1** (the DLL never calls `DYN_MassSet`) |
| RecCount | .dyn 10 | — | **10**; `MaxRecSet(10)` at 0x1007B780, which also resets the three ZDM centres |

What this means for the player:
- **Falling**: k_z = 1 gives a terminal speed of 9.81 m/s; a free fall reaches v = −9.81(1 − e^−t).
- **Horizontal**: the speed is overwritten every frame, and F = k·wanted holds it there.
- **Crossing**: the player's crossable mask is 0x40000002 [V]: the first-person puppet's init (`0x1007B560`) runs the steering's (`0x102827D0`), which takes the DYN and hands it to the puppet's vt+`0xB8` (`0x10072500`: `DYN_CrossableSet(dyn, 0x40000002, 0)`, table index 404). So the player passes through `MC_Home_crossablepart` (COB crossable 0x2, the box over the Safe House shop's counter, which its visual's modifier flags keep undrawn: visual.md, Rendered at start), and vaults over the counter. NPCs have 0x80000001 (0x1005EB50) and are blocked. The engine's puppet sets it as the game does.
- **Character vs character** pushing is gamecode (`sharedLib::SoftCol`), not DYN: the DYN's candidates are COBs only (above), so the player and the zombies, and the zombies between them, never collide in the DYN. Each character's puppet binds one of its ZDEs (ID `0xB` of class `0x13`, its custom bits set from `i_CBits`, layer 3: `0x100130E0`); every frame the zones overlapping it (`ZDE_OverlapSnPBvBvGetAllMdf` with the filters `(0x10001, 0x13)` and `(0x90001, 0xB)`, minus those with an excluded custom bit) each push it away horizontally by `c_SpeedByPenetration`((d − the other's size) / its own size) (`0x10012D00`), the sum clamped to the curve's value at 0 (1.5); the steering adds the push × the max speed to the velocity before the clamp (`0x1027F950`), so both characters walk out of each other at up to 1.5 × their max speed. The player's interactions (crouch-in, the slide, the obstacles, the templates, the commodes) exclude bits 6 while they run; a zombie excludes bit 4 while its command's root-motion weight is non-zero ([../gameplay/zombies.md](../gameplay/zombies.md) 6.5).

**Which reports the gamecode reads** [V]:
- ground #0 field 1 (triangle normal) and field 4 (speed) (FUN_10272690);
- wall #0 fields 201 (material id) and 206 (COB → `MDF_OwnerGet`) (0x10272AD0);
- wall #0 fields 0 and 3 (normal, point) (0x100E0D60).

### 2.7 `DYN_ReportGet{V,I,F}(dyn, n, typeMask, field)` (0x7BA2E0, jump table 0x7BA524) [V]

The engine implements V (ABI 426) and I (425, `0x7B46E0`; the gamecode reads field 201, the layer-0 id, and 206, the COB's modifier: [I] the instance's linked run-time modifier, null for a level's own COB, deviations.md T306); F (424) isn't called.

It returns the n-th kept report whose flags match typeMask (1 wall, 2 ground), counting back from the newest.

| Field | Value |
|---|---|
| 0 | response normal |
| 1 | triangle normal |
| 3 | point |
| 4 | speed |
| 200 | flags |
| 201 | layer-0 `m_id` |
| **202** | layer-1 `m_soundId`: the surface sound (from `GMat_Sound.gms`) |
| 203 / 204 | param1 / param2 |
| 205 | crossable |
| 206 | COB |
| 207 | ZDM index |

## 3. The COB runtime, queries and zones

### 3.1 How collision is stored at load [V]
- **COB**: the `.geo` (points, triangles, face normals, per-triangle material ids, octree) plus one sweep-and-prune reference per COB. The reference's box is the geometry's bounding volume × the object matrix (0x6B3CB0). COBs are **not** in any physics-library world.
- **MOTION**: its own dynamic AABB tree (§4).
- **ZDE**: phantom bodies in the Zde world (§3.3).

### 3.2 Script ray natives (engine only; the DLL makes 0 calls) [V: appendix A.2]

**`RAY_CastWorld(origin, dirWithLength, flags)`** (0x6C1A80):
1. Walk *every* object in world+0x4180; there is no broadphase. Skip objects with control flag 0x10000 and objects rejected by the filters.
2. Call each modifier's vt+0x6C; only COB implements it (0x74CB40).
3. The COB test requires control flag 0x400 and COB type == `DAT_00DAC49C` (default 0, reset after every cast). It then runs the mesh ray (0x512940): bounding volume, the cached triangle, the octree, then the triangles.

**Triangle test** (0x513080): N = (v1−v0)×(v2−v0); back faces are culled unless flags bit 1 is set.

**Result**: the closest hit, or the first hit when flags bit 0 is set. It is stored in `DAT_00DAC500`: position, normal, distance, element, triangle, both materials and the COB.

**Getters**: `RAY_GMat_Geti` field 2 = layer-1 soundId.

**Engine bugs to reproduce** [V]:
- Filter 0x10004 always rejects: its case falls through into the 0x20004 test.
- The COB and material filters read a second filter context (world+0x6FAC) that `SCR_AddFilter` never writes.

### 3.3 ZDE zones [V: loader 0x80B220; all 2,607 files]

**File layout**, after the header:
1. u32 bitfield → layer = the lowest set bit of the low byte (1–4).
2. u8 shape: 0 sphere, 1–3 box.
3. u8 flags, u8 extra byte.
4. u32 `m_designFlagsInit`.
5. u32 config index, discarded.
6. The shape:
   - sphere: f32 radius, vec3 centre, 4 skipped bytes;
   - box: vec3 min, vec3 max, vec3 centre, 4 skipped bytes. The box is centred at centre + (min+max)/2 with half-extents (max−min)/2.
7. Navmesh fields.

**At run time**:
- Each zone is a phantom body in the Zde world (0x75CC90). Layers 1–4 map to collision groups 8, 9, 10 and 17 (`0x75E5D0`, any other layer to 8). The groups' rules (`0x6460A0`, [motion.md](motion.md) 3: 8 → `0x100`, 9 → `0x200`, 10 → `0x400`, 17 → 0) and the library's pair filter ([motion_library.md](motion_library.md) 8.2; each zone is its own entity) make **a zone pair only with zones of its own layer, 1 to 3, and a layer-4 zone with none**: a puppet's soft-collision zone (ID 11, layer 3) meets the other characters' and the zombies' crawl zones (ID 14, layer 3), not its own body's zones (IDs 4 and 13, layer 2) [V code + data].
- A zone is active only when its modifier applies (the header's bit 0, `0x63EBC0`; 208 of the 2,607 files lack it: the resource spawners', the strike weapons' ([census](census.md) 2.2)) and its object does (`0x75DB20` at the init, `0x75CA50` on a change), flag 2 (disabled) is clear, and it doesn't affect the navmesh (`0x75E3B0`, which adds the body to its world or takes it out). The object's apply switching sets or clears flag 8 (`0x75CA50`, the zone's vt+`0x9C`); the files carry it already (flags 9 in 2,058 of them), but not the player's (flags 0). The chain: `OBJ_ControlApplySet` (`0x6CD450`) sets or clears the object's `0x8` → `0x632BA0` recomputes `0x400` (applied: `0x8` and the fathers' applied) → when `0x400` changed, `0x630A10` hands each applied modifier (`+0xC & 2`) the change (vt+`0x9C`(applied, 0), and every modifier vt+`0xA4`). The object's init (`0x632250`) runs `0x632BA0` too.
- `ZDE_OverlapBvPos` (2406, `0x80A610` → `0x775D90`): the zone is active (`0x775DE0`: its body is in its world) and the point is inside its body (vt+`0x94`); 0 or 1, EDX cleared. The body's shape (`0x75EC10`, `0x75E6E0`): a sphere of the radius at the centre, or a box of half-extents (max − min) / 2 at centre + (min + max) / 2.
- `ZDE_OverlapSnPBv*GetAll{Obj,Mdf}`: the zone body's overlap pairs, filtered by object activity and the script filters, up to a maximum count. The pairs are the physics library's, not the DYN's sweep-and-prune boxes (section 2.4): the zone body's overlap reports (`+0x6C`, count `+0x70`), which the post-frame of "Physics Zde World" remakes after the step ([motion](motion.md) 4.8). The body is a **rigid body** (`0x8801F0`, wrapper `0x7237B0`), made keyframed (vt+`0xFC`) and a phantom (`0x878C80`) with its overlap reports on (`0x79BAC0`), in an entity of its own (`0x72CE40(name, 1)`); its shape is made with the file's type (`0x75EC10`: a sphere of the radius, or a box of half extents (max − min) · 0.5, at the identity, with the body's density) and fitted (`0x75E6E0`: the centre, or (centre + half) + min, as the shape's local transform) and put in its group (`0x75E5D0`: layer → group 8, 9, 10 or 17, the group's bit as the query flags). **The pre-frame** (`0x731070`, entity vt+8 → `0x75E4E0`) carries a body whose object's transform (the block of `0x75CEA0`: the object's for the shape types 0 and 1; only its translation for 2 and 3, whose rotation stays the identity) differs from the one it was last carried to (rotation rows and translation, exactly) with the body's matrix set (vt+`0x78`, the library body woken). So a query reads the pairs of the last step, however the objects have moved since: the object pass sees this frame's movers one frame late, an object that enters the world has no pairs until its first step, and a zone not yet carried sits at the origin. **The point test** (`ZDE_OverlapBvPos`, `0x775D90`) is the shape wrapper's vt+`0x94` (`0x736010` → `0x87B020`): the world point through the body's axes (rows, `(x·ax + y·ay) + z·az`), then the shape entry's local transform, then the shape's own test (`0x8796E0`: r·r ≥ (x·x + y·y) + z·z; `0x879560`: |x| − hx, |y| − hy, |z| − hz each ≤ 0), so it too reads the body where the last pre-frame left it, with the object's rotation rows as they are (scale included).
- The script filters (`SCR_AddFilter` 1329, `0x667E20` → `0x63C7C0`; the world's context `+0x6958`): an id whose low 16 bits are the list (0 objects, 1 modifiers, up to 4; 16 filters each, 0x14 bytes) and four values. The zone and ray queries test what they find against them, then clear them all (`0x63C8C0`). The modifier filters (`0x63CBF0`): `0x10001` the class (`+0x10`) is a, `0x20001` a or b, `0x30001` a, b or c, `0x40001` any of the four, `0x50001` class a and the modifier's vt+`0x2C`(b, c, d), `0x90001` the ID (`+0x14`, a u16) is a. The object filters (`0x63CDB0`; read and mirrored in `World/WorldNatives.cpp`): component classes the object has (`0x10000`–`0x40000`: one of a..d) or not (`0xD0000`–`0x100000`), custom bits (`0x50000`, `0x60000`), the flags `+0x18` / `+0x14` (`0x70000`, `0x80000`), objects left out (`0x90000`–`0xC0000`).
- **In the engine** (`src/LyN/Zones`, `World/WorldNatives.h`): the file, the modifier's flags, the apply change (vt+`0x9C`, from `obj::GameObject::controlApplySet`, which puts the body in or out of its world, `0x75E3B0`), the zone's body in the physics manager's Zde world (`Zones/ZoneModifier.cpp`: the entity, the rigid body, the shape, the group, the pre-frame carry; `mot::Body::containsPoint` and the shapes' `containsPoint` for the point test), the filters (the modifier filters and, since 2026-11-11, the object filters `0x63CDB0`: class present or absent, custom bits, flags, objects left out) and `ZDE_OverlapSnPBvBvGetAllObj` over the body's overlap reports (`Zones/Zone.cpp`, since 2026-11-11; deviations.md T26 (5)). `tools/check_zone_pairs.py` checks it on the Safe House door's zone: the pair is the shapes' overlap, not the bounding boxes'. The run-time zones are the zones of the objects the engine's world runs: since 2026-10-07 also the level's objects that have a zone and no gamecode instance (`wor::Objects::loadLevelZones`, deviations.md T22), so the crawl zones are met. A door's stop queries its zone for the puppets' body zones (ID 13; [../gpe/doors.md](../gpe/doors.md) 8.2).
- **What the library's pairs changed in the headless fixtures (2026-11-11)**: a zone's first answer comes one update later (the body is made at the origin and carried by the first step; the Palace fire's zones hit on their second update, not the first, so its cooldown frames are 29, 59, 89, 119 and not 28, 58, 88, 118), a pair whose zone body deactivates (the bed swaps the player's body) is lost for a step (a planted mine within 2.5 m of the bed detonates at the sleep, gameplay/throwables.md 7), and the pairs themselves are the shapes' (the player's start in M04M05 now sets off the level's intro sequence at 0.43 s: its Armored spawners are applied at once and a different zombie is the nearest, so the check starts the player beside the Gatling spawner). A run's random draws shift with such events (the Tower's zombie reaches the player 3.5 s earlier at the default seed; across seeds the arrival varies by 150 frames either way in both builds).

**Player zones** (object space):

| Zone | Shape | Size | Layer | Notes |
|---|---|---|---|---|
| `Puppet_HM_First.zde` | sphere | r 0.5 at z 0.5 | 3 | |
| `_0` | sphere | r 2.5 at z 0.5 | 2 | |
| `_1` | box | ±0.45 × ±0.35 × (−0.05…1.1) | 2 | |
| `_Foot` | sphere | r 0.13 at z 0.1 | 1 | design flags 0x20 |
| `CAM.zde` | box | 0.3 × 41 m along +Y | 2 | the sight beam |

## 4. MOTION rigid bodies (outline) [V unless marked; details in [motion.md](motion.md)]

### 4.1 The `.mtn` file
A parser of the format reads all 18,780 files exactly. A file holds:
- material and sound settings;
- bodies: `u32BodyType` 0 static, 1 dynamic, 2 keyframed [I], 3 floating zone, 4 repulsive zone, 5 door zone;
- constraints: 6-DOF, hinge, point-to-point, spherical;
- effectors.

Each body carries sleep velocities 0.5, damping, mass or density (stored in units of 1000 kg/m³), centre of mass, and shapes. Shape types: 0 sphere, 1 box, 2 capsule, 3 triangle mesh from a `.geo`, 4 convex hull from a `.geo`. Every shape has a collision group (0–19), rules, query flags and a local matrix.

### 4.2 Worlds and stepping
- **Worlds**: world 0 "Physics Main World" holds the `.mtn` bodies; world 1 "Physics Zde World" holds the `.zde` zones. Gravity is **(0, 0, −20)**.
- **Step**: dt = min(frame dt, 1/15) [V 0x645620]. Mode 0: Main does **2 equal substeps**, Zde 1 [V 0x7317A0].
- **Pipeline** (0x877990):
  - broadphase: a k-d tree (0x8E2610, "Dynamic tree multi-threaded broad phase");
  - narrow phase: an 8×8 algorithm table, with no mesh–mesh pairs;
  - solver: islands, each a sequential-impulse solve with **8 velocity iterations** and no position iterations; sleeping after 0.5 s under 0.5 m/s and 0.5 rad/s ([motion_library.md](motion_library.md)).
- **Frame flow** (after the old-transform pass, before event 1):
  - before the substeps, keyframed bodies are driven to their object or bone targets (0x741220);
  - after them, bodies write their transforms back to the objects, or ragdoll bodies to their bones' local matrices (0x741D70; 0x740E40 puts the bones between two bodies back to their bind pose) ([motion.md](motion.md) 3, 4.3).

### 4.3 Collision groups
There is a 20 × 20 group matrix (0x6460A0, table 0xDA7838).
- Level-art meshes are **group 7**: only projectiles (group 18) hit them.
- **Props** (groups 1 and 12) rest on the COL proxies (group 0, e.g. `DEC_MAP_SafeHouse_MC_Home`'s `.mtn`).
- The **player's capsule** (r 0.5, half-length 0.5, z 0–2 m, group 3) collides only with projectiles.
- The player's **repulsive zone** (capsule r 0.5 hl 0.75, group 16, strength 30 in `Puppet_HM_First.mtn`) is what pushes props (groups 1, 4, 12); the zombies have one too (strength 1.5).
- A ragdoll's bodies are in **group 5** while keyframed (projectiles only) and **group 4** once physical (the LD surfaces, props), swapped by the keyframed switch (0x7A0320) [V; [motion.md](motion.md) 3].

### 4.4 In the Safe House
All in ADD10603:
- 3 dynamic props: `PFB_GPE_PHY_ShoppingCartGrey` 4.5 kg, `PaperCupBottle` 0.5 kg, `DetergentDrum` 3 kg;
- 10 keyframed doors and drawers;
- 1 door zone.

### 4.5 Ragdolls
- A ragdoll is a multi-body `.mtn`; the zombies' is `Fixed_Part_skeleton.mtn` (`38D02628`, the fixed part's second MTN): 11 bone-linked bodies, 6 spherical joints + 4 hinges, 15 effectors, which the gamecode's commands 0x32–0x3E (effector ids 50–62) switch between keyframed, powered and limp ([motion.md](motion.md) 5).
- `RagdollMaxCount` defaults to 5 (option `RagdollMaxCount:N`). The gamecode enemy manager enforces the cap on the awake ragdolls.
- `.tbl` / `.shp` are outfit tables, not physics.

## 5. The ABI: what the gamecode calls

### 5.1 AI function table
Global 0x1035C308; call-site counts from `data/abi_map.csv` [V].
- **DYN, 30 natives used.** The player path is `rabbids::Steering` 0x1027FB50, `HumanPuppetFPS` 0x1007B780 and 0x10272690 / 0x10272AD0:

  | Native | Call sites |
  |---|---|
  | `DYN_ZDMFlagsSet` | 14 |
  | `DYN_SpeedSet` / `SpeedGet` | 9 / 8 |
  | `DYN_ReportGetV` / `ReportGetI` | 8 / 4 |
  | `DYN_ZDMLocalPosSet` / `LocalPosGet` | 8 / 7 (`LocalPosGet`, `0x7B60B0`: the record's +4, the centre, for every type) |
  | `DYN_ZDMTypeGet` | 8 |
  | `DYN_ZDMSizeGet` / `SizeSet` | 7 / 3 (`SizeGet`, `0x7B6430` → `0x74F680`: a sphere's radius, a box's largest side, an ellipsoid's largest radius, −1 past the last. `SizeSet`, `0x7B6600` → `0x74E6A0`, takes a size vector and changes the radius, extents about the centre, or radii, respectively) |
  | `DYN_FrictionGet` / `FrictionSet` | 4 / 2 |
  | `DYN_ZDMFlagsGet` | 4 |
  | `DYN_GravitySet`, `DYN_TractionSet`, `DYN_HasGroundReport`, `DYN_HasWallReport` | 3 each |
  | `DYN_CrossableSet`, `DYN_FlagsSet/Get`, `DYN_TractionGet`, `DYN_UnColRemove` | 2 each |
  | `DYN_FrictionModel_MinSpeedSet/MinTractionSet/TimeToStopSet`, `DYN_MaxStepSet`, `DYN_WallCosAngleSet`, `DYN_MaxRecSet`, `DYN_UnColAdd`, `DYN_ZDMGlobalPosGet` | 1 each |

- **ZDE, 17 used**: `ZDE_OverlapBvPos` 15, `ZDE_OverlapSnPBvBvGetAllObj` 12, `…GetAllMdf` 8, `ZDE_SizeSet` 7, `ZDE_CustomBitsGet` 6, `ZDE_GetMin/Max` 5, `ZDE_SizeGet` 5, …
- **TBL**: `TBL_LinkCreate` 26, `LinkDestroy` 22, `LinkExists` 18, `LinkOffsetSet` 12, … These are outfit links.
- Object natives the controller also relies on: `OBJ_PosSet` / `OBJ_PosSetCut` (27 each), `OBJ_ControlOldPosSet` 3, `OBJ_OldPosGet` 1, `MDF_ControlApplySet` (Steering turns the DYN on and off).
- **Never called**: `COB_*`, `RAY_*`, `MOTION_*`, `DYN_ZDMTestCol`, `DYN_Impulse`, `DYN_MassSet`.

### 5.2 `physics::Interface`
DLL global 0x1039A0B8, exe vtable 0xC94840, 545 references [V: appendix A.3].
- **Queries used**: ray vs world (vt+0x84) ×40, ray vs body ×4, sphere sweep ×4, capsule sweep ×1 (melee weapon), box sweep ×1, sphere overlap ×5, box overlap ×1.
- **Form**: `(ctx, world 0, shape, maxHits, params)`. Queries are queued and run by vt+0xFC.
- **Other methods**: vt+0x1C gets a world; vt+0x2C gets an `.mtn` physics object; vt+0x10C = RagdollMaxCount.
- **The player's probes through it**: the steering's ground snap (`0x10282250`): a 0.5 m ray down from the feet once the puppet has had no DYN ground report for 0.1 s ([player.md](../player.md), Movement); and the GMatManager's ground ray (`0x102A9050`), which reads the surface under the footsteps and the landing (the hit's vt+0xC, [motion.md](motion.md) 3.1; [player.md](../player.md), Footsteps). Otherwise the player's ground comes from DYN reports.
- **The default mask** 0x52801 selects the MOTION shapes by their collision group's query flags ([motion.md](motion.md) 3.1): the level art's render meshes (group 7), not the LD collision surfaces (group 0) [V: the library's test, [motion_library.md](motion_library.md) 9.2]. The COB meshes the DYN walks on aren't in these worlds at all.

## 6. Constants

| Value | Meaning | Where |
|---|---|---|
| −9.81 (0xC11CF5C3) | DYN default gravity z | 0x74D300, 0x74E3B0; also `DYN_GRAVITY` in the player's rflxi |
| −20 (0xC1A00000) | MOTION world gravity z | 0x7311B0 (library default −10, 0x8E3EC0) |
| 1/15 (0x3D888889) | max physics step dt | mgr+0x1C, 0x63FB60; used by 0x645620 |
| 2 / 1 | substeps: Main / Zde world | world+0xFC, 0x645850 |
| 0.02 (0x3CA3D70A) | fixed step of the unused world modes 1–3 | 0x7302E0 |
| 0.1666661 | frame dt clamp | `DAT_00D30204`, 0x469930 |
| 0 / 4 | `SCR_ApplyPassDT` / `…MaxSteps` defaults | 0x600630 |
| 0.001 | contact skin, lateral rest tolerance, moving-COB threshold | 0x7BD850, 0x7BEC80, 0x7BAD20 |
| 0.03·dt | tiny-move threshold | 0x7BEC80 |
| 1e-5 / 1e-7 | normal snap / back-face threshold | 0x7BA650 |
| 1e-7 (0x33D6BF95) | Wml `Math<float>::EPSILON` (Normalize, parallel tests) | 0xC5C100 |
| −0.9 (0xBF666666) | an edge of a face whose Wml normal E1 × E0 has z below this is code 667 | 0xBCDFD0 |
| 1/255 (0x3B808081) | octree node quantisation | 0x5121C0 |
| √(1 − MaxStep²) / 100 | the reaper's floor threshold for the DYN / its iteration limit | 0x7BBF60, 0x63D1E0 |
| 666 / 667 | embedded / penetrating contact codes | 0xBBA750, 0x7BD850 |
| 10 | report array growth | 0x74FFA0 |
| 5 / 0.5 / 1.0 | DYN defaults: RecCount / WallCos / mass and TimeToStop | 0x74D300 |
| 1.0 / 0 | default material slide / bounce | `DAT_00D33B78` |
| 3600 / 1024 | `SNP_SizeColmapZDM` / `SNP_SizeZDE` pool sizes | `default.cfg` |
| 5 | RagdollMaxCount | `DAT_00D32700` |

## 7. Proposed names (not applied)

**DYN** (JD4 names in brackets):

| Address | Name |
|---|---|
| 0x7B8770 | `zd_DYN_LoadCallback` |
| 0x7B8720 | `zd_DYN_RequestLoad` |
| 0x74D300 | `zd_DYN_Construct` |
| 0x74FE20 | `zd_DYN_Create` |
| 0x74EAB0 | `zd_DYN_ShapeAdd` [ShapeAdd] |
| 0x74DA20 | `zd_DYN_Apply` [Apply] |
| 0x7BEC80 | `zd_DYN_BasicApply` [BasicApply] |
| 0x7BE260 | `zd_DYN_Collide` [Collide] |
| 0x7B8F60 | `zd_DYN_CollideSnPCandidates` |
| 0x7BAD20 | `zd_DYN_CollideCOB` |
| 0x7B90F0 | `zd_DYN_ComputeShapeGlobalVars` [ComputeShapeGlobalVars] |
| 0x7BA230 | `zd_DYN_GetSweptBox` |
| 0x7BB470 | `zd_DYN_CollideShapeWithCOB` |
| 0x7BB370 | `zd_DYN_ZDMCollideOctreeNodeRecursive` |
| 0x7BB010 | `zd_DYN_ZDMCollideOctreeNode` |
| 0x7BA650 | `zd_DYN_TestAndCollideTriangleIfNeeded` |
| 0x7BD850 | `zd_DYN_CollideSphereTriangle` |
| 0x7BB9F0 | `zd_DYN_CollideBoxTriangle` |
| 0x7BD2D0 | `zd_DYN_CollideEllipseTriangle` |
| 0x7BBF60 | `zd_DYN_BuildReport` |
| 0x74FFA0 | `zd_DYN_PushReport` |
| 0x74DDC0 | `zd_DYN_InitReportList` [InitReportList] |
| 0x74DC30 | `zd_DYN_CleanDyingCOBFromReportList` |
| 0x750080 | `zd_DYN_FindReport` |
| 0x7BA2E0 | `zd_DYN_ReportGet` [ReportGet] |
| 0x7C0BB0 | `zd_DYN_ComputeSumOfForces` |
| 0x7C0850 | `zd_DYN_ComputeSpeedAfterDt` |
| 0x7C03A0 | `zd_DYN_ComputePosAfterDt` |
| 0x7C1B30 | `zd_DYN_UpdateLinearSpeedAfterCollision` |
| 0x7BEB00 | `zd_VEC_DivPerAxis` |
| 0x74D940 / 0x74E4B0 | `zd_DYN_AddUncol` / `zd_DYN_RemoveUncol` |
| 0x74F610 | `zd_DYN_IsUncol` |
| 0x7B2460 | `zd_DYN_CrossableSet` |
| 0x7B5510 / 0x7B53B0 | `zd_DYN_WallCosAngleSet` / `…Get` |

**Maths, broadphase and engine**:

| Address | Name |
|---|---|
| 0xBBA5B0 | `zd_Wml_Triangle3_Set` (origin, edge0, edge1) |
| 0xBBA750 | `zd_Wml_FindIntersection_Tri3Sph3` (moving; LyN's 666) |
| 0xBBC2B0 | `zd_Wml_FindSphereVertexIntersection` |
| 0xBCDFD0 | `zd_Wml_FindIntersection_Seg3Sph3` (moving; LyN's 667 and triangle normal) |
| 0xBBC5F0 | `zd_Wml_FindTriSphrCoplanarIntersection` |
| 0xBCDB20 | `zd_Wml_FindDeepestIntersection_Seg3Sph3` |
| 0xBCE8D0 | `zd_Wml_Seg3ClosestPointToSphere` |
| 0xBE3EC0 / 0xBE3430 | `zd_Wml_FindIntersection_Seg3Cap3` / `zd_Wml_Lin3Cap3_Find` |
| 0xBCD770 | `zd_Wml_Vector3_GenerateOrthonormalBasis` |
| 0xBBCB70 / 0xBBCCF0 / 0xBBCBD0 / 0xBBCC40 | `zd_Wml_Vector3_Dot` / `SquaredLength` / `Length` / `Normalize` |
| 0xBBA000 / 0xBBA0E0 / 0xBBA150 / 0xBCD620 / 0xBCDAF0 | `zd_Wml_Vector3_Scale` / `Sub` / `Add` / `Div` / `zd_Wml_InvSqrt` |
| 0xC5C100 | `zd_Wml_Math_InitEpsilon` (1e-7) |
| 0xBBA470 | `zd_MTH_BoxInflatedContainsPoint` (sign bits) |
| 0x5121C0 / 0x512120 / 0x512260 | `zd_OCTREE_NodeMin` / `zd_OCTREE_NodeMax` / `zd_OCTREE_LeafListCount` |
| 0x4E3CC0 | `zd_MATH_InvertMatrix` |
| 0x479230 / 0x498AD0 / 0x498B10 / 0x498B70 / 0x478EA0 / 0x479410 | `zd_MATH_TransformVector` / `zd_VEC_Add` / `zd_VEC_Cross` / `zd_VEC_Normalize` / `zd_VEC_LengthSq` / `zd_VEC_Distance` |
| 0x6B7A40 | `zd_COB_b_LaFaucheuse` (mode dispatch) |
| 0x6B57E0 / 0x6B4E90 / 0x6B7530 | `zd_COB_LaFaucheuse_Step` / `zd_COB_LaFaucheuse_EdgeRay2D` / `zd_COB_LaFaucheuse_CrossEdge` |
| 0xBB6C40 | `zd_SnP_CreateRef` |
| 0xB7FCC0 / 0xB7FC80 | `zd_SnPRef_SetPosOffset` / `zd_SnPRef_SetOldPosOffset` |
| 0xB85B00 | `zd_SnP_SortDirtyRefs` |
| 0xB7F900 | `zd_SnP_Manager_OneFrame` |
| 0xB85430 / 0xB85380 | `zd_SnPRef_InflateAABBox` / `…Deflate` |
| 0x6B87A0 | `zd_COB_LaFaucheuse_StartOnDynCol` |
| 0x63D1E0 | `zd_RAY_ReaperResetParams` |
| 0x6ECC80 | `zd_MDF_ReadHeader` |
| 0x601280 | `zd_WOR_ApplyPass` |
| 0x63D530 | `zd_OBJ_CollectApplyModifiers` |
| 0x610BE0 | `zd_WOR_UpdateOldPositions` |
| 0x633B20 | `zd_OBJ_GetOldTransform` |
| 0x62FA10 | `zd_OBJ_SetOldTransform` |
| 0x62F880 | `zd_OBJ_SetTransformEx` |
| 0x603290 | `zd_WOR_OneFrame` |
| 0x600630 | `zd_WOR_ReadApplyPassConfig` |
| 0x737480 | `zd_GMAT_Find` |
| 0x736F70 | `zd_GMAT_LoadList` |
| 0x511E00 | `zd_GEO_GetTriangleGmatId` |

**DLL**:

| Address | Name |
|---|---|
| 0x1000B040 | `zd_reflx_HashName` |
| 0x1027D810 | `zd_reflx_RegisterFloatField` |
| 0x1027FB50 | `zd_rabbids_Steering_UpdateDYN` |
| 0x1007B780 | `zd_HumanPuppetFPS_InitDYN` |
| 0x10072500 / 0x1005EB50 | `zd_SetCrossable_Player` / `_NPC` |

The COB, RAY, ZDE and `physics::Interface` names are in the appendix; the MOTION and library names in [motion.md](motion.md).

## 8. Open questions

- ~~**Broadphase box.**~~ Traced and mirrored 2026-11-30 (M034, OT-0001): the DYN's box is its shapes through the owner's axes (0x74D4E0), swept by the reference over the frame; the pairs and their order are the manager's ([sweep_and_prune.md](sweep_and_prune.md)).
- ~~**Frame order.**~~ Traced 2026-11-11 (open-traces OT-0059): the world's frame `0x603290` runs event 2, the object pass `0x601010`, `0x601280`, events 6 and 3, the old-transform pass `0x610BE0`, the physics step `0x647E00`, event 1, event 4 (`World/World.h`); inside the object pass each object applies its modifiers in its list's order (`0x63D530`), the order of its `.obj`'s references, so the AI tick (the AI modifier's apply) comes before or after the DYN's by data: of the 10 objects with both, 6 list the AI first and 4 the DYN first, and the engine builds the lists in the file's order.
- **Mesh flags.** The meanings of the `.geo` element flags 0x80 / 0x20 (per-triangle bytes) and of the 18 bytes per triangle the PC loader skips.
- ~~**Sector activity for collision.**~~ Mirrored 2026-11-11: `0x602FE0`'s sector test (an object with control flag `0x40000`, in none or while no sectors exist is in range; else when one of its sectors has been raised, sector `+0x244`, `ViD_SectoUpdateApply`) is `wor::Objects::sectorsActive`, which the object pass and now the DYN's pair test use (`dyn::ObjectLayer::inRange`: a COB the world runs with its object's current sectors, the others with the scene's placement, `SceneCollisionObject::sectors`). The test is stateless: the exe's side effect on the object's flag `0x10000` (`0x632E70`) leaves it equal to "out of range", so the return value is range && applied && not `0x20000000`. In the Safe House (subway and room), the Palace kitchen and Ravens Flat's lift no candidate was ever out of range (every COB near a character is in a raised sector), so the campaign's collision is unchanged; `physics_range` (`zd_physics --cob-out-of-range`) pins the hook (the room's floors out of range: the player falls). The world override `+0x8B58` is taken as "no sectors registered" [I, T316]. The range test reads the object's run-time control flags, whose `0x40000` ("active whatever the sectors") `0x632250` sets from the file's `0x20000`; a scene COB no object runs carries the file's flags, so `inRange` derives the bit (`flags & 0x20000`). Without it the Supermarket cellar's floor (`SPMT_Cave`, file flags `0x12020CD5`, placed by its position in sector 20 while the player stands in sector 22) was out of range and a character there fell through it (`supermarket_basement_litter`; the corpse test `virucide_extraction`'s spawner zombies followed). The earlier "no candidate was ever out of range" held only for the four places named.
- ~~**Moving-ground parenting.**~~ Mirrored 2026-11-11 (2.4, Ground; T316). The pre-pass moving-COB carry in 2.4 is separate (zero for every COB).
- **The report's turn** (`0x7BBF60`'s other branch): a shape off the object's Z axis turns the object about the contact before the first ground contact. Not traced; no shipped `.dyn` needs it.

- **Retail checks (2026-11-11).** (1) Ravens Flat's lift, both ways: standing in the car going up and coming down, does the player stay put on the floor (the father carries it) rather than sinking or floating a frame behind? (2) The shaft zombies (`AscShaft_A1_4`, `_5`) in the car's shaft: does one that drops onto the moving car **ride on its roof** (the engine, now: it grounds on the car's top frame and is carried to 17.6 m) or end inside the car on floor 15? (3) `GPE_Secret_Door` (`AFD09D14`): a character standing on it when it moves is carried with it.

## 9. Engine modules

`engine/src/LyN/CollisionObject` loads collision instances, materials and transforms; `dyn` implements character collision, analytic integration, swept tests, report selection, response and moving-ground carry. `zde` implements zone resources and queries. `motion` and `mot` implement rigid bodies and their library ([motion.md](motion.md) 10). The player's Steering/controller state belongs to [player.md](../player.md).

## 10. Verification

`zd_physics <Data> --wog M01M02_SafeHouseRoomSASS` runs the player's DYN with the reflected Steering parameters at fixed dt ([engine.md](../engine.md)). The checks cover embedded starts and the 1 mm skin, free fall, wall stops/sliding, steps below and above MaxStep, crossable masks, and moving collision. `ZD_DYN_BRUTE=1` compares the octree walk against every triangle; equal shared-edge contacts can name different triangles while producing the same position and speed. The DYN's max-step walk, the mesh adjacency and the sphere-against-triangle sweep are checked bit for bit against the exe's own code (the paragraph "Checked against the exe" in 2.4). The MOTION checks are listed separately in [motion.md](motion.md) 11.

## Appendix: queries, COB details, game materials, zones

This overlaps sections 1–3 above, with more detail. The numbering is its own (A.0 …).

### A.0. Big picture

There are **two independent collision/query systems** [V]:

| | LyN legacy ("ViD/COB") | in-house physics library (`physics::Interface`) |
|---|---|---|
| static geometry | COB modifiers (`.coi` → `.geo` mesh), octree per mesh | bodies in "Physics Main World" (from `.mtn`, [motion.md](motion.md)) |
| broadphase | LyN sweep-and-prune `SnP_Manager` (`DAT_00DBC3CC`) for COB↔DYN; **none** for rays (linear walk of all objects) | "Dynamic tree multi-threaded broad phase" (`FUN_008E2610`) |
| users | script natives `RAY_*`, `COB_*`, `DYN_*` (DYN = character controller spheres vs COB, section 2), `ZDE_*` natives | the gamecode DLL (545 refs to `g_physics_Interface` = DLL global `0x1039A0B8`); ZDE zones live in "Physics Zde World" |
| DLL calls | **0** calls to any `RAY_*`/`COB_*` native (abi_map `dll_call_sites`) | 7 query entry points used |

So for the player: movement collision = DYN spheres vs COB triangles (section 2); gamecode probes (projectile/impact rays, explosion overlaps, melee capsule casts, AI obstacle rays) = `physics::Interface` against the Main world; zone tests = `ZDE_*` natives against ZDE phantoms of the Zde world.

### A.1. COB (`.coi`, tag COB v27, class 0x14 = 20)

#### A.1.1 Class [V]
- Prototype ctor `FUN_006B3C40` (vtable `0xC9AE48`, sets `+0x10` type = 0x14), factory/create `FUN_006B9FF0` (vt+0x60, allocates **0x50** bytes). Loader `0x74CF40` builds a stack prototype and calls the factory. (`FUN_0074D300` / vtable `0xCA3BF0` / `FUN_0074FE20` is **DYN**, class 0x15, 800 bytes — used by the DYN loader `0x7B8770`.)
- Base modifier ctor `FUN_0063E740` (vtable `0xC94528`): `+0x0C` modifier flags (init 0x200F), `+0x10` class id, `+0x14` u16, `+0x20` owner OBJ.

| off | field | notes |
|---|---|---|
| +0x0C | mdf flags | ray needs `& 0x40002`, rejects `& 0x10000` (`0x74CB40`); `COB_FlagsSet` (`0x749FD0`) or/and-not |
| +0x20 | OBJ* owner | |
| +0x2C | `SnP_Reference*` (0x84-byte node from SnP pool `FUN_00BB6C40`, under the SnP manager mutex `*(*(DAT_00DBC3CC[1])+0x44)`) | `ref[0]`=OBJ, `ref[1]`=COB; box set by `FUN_006B3CB0` (geo BV × object matrix → `FUN_00B7FB60`, dirty `FUN_00B7F990`) [V code, SnP naming from JD4 `InitSnP__3COB` I] |
| +0x30 | K3D_geometric* (the `.geo`) | loaded by `zd_VISU_LoadCallback 0x54ABC0` |
| +0x34 | GameMaterialList* (layer 0, `.gml`) | loader `0x736F70` |
| +0x38 | GameMaterialList* (layer 1, `GMat_Sound.gms`) | same loader |
| +0x3C | u16 `mu16_Cob_Type` | |
| +0x3E | u16 (zeroed at load) | |
| +0x40 | u32 `mu32_Crossable` | `COB_CrossableGet/Set` `0x749C80/0x749E10` |

Vtable highlights: +0x10 destroy `0x6B9A50`; +0x28 `0x6BA170` returns 0x12000001; +0x60 create; +0x68 duplicate `0x6B9DA0`; **+0x6C ray cast `0x74CB40`**; +0x70 `0x74CAC0` → `FUN_005124E0` (local/world AABB of the mesh points, not a cast) [V]; +0x9C ChangeControlApply `0x6B9830` (creates/frees the SnP ref); +0xBC load request `0x74CEF0`; +0xC0 AfterLoading `0x74CE70`.

#### A.1.2 File format (loader `0x74CF40`) [V]
```
18-byte modifier header
[1<=v<=0x1A] skip 4
u32 .geo key            -> +0x30
u32 .gml key            -> +0x34
[v>=3] u32 2nd gml key  -> +0x38
[v>=2] u16 type -> +0x3C ; [v<=0x1A] skip 2       (v<2: type 0)
[v>=0x1A] u32 crossable -> +0x40                   (else 0)
FUN_007B1E90(type): type==1 frees the SnP ref (+0x2C)
[4<=v<=0x1A] FUN_007B1D60: legacy nav data (see 1.6), read and discarded
FUN_006ECC40 tail (0 bytes in all shipped files)
```
Survey of all **2,029 unique** `.coi`: all v27, all type 0, crossable 0 except 2 files = 0x2 (`DEC_MAP_SafeHouse_MC_Home_crossablepart`, `CG_Catacombs_BoutDeScotch`), gml = `GMat_LD_Basic.gml` (0x08025E1E) in 36, 2nd slot = `GMat_Sound.gms` (0x08026C4F) in 300, no trailing bytes. Reference table: one ref `{geo key, 0x10000001, role 18}`.

#### A.1.3 Type and crossable
- `mu16_Cob_Type`: rays only hit COBs whose type equals the global `DAT_00DAC49C` (`COB_RayCastTypeSet` `0x74B0B0` writes it; every RAY cast resets it to 0 via `FUN_0063C8C0`) [V]. AfterLoading: type 1 → registers itself as `world+0x54` (via `obj+0x54`); type 0 with a geo lacking adjacency → builds it (`FUN_0052A5D0`) [V]. JD4 names `SetCobType__3COB`, `mu16_RayCastType__3COB`; type 1 = navigation/world COB [I]. Shipped data only uses 0.
- Crossable is a bitmask. GML names: `Player Only Crossable` = 0x40000000, `NPC Only Crossable` = 0x80000000 (gmat id 1/2) [V data]. The COB `0x2` bit meaning not traced.

#### A.1.4 How `.geo` triangles become collision
The collision mesh is an ordinary `.geo` (K3D_geometric, loader `zd_K3D_geometric_Load 0x528190`). Runtime tables [V]:

| geo off | content | source |
|---|---|---|
| +0x2C / +0x30 | point count / points (vec3, 12 B) | CPU mesh |
| +0x68 / +0x6C | element count / elements (0x1C B: `+0` nTris, `+4` u16 material id, `+6` flags, `+8` tri array of 0x1E B = 15×u16, first 3 = point indices) | CPU mesh |
| +0x84 | `K3D_geometric_Octree*` (0x24 B) | file: `[v>=0x20] u16 nodeCount` then `FUN_0052AF40`: vec3 m_Min, vec3 m_Max, nodes {u8 qmin[3], u8 qmax[3] (×(max−min)/255), u16 info}; `info&3==0` leaf with `info>>2` lists {u16 element, u16 n, u16 tri[n]}; `info&3 = 1/2/3` internal with 2/4/8 children starting at node `info>>2` (`FUN_00512290`) |
| +0x88 | per-triangle edge adjacency (0x1C B: 3×u32 neighbour tri, 3×u16 neighbour element) | built at runtime `FUN_0052A5D0` (for mesh-walking "Reaper") |
| +0x8C | **per-triangle game-material ids**: per element {u32 n, ptr to n×(u16 layer0, u16 layer1)} | file section after the per-point streams: `u32 key` list until −1 (`FUN_0054ABA0`), `u32 flag`[→400 B normal-blend], `u32 (+0xC0)`, skip 4, **`u32 present` then per element `u32 n` + n×(u16,u16)** |

`FUN_00511E00(layer, elem, tri)` returns the u16 of that layer (0 when absent) [V]. n equals the element's triangle count on every file tested [V]. Octrees: `DEC_MAP_SafeHouse_MC_Home.PC.geo` 733 nodes (584 leaves, 6,918 tri refs, box = mesh bounds), `…_Inside` 251 nodes; small meshes (steel rack 10 tris, occluders, crossablepart) have none → brute force [V].

**Material resolution** [V `0x74CB40`, data]: layer-0 id → looked up (binary search by `m_id`, `FUN_00737480`) in the COB's `.gml` (+0x34); layer-1 id → in the 2nd list (+0x38 = `GMat_Sound.gms`). Missing list/id → default record `DAT_00D33B78` (static bytes: id −1, all 0, slide 1.0). Sample (200 COBs with lists): layer-1 ids 0,4,1,8,3,12,27,18 (Generic, Concrete, Dirt, Metal_Fence, Sand, Wood_Fence, Grass, Water_Medium); layer-0 ids 0,23,2,12,9. Safe House geos: all ids 0/0 and no lists attached.
So the per-triangle material comes from the `.geo` (not the element material id), the list from the `.coi`. The element's visual material id (`elem+4`) is exposed separately as `RAY_MatIdGet`.

#### A.1.5 Which world/broadphase
COBs are **not** in any physics-library world [V: no library calls in COB code]. They have an SnP reference (1.1) used by DYN collision (section 2). `RAY_CastWorld` does not use SnP: it walks every object of the ViD world list `+0x4180` (see 2.3).

#### A.1.6 ElemData/TriangleData/StaticWall/CrossableWall/Link
These labels (`0xCA8DE0…0xCA9040`, serializers `FUN_007B1760`, `FUN_00848FF0`, `FUN_00849270`, `FUN_008476E0`, `FUN_008474B0`) are the **legacy navmesh layer** (`tmpNavData.u16_Layer_Nb`, `pt_Layer->au32_forbidden_Gmat[8]`, `au32_crossable_Gmat[8]`, `f32_angle_slope`, per-element triangle walls/links) read by `FUN_007B1D60` only for COB v4..v0x1A into a temporary and freed (`FUN_007B1CB0`) [V]. All shipped `.coi` are v27 → never present, never used.

#### A.1.7 Safe House `.coi` [V data]
All v27, type 0, no gml, no 2nd list, crossable 0 unless noted.
- LA `Wor_ADD0ED19_0` (6): `PFB_Pr_BrL_Sta_Fur_SteelRack` (+`($7CD)`, `($7CD)_0`, `($60)`) → `Pr_BrL_Sta_Fur_SteelRack.PC.geo` 0xAFD080EC (10 tris); `…SteelRack01` (+`($7CD)`) → 0xAFD08101.
- LD `Wor_ADD10603_0` (24): `DEC_MAP_SafeHouse_MC_Home` → 0x5111421E (8 elements, 2,400 tris, octree 733 nodes); `…_MC_Home_Inside` → 0x51114A03 (809 tris, 251 nodes); `…_MC_Home_crossablepart` → 0xDAD037A9 (26 tris, **crossable 0x2**, geo has no gmat table); `DEC_MAP_SafeHouse_occluder01..13` → 0xDAD01F15…0xDAD01F5D (occluder01: 44 tris); `GPE_Loot_Cabinet01_Base`, `GPE_Loot_BedSide01_Base(+$DAD)`, `GPE_Loot_MetalRack(+$DAD, +$DAD_0)`, `GPE_Loot_MetalCloset`, `GPE_Door_MetalClassicBlue($DAD)_0` → loot/door geos.
- `GMat_LD_Basic.gml` sits in both archives (key 0x08025E1E) but no Safe House COB references it.

#### A.1.8 `.gml` / `.gms` (loader `0x736F70`, used for both slots) [V]
`GMat_Sound.gms` is itself a `GML_` v2 file (header tag), read by the same loader. v2 on disk per material 0x70: `u32 m_id, f32 slide, f32 bounce, u32 soundId, u32 param1, u32 param2, u32 crossable, f32 friction, f32 restitution, u32 queriesFlags, char[0x40] name (skipped), u32 editorFlags (skipped), u32 color (skipped)`; v<2 adds skipped words. In memory 0x2C: `+0 id, +4 soundId, +8 param1, +C param2, +10 crossable, +14 friction, +18 restitution, +1C queriesFlags, +20 physics-material handle (FUN_00736EE0 → physics::Interface vt+0x78(name, friction, restitution, queriesFlags)), +24 slide, +28 bounce`. List = `{entries*, count}` sorted by id.

**GMat_LD_Basic.gml** (29; all queriesFlags 0xFFFFFFFF, param1 0):

| id | name | crossable | snd | fric | rest | slide | p2 |
|---|---|---|---|---|---|---|---|
| 0 | Beton | 0 | 0 | 1.0 | 0.1 | 1.0 | −1 |
| 1 | Player Only Crossable | 0x40000000 | 1 | 0.5 | 0 | 1.0 | 0 |
| 2 | NPC Only Crossable | 0x80000000 | 2 | 0.5 | 0 | 1.0 | 0 |
| 5 | Slide | 0 | 5 | 1.0 | 0 | 0.8 | −1 |
| 9 | Grid | 0 | 9 | 0.5 | 0 | 0 | 0 |
| 10 / 11 | Metal Heavy / Light | 0 | 10/11 | 2.0/1.5 | 0.1/0.25 | 0 | 0 |
| 12 / 13 | Rubber / Wood | 0 | 12/13 | 6.0/1.0 | 0.5/0.2 | 0 | 0 |
| 15 / 16 | Death / Climb Allowed | 0 | 15/16 | 0.5 | 0 | 1.0 | 0 |
| 17 / 18 | Paffable_Stun / Paffable Surface | 0 | 17/18 | 0.5 | 0 | 1.0 | 0 |
| 19 | Physics Ragdoll default | 0 | 19 | 4.0 | 0.2 | 0 | 0 |
| 20 / 21 / 22 | Glasses / Projectile Grenade / Water | 0 | = id | 0.5 | 0/0.6/0 | 0/0/1.0 | 0 |
| 23 / 24 | ScannerOpacity / Projectile Flare | 0 | = id | 0.5 | 0/0.3 | 0 | 0 |
| 25..34 | Physics default / friction high / Ragdoll slide / full friction no restitution (fric 1000) / plastic / wood / fabric / cardboard / plastic bounce / glass | 0 | = id | 1,2,0.3,1000,1.5,2,3,2,1.5,0.2 | 0.2,0.2,0.2,0,0.2,0.1,0,0.1,0.3,0.3 | 0 | 0 |

**GMat_Sound.gms** (54, all physics fields default; soundId = id except `Ladder` 41→60 and `Flesh` 43→41): 0 Generic, 1 Dirt, 2 Gravel, 3 Sand, 4 Concrete, 5 Metal_Hard, 6 Metal_Sheet, 7 Metal_Hollow, 8 Metal_Fence, 9 Metal_Grid, 10 Wood_Hard, 11 Wood_Boomy, 12 Wood_Fence, 13 Wood_Creaky, 14 Glass, 15 Junk, 16 Porcelain, 18 Water_Medium, 19 Water_Puddle, 20 Mud, 21 Snow, 22 Water_Shallow, 23 Slim, 26 Bush, 27 Grass, 28 Leaf, 29 Matress, 30 Carpet, 31 Leather, 32 Fabric, 33 Plastic_Hard, 34 Plastic_Boomy, 35 Plastic_Tire, 36 Carton, 37–40 Zombie_Head/Body/Arm/Leg, 41 Ladder, 42 Meat, 43 Flesh, 50 None, 17/24/25/51–59 "_".
soundId → actual SFX: gamecode side (`rabbids::GMatManager` m_Materials / `rabbids::SFX_MaterialSetup`, e.g. `Shelter_tapisSol.reflx`): see [player.md](../player.md), Footsteps.

### A.2. LyN ray natives (`RAY_*`, `COB_*`) — engine only, unused by the DLL

#### A.2.1 Ray record `ViD_tt_RayCast` (global instance `DAT_00DAC500`, 0x54 B) [V]
Init `FUN_0063D130(ray, flags, dirVec, 1)` (JD4 `ViD::InitRayCast`).

| off | field |
|---|---|
| +0x00 | vec3 hit position (world) — `RAY_PosGet` |
| +0x0C | vec3 hit normal (world, normalized) — `RAY_NormalGet` |
| +0x24 | f32 max length = \|dir\| at init; on hit the hit distance |
| +0x28 | shape (−1) — `RAY_ShapeGet` |
| +0x2C | flags: bit0 **stop at first hit** (any-hit), bit1 **double-sided** (no back-face cull) |
| +0x30 / +0x34 | element / triangle of the hit — `RAY_ElementGet` / `RAY_TriangleGet`; `RAY_NodeGet` = `elem & 0xFF | tri << 8` |
| +0x38 / +0x3C | gmat* layer 0 / layer 1 of the hit triangle |
| +0x40 | element visual material id (u16 at `elem+4`) — `RAY_MatIdGet` |
| +0x44 | hit modifier (COB*) — return value of `RAY_CastWorld/Object` |
| +0x48 / +0x4C / +0x50 | cache: last hit modifier / element / triangle (tested first next time) |

#### A.2.2 Filter context (JD4 `ViD::AddFilter/ClearFilter`) [V]
Context = 5 categories × 16 entries × 0x14 B {u32 type, u32 a,b,c,d} + 5 counts at `+0x640`, size 0x654. Default context `world+0x6958` (`world = *0xD32724`). `SCR_AddFilter(type,a,b,c,d)` `0x667E20` → `FUN_0063C7C0` (category = `type & 0xFFFF`); `SCR_ClearFilter`/every RAY cast → `FUN_0063C8C0` clears the 5 counts **and** the COB ray type.
- cat 0 object (`FUN_0063CDB0`): 0x10000..0x40000 object must own a modifier of class a (/b/c/d) (`FUN_00633D90`); 0x50000 `obj+0x20` include/exclude masks a/b (a = −1: no include test); 0x60000 `obj+0x20 == a`; 0x70000 same on `obj+0x18`; 0x80000 same on `obj+0x14` (control flags); 0x90000/0xA0000/0xB0000/0xC0000 ignore object a (/b/c/d); 0xD0000..0x100000 reject objects owning class a (/b/c/d).
- cat 1 modifier (`FUN_0063CBF0`): 0x10001..0x40001 class ∈ {a..d}; 0x50001 class == a and `mdf->vt[0x2C](b,c,d)` (ZDE: custom bits `& b` and not `& c`, `0x75E340`); 0x90001 `u16 mdf+0x14 == a`.
- cat 3 gmat (`FUN_0063CA50`): 0x10003 gmat.crossable must hit mask a (unless −1) and not mask b.
- cat 4 COB (in `0x74CB40`): 0x10004 / 0x20004 on `cob+0x40`. **0x10004 falls through into the 0x20004 test and so always rejects** (`0x74CC1B`→`0x74CC30`) [V].
- Oddity [V]: the COB (cat 4) and gmat (cat 3) tests read the counts/entries of a **second context at `world+0x6FAC`** (= 0x6958 + 0x654), while SCR_AddFilter writes `world+0x6958`; nothing found writing 0x6FAC (`full.asm` grep) → from scripts only object/modifier filters work for rays [I].

#### A.2.3 `RAY_CastWorld` / `RAY_CastObject` [V]
- `RAY_CastWorld(vec* origin, vec* dirAndLength, int flags)` (`0x6C1A80`, script `0x6C1960`): init ray, normalize dir, `FUN_0063D350` (JD4 `ViD::b_RayCast`), clear filters, return hit COB (0 = miss). `RAY_CastObject(obj, origin, dir, flags)` (`0x6C1900`; the wrapper takes `obj` from the script's receiver slot `DAT_00DA77B0+0x24008`) → `FUN_00723500` (JD4 `OBJ::b_RayCast`).
- World cast: test the cached modifier first; then for **every object in `world+0x4180`** with modifiers (`obj+0x2C` count) and without `obj+0x14 & 0x10000`: object filter → `OBJ::b_RayCast`: for each modifier (`obj+0x28`): modifier filter → `mdf->vt[0x6C](origin, dir, ray, ctx)` (only COB implements it; base = `0xBC6580` returns 0). Result = **closest hit** (distance shrinks) unless flags bit0 → first hit. Cache updated unless `obj+0x18 & 0x10000000` or mdf flags `& 0x110`.
- COB cast `0x74CB40` (JD4 `COB::b_RayCast`): requires `obj+0x14 & 0x400` (set on every object in the Safe House/player worlds [V data]), mdf flags `& 0x40002`, not `& 0x10000`, `type == DAT_00DAC49C`, geo present; cat-4 filters; temporarily puts the COB's gml pointers in `ray+0x38/0x3C` for the triangle filter; calls **`K3D_geometric::b_RayCast` `FUN_00512940`** with per-element filter `FUN_0074CA50` (always 1) and, when cat-3 filters exist, per-triangle gmat filter `FUN_0074CA60`; on hit stores `+0x44`, `+0x40`, gmat pointers from the triangle's layer ids (1.4).
- Geo ray `0x512940`: ray into mesh-local space (inverse of `obj+0x74` matrix; direction renormalized; length kept); reject by the geo bounding volume (`geo+0x10` vt+0x2C, ray-vs-volume `FUN_00B77700`); test cached triangle; then octree (`geo+0x84`) recursive traversal `FUN_00512310` (quantized node box vs ray, leaves via `FUN_005135F0` with a per-triangle visited bitset `DAT_00D93CA0+0x308`), else brute force over elements/triangles with a 64-entry accepted/rejected gmat-id cache for the filter callback. **Transcribed 2026-11-11** (`K3D/Visual/GeometricRay.cpp`, without the filters: no engine caller passes them) and checked against the exe's own code under the emulator (`tools/geo_ray_golden.py`, `zd_physics --geo-ray-check`, regress `geo_ray`: 3,600 casts, bit for bit); its one engine user is the sound fields' area ray ([sound.md](sound.md#the-area-ray)).
- Triangle test `FUN_00513080`: N = (v1−v0)×(v2−v0); cull if dot(dir, N) > 0 unless flags bit1; per-axis reject of the segment [o, o+d·tBest] against the triangle's bounds; exact test `FUN_00B772E0` (JD4 `INT_b_FullRayTriangle` [I]); keep if t < tBest: store t, hit point (`FUN_004AB0C0`, world), normal = N through the matrix, normalized, elem/tri; scaled matrices (`matrix+0x8C & 1`) recompute distances in world units.
- Getters: `RAY_GMat_Geti(field, layer=0 only)` (`0x6C1D10`, table `0x6C1F14`): 0 gmat0.id, 1 gmat0.queriesFlags, 2 **gmat1.soundId**, 3 gmat0.param1, 4 gmat0.param2, 5 gmat0.crossable, 6 MatId, 7 gmat1.id, 8 gmat1.param1, 9 gmat1.param2; `RAY_GMat_Getf` (`0x6C1BB0`): 1 friction, 2 restitution, others 0. Both need hit modifier class 0x14.
- `RAY_Async*` (`0x6C04D0..0x6C1260`): slots of 0x738 B at `world+0x6944` (count `+0x694C`); `AsyncWorldCast(origin, dir, flags, …, 0x58-B param block, …)` copies the current filter context and COB type into the slot and returns `serial<<12 | slot` (reuses a finished slot, state 3); `AsyncUpdate(handle, origin, dir)` returns state (5 = invalid). Execution not traced.
- `RAY_ReaperCast` / `RAY_MeshReaperCast` → `FUN_006B7A40` (JD4 `COB_b_LaFaucheuse*`: walk along the mesh surface via the adjacency `geo+0x88`); results `DAT_00DAC4A8…` — not traced further.

#### A.2.4 `COB_*` natives [V] (64-bit ints in the ABI)
`COB_RayCastTypeSet(t)` → `DAT_00DAC49C`; `COB_TypeGet`; `COB_CrossableGet/Set(or, andnot)`; `COB_FlagsSet(or, andnot)` on `+0x0C`; `COB_GMATGetCrossable/Param2(cob, id)` look `id` up in `+0x34`; `COB_GMATGetSound(cob, id)` → `+0x38` list `.soundId`; `COB_TriGetGlobalVertices(cob, node = elem | tri<<8, out v0,v1,v2)` world-space; `COB_GeomElemTriangleNbGet`, `COB_GeomVertexNbGet/Get`, `COB_GeomTriangleVertexIndexGet`.

#### A.2.5 `DYN_ZDMTestCol(dyn, index)` `0x7B67F0` [V]
If `index < dyn+0x2A4` (ZDM count) returns `FUN_0074F3F0(index)`, else 0. Internals left to the DYN agent.

### A.3. `physics::Interface` (gamecode path)

Registered by `FUN_00609010` (name `0xC8FD70`), object `FUN_0063FB60` (vtable **`0xC94840`**, 0x170 B), exe global `DAT_00DA7798`; DLL global `0x1039A0B8` (set in `rabbids_Library_start`, `0x1000C463`) [V].

#### A.3.1 Vtable map [V decompiles; semantics I where stated]

| off | impl | meaning |
|---|---|---|
| +0x1C | `0x645820` | world(i): 0 "Physics Main World", 1 "Physics Zde World" (DLL: 52× world 0, never 1 found) |
| +0x2C | `0x645300` | `mdf+0x40` = physics object of a `.mtn` (class 0x44) modifier (its entity and bodies: [motion.md](motion.md) 4.1, 4.2) |
| +0x5C | `0x643C40`→`0x72B1E0` | a point-to-point joint (world, body, body, anchor A, anchor B): the hung zombie's rope ([motion.md](motion.md) 6); the other slots +0xC … +0x7C, +0x100 … +0x124: [motion.md](motion.md) 4.9 |
| +0x70 | `0x6445E0` | delete an object (the rope) |
| +0x78 | `0x643CD0`→`0x72BAC0` | create physics material (name, friction, restitution, queriesFlags) |
| +0x80 / +0x84 | `0x733560` / **`0x7336A0`** | **ray** vs one body / vs world |
| +0x88 / +0x8C | `0x7337F0` / `0x733930` | **sphere sweep** vs body / world |
| +0x90 / +0x94 | `0x733070` / `0x7331B0` | **capsule sweep** vs body / world |
| +0x98 / +0x9C | `0x732B00` / `0x732C50` | **box (OBB) sweep** vs body / world |
| +0xA0 / +0xA4 | `0x733A90` / `0x733C00` | **sphere overlap** vs body / world |
| +0xA8 / +0xAC | `0x7332C0` / `0x733400` | **capsule overlap** vs body / world |
| +0xB0 / +0xB4 | `0x732DB0` / `0x732F30` | **box overlap** vs body / world |
| +0xB8 | `0x644690` | release a result (generic `obj->vt[0](1)`, also at +0xC0…+0xF8 odd slots) |
| +0xBC / +0xC0 | `0x6441A0` / rel. | new/free **ray** (vtable `0xC94984`) |
| +0xC4 | `0x644220` | new sphere-sweep shape (`0xC9499C`) |
| +0xCC | `0x6440A0` | new capsule-sweep shape (`0xC949B4`) |
| +0xD4 | `0x644000` | new box-sweep shape (`0xC949CC`) |
| +0xDC / +0xE0 | `0x6442A0` / rel. | new/free sphere-overlap shape (`0xC949E4`) |
| +0xE4 | `0x644120` | new capsule-overlap shape (`0xC949F8`) |
| +0xEC | `0x644050` | new box-overlap shape (`0xC94A0C`) |
| +0xF4 / +0xF8 | `0x643FA0` / rel. | new/free **query params** (`FUN_006400A0(0, 0x52801, 0,0,0,−1,0,0,0)`, vtable `0xC94A20`) |
| +0xFC | `0x6446D0` | flush context n: execute queued queries (`FUN_0087EA90`→`FUN_008D2760`) and deliver results |
| +0x10C | `0x645530` | RagdollMaxCount (`DAT_00D32700`, 5; the enemy manager's ragdoll cap) |

Shape wrappers (vt+8 setter, vt+0xC alt setter, vt+0x10 commit into an embedded library descriptor whose vt[0] gives the library shape type) [V]:

| wrapper | vt+8 arguments | lib type |
|---|---|---|
| ray `0xC94984` | (vec origin, vec delta) → unit dir + length = \|delta\|; vt+0xC (origin, unitDir, length) | 4 (`0xC94820`) |
| sphere sweep `0xC9499C` | (f radius, vec origin, vec delta) | 0 (`0xC94828`) |
| capsule sweep `0xC949B4` | (vec a, f, f, vec b, vec delta) — centre/axis, radius, half-length [I on order] | 2 (`0xC94830`) |
| box sweep `0xC949CC` | (matrix, vec halfExtents, vec delta) | 1 (`0xC94838`) |
| sphere overlap `0xC949E4` | (vec centre, f radius) | 0 |
| capsule overlap `0xC949F8` | (vec, vec, f, f) | 2 |
| box overlap `0xC94A0C` | (matrix, vec halfExtents) | 1 |

Query params object (`0xC94A20`): `+0x10` query mask (default **0x52801**), `+0x14`, `+0x18`, `+0x1C`, `+0x20` (−1), `+0x24`, ignore list; vt+0xC(OBJ) adds every class-0x44 modifier's body of that object to the ignore list (`FUN_00732740`); vt+8 commit builds the 10-dword library filter at `+0x48` {mask, +0x14, +0x18, +0x1C, +0x20, +0x24, ignoreCount, ignoreArray, +0x08, …} (`FUN_00733D30`). Default filter when none given: `DAT_00D42790` = {−1, −1, 0, 0, −1, 0…}. The library keeps a shape when `(queryFlags & +0x10) != 0` and `(queryFlags & +0x18) == +0x18` (u64 any- and all-masks) and its material's `queriesFlags` (all 0xFFFFFFFF in the GML) pass +0x20 / +0x24 likewise; the ignore list holds library entities, a whole `.mtn` each [V: [motion_library.md](motion_library.md) 9].

Call form: `iface->vt[q](ctx, world, shape, maxHits, params)`. `ctx` = query context 0..n (`DAT_00DB5910 + ctx*0xA24`), `maxHits` = result capacity (`record+0x50 & 0x7FFFFFFF` sizes the hit arrays in `FUN_008D7AD0`) [V code; DLL passes 1 for rays (0 for the zombies' lines of sight), 0x10/0x20/0x32 for overlaps].

#### A.3.2 Library pipeline [V entry points, I on deeper semantics]
`0x7336A0` → `FUN_0087E790` (world cast; `FUN_0087E910` for the body variant) dispatches on shape type (0 `0x87DCB0`, 1 `0x87D6D0`, 2 `0x87D810`, 3 `0x87DA70`, 4 ray `0x87D990`), each queuing a 0x80-B record (`FUN_0087D4D0`/`FUN_0087CC00`) in the context's cast queue and returning a handle `(serial | ctx<<12 | 0x200)<<16 | index`. Overlaps go through `FUN_00881160` (world) / `FUN_008812B0` (body). `iface+0xFC(ctx)` runs the 9 per-context queues (`FUN_008D2760`: casts `FUN_008D1AE0`, others `0x8D1D60 0x8D15E0 0x8D10E0 0x8D24E0 0x8D2260 0x8D1FE0 0x8D1860 0x8D1360`) as parallel jobs (`FUN_0088AB60` with worker `FUN_008E1330` → `FUN_008D60E0` → world query `FUN_008DAA20` → broadphase / narrowphase), then the result wrapper (`FUN_00732100`, vtable `0xCA23B8`) copies hits out: casts `FUN_0087EAB0` (0x38-B hits → wrapper `0xCA23D8`), overlaps `FUN_00881400` (0x5C-B → `0xCA23F8`). The broadphase (`FUN_008E2610`, vtable `0xCB2900`) is a k-d tree of 0x40-byte nodes; its traversal, the narrowphase and the casts' algorithms are [motion_library.md](motion_library.md) 8 and 9.

Result API: `vt+0x10` whether the cast hit, `vt+0x14` count, `vt+0x18/+0x1C(i)` hit. The zombies' lines of sight (`0x10258600`, [../gameplay/zombies.md](../gameplay/zombies.md) 5.3) cast with maxHits 0 and read only `vt+0x10`; in the library a capacity of 0 is an "any hit" test that stops at the first hit found and keeps no record [V: [motion_library.md](motion_library.md) 9.2], as the engine's does (MOTION package 7). The hits are sorted by distance, an equal distance before the ones already kept. Cast hit (`FUN_007348A0`): `+4` the engine's entity (its vt+4 the `.mtn` modifier), `+8` the engine's body wrapper, `+0xC` the engine's shape wrapper, `+0x10` the shape's index, `+0x14` the triangle (original index) or a hull's face (−1 for primitives), `+0x18` the material's +0x10, `+0x1C` vec3 position, `+0x28` vec3 normal, `+0x34` f32 the distance in metres along the cast [V]. Hit methods: `+0x14` → owner **OBJ** (`0x734760`: `body->vt[4]()+0x20`), `+0x18` body object, `+0x0C` material value (`0x7347D0` → `FUN_00645540`: for mesh shapes (type 5) the triangle's material slot in the body's material list → `+0x20`), `+0x10` the game material (`0x7346F0` → `0x645210`), `+0x08` triangle material index (`FUN_00645760`).

**In the engine** (`Physics/Queries.cpp`): vt+`0x2C` answers a MOTION component's entity (`motion::PhysicsEntity`, its bodies `motion::PhysicsBody`: [motion.md](motion.md) 4) when MOTION runs, vt+`0x10C` its manager's `RagdollMaxCount` (5), vt+`0x5C` / `0x70` make and delete a point-to-point joint between two MOTION bodies (the hung zombie's rope, [motion.md](motion.md) 6); without MOTION's manager (the tools that don't run it) the cap is 0 and the entities are stand-ins whose effector commands do nothing and whose bodies' matrices (vt+`0x7C`) are their bones' [I] (deviations.md T37, T59); rays (vt+`0x84`; a ray's length, `+0x1C`, √ of the delta's squared length as `0x645E00` keeps it, which the finishing blow's sweeps read directly: `Ray::lengthGet` [I]), sphere sweeps (vt+`0x8C`) and capsule sweeps (vt+`0x94`, the shape vt+`0xCC` / `0xD0` with the setter vt+`0xC`: axis, radius, half-length, centre, unit direction, length, in the order the melee tests push them [I]) queue in their context and run at vt+`0xFC`. A ray, a sphere sweep and a capsule sweep (since MOTION package 7) are the library's on the bodies of its world ([motion_library.md](motion_library.md) 9, `MotionLibrary/Queries/`): every shape whose query flags answer its mask, at the bodies' own poses, the hits nearest first and at most the cast's count (the pistol's bullet asks for 3, [../gameplay/firearms.md](../gameplay/firearms.md) 4.2), a cast with room for no hit the any-hit test; the ignore list by MOTION entity (params vt+`0xC`, `0x732740`); each hit with its body wrapper, its object (its MTN modifier's, or for a level component the world doesn't run, the level object or its stand-in, T22), its body's kind (the MTN's rank among its object's, `0x72DE40` → `0x7510C0`), its body's index (the part, `0x725990`), its shape, its surface (vt+`0xC`, `0x645540`) and its game material (vt+`0x10`, `0x7346F0` → `0x645210`: the shape's `+0x10`, a mesh triangle's layer-0 id in its `.geo`'s per-triangle game materials, `0x645280`). `ZOMBI --headless --ray` / `--ray-eye` cast probes through it (the regression's `physics_rays`: from the eye in the Safe House subway the roaming zombie's head, body 6, sound 37, game material 19, 1.13 m out, before the tunnel's far end; along the floor two shapes of another zombie; down, the floor with its game material). The box overlaps (vt+`0xB4` against a world, `physics::Queries::overlapBoxWorld`, and vt+`0xB0` against a list of bodies, `overlapBoxBodies`, with the box shape vt+`0xEC` / `0xF0`, `boxNew`) are the library's (`mot::overlapBoxWorld`, [motion_library.md](motion_library.md) 9.3) and are asked by the engine itself: a body that switches its collision on or leaves keyframed, and the disabled pairs' re-test ([motion.md](motion.md) 3, The ignored overlaps); the DLL's one caller of vt+`0xB4` (A.3.3) isn't mirrored in the gamecode yet (it would use the same methods).

#### A.3.3 DLL usage [V: a scan of the DLL]
Offsets used: +0x84 ray-world 40×, +0x80 ray-body 4×, +0x8C sphere-sweep 4×, +0x94 capsule-sweep 1×, +0x9C box-sweep 1×, +0xA4 sphere-overlap 5×, +0xB4 box-overlap 1×; no capsule overlap, no body-variant sweeps/overlaps.
- `FUN_1003C2E0` (projectile): ray from `pos − 0.6·dir`, delta `2·dir`, mask 0x50801, ignore shooter; world 0, maxHits 1; hit OBJ → its `.mtn` body → impulse `vt+0x34`.
- `FUN_10040A00` (vertical probe of some entity, not the player controller): two rays in ctx 2 (`up` = `DAT_1035C0E8`): from `pos+15·up`, delta `−30·up`, mask **0x40000**; and from `pos+0.25·up`, delta `−0.5·up`, mask **1**; compares the first hit's `vt+0xC()` value with 0x12/0x13/0x14, records the hit position (`hit+0x1C`) and plays one of two sound keys (0x4B9000AC / 0x4BD038BC).
- `FUN_10045570`: ray (vt+0xC form) from a stored origin/dir/length, mask default; stores hit pos/normal/material and bone node (body sub-index, shape index).
- `FUN_1001F0B0` (not the explosions: `sharedLib::TriggerExec`'s `Exec_AddSphereImpulse`, a script exec): sphere overlap (centre, radius), maxHits 0x32, default mask; impulse with linear falloff on non-fixed bodies. The explosions' is `FUN_100407A0` (`Effect_Explosion`: mask 0x110800, 0x10 hits, central impulses × (1 − 0.3·d/R); [motion.md](motion.md) 6). `FUN_10064B00`, `FUN_10070E70` (maxHits 0x20), `FUN_100244C0`: other sphere overlaps.
- Capsule sweep: generic helper `FUN_100685C0` (`[0]` shape, `[1]` params, `[2]` result); the only capsule users are `rabbids::Weapon_Entity_HandToHand` fields `m_CapsuleCast_Radius/Length`, `m_SphereCast_Radius/Size` (registered in `FUN_10068670`) → **melee hit detection, not the player's ground probe**.
- `rabbids::ObstacleAvoidance::m_StaticGeometryRaycastOffset` (`FUN_1013A940`) → AI.
- Query masks seen in the DLL: 0x801, 0x800, 0x803, 0x2, 0x1, 0x40000, 0x10000, 0x10801, 0x50801, 0x110800 (default 0x52801). Bit meanings open.
- `FUN_10282250` (the player's steering, the ground snap): ray from the feet, delta (0, 0, −0.5), default params with the puppet ignored, world 0, maxHits 1; the hit's normal (`+0x28`) is taken off the steering's direction. Otherwise the player's grounding comes from DYN reports (`DYN_HasGroundReport`, `DYN_ReportGet*`, section 2.7).
- `FUN_102A9050` (`rabbids::GMatManager`, the footsteps' and landing's surface): ray from `start − 0.5·dir`, delta `dir × m_Direction_CoefAdd` (1.5), default params with the given object ignored, world 0, maxHits 1; the first hit's object (vt+0x14), surface (vt+0xC, `0x645540`) and position (`+0x1C`, when asked).

### A.4. ZDE zones (`.zde`, tag ZDE v7, class 0x13 = 19)

#### A.4.1 Format (loader `0x80B220`) [V code + all 2,607 unique files parse to 0 leftover]
```
18-byte modifier header
[v!=0] u32 bitfield   -> layer (+0x30) = index of lowest set bit of (bitfield & 0xFF); >4 -> 1; default 1
u8  shape             -> +0x32 (0 sphere, 1..3 box; v==1: 3->2, 2->1)   (FUN_0075DBD0)
u8  flags             -> +0x34
[v>=4] u8             -> +0x35
u32 m_designFlagsInit -> +0x3C, copied to +0x38 (custom bits)
[3<=v<=4] skip 4
[v>=5] u32 m_configIndex   read and DISCARDED (FUN_00519660 with null dest)
shape 0: f32 radius (+0x50), vec3 t_Center (+0x44), skip 4          (FUN_00548850)
shape 1..3: vec3 t_Min (+0x50), vec3 t_Max (+0x5C), vec3 t_Center (+0x44), skip 4   (FUN_00548740)
[v<=6] skip 4
[v>=6] u32 m_doesAffectNavmesh (+0x1AC), u32 navmeshAffectedLayerMask (discarded), u8 areaTypeMask, u8 areaOperation, u8 areaPriority (discarded)
FUN_006ECC40 tail (0 bytes)
```
Box extent convention [V `0x75E6E0` + data]: local box = centre `t_Center + (t_Min+t_Max)/2`, half-extents `(t_Max−t_Min)/2` (min/max are relative to t_Center; e.g. door zones t_Center (0.628, 0, 1.246), min (−0.63,−1.255,−1.231), max (0.626,1.27,1.27)).

#### A.4.2 Runtime [V]
- Object 0x1B0 B, ctor `FUN_0075C8A0` (vtable `0xCA49E0`, 2nd vtable `0xCA4AB8` at +0x2C), create `FUN_0075CC10`. Fields: `+0x30` layer (`ZDE_LayerGet/Set`), `+0x32` shape (`ZDE_TypeGet`), `+0x34` flags (`ZDE_FlagsGet/Set` or/andnot), `+0x38` custom bits (`ZDE_CustomBitsGet/Set`), `+0x3C` design flags init, `+0x40` physics object, `+0x44` shape data, `+0x68` last-applied copy, `+0x1AC` affects-navmesh.
- flags bit0: don't apply the object's scale (`0x77569F` skips scaling when set) [I]; bit1 disabled; bit3 set by ChangeControlApply (`0x75CA50`, object applied).
- Physics: `FUN_0075CC90` creates a library object (`FUN_0072CE40(name,1)`: world index 1 [V `0x72C0C0`'s +0x10], → `+0x40`, `FUN_00724F00`: `0x8801F0` a rigid body and the wrapper `0x7237B0`; vt+`0xFC`(1) keyframed, `FUN_00878C80(…,1)` the phantom flag, `0x79BAC0(1)` the overlap reports, `0x79B8B0(0)` the flag 0x80 off); shape set by `FUN_0075EC10` (sphere `FUN_00735850(name, radius)`, box `FUN_00736270(name, halfExtents)`) and positioned by `FUN_0075E6E0`. It is added to its world (`body->vt[0x18]`) only when `!(flags&2) && (flags&8) && !affectsNavmesh`, else removed (`vt[0x1C]`) (`FUN_0075E3B0`, which also hands the zone's second vtable `+0x2C` to the world's list with 0x2000, whose methods are all empty). Layer → collision layer/bit (`FUN_0075E5D0`): 1 → 8/0x100, 2 → 9/0x200, 3 → 10/0x400, 4 → 17/0x8000. The pre-frame drive `0x75E4E0` is called through the entity's vt+8 from `0x731070`.
- `ZDE_OverlapBvPos(zde, pos)` `0x80A610` → `FUN_00775D90`: zone active (`FUN_00775DE0`) and `body->vt[0x94](pos)` point-inside test.
- `ZDE_OverlapSnPBvBvGetAllObj(zde, OBJ*[] out, max)` `0x80A9F0`, `…GetAllMdf` `0x80A7F0` (returns modifiers), `…SnPBvPosGetAllObj` `0x80ABF0` (additionally requires the other object's **pivot** inside the zone): all → `FUN_007752E0`: iterate the zone body's overlap list (`body->vt[0x28](0)`, entries 16 B at `+0x6C`, count `+0x70`, entry type 3 skipped), keep entries whose object is active (`FUN_00602FE0`) and passes the object/modifier filters of the default filter context, de-duplicate, stop at `max`; then clear the filters. "SnP" is a JD4 leftover; overlaps come from the physics library pairs [V: the zone body is a library body in world 1, `0x75CC90`; walked after the post-frame's report remake, `0x799780`].

#### A.4.3 Player kit zones (`Wor_F6000AA9_0`) [V data]
All v7, configIndex 0, affectNavmesh 0, nav area (1,0,50), b35 0 unless noted.

| file (key) | layer (bitfield) | shape | flags | design | geometry (object space) |
|---|---|---|---|---|---|
| Puppet_HM_First.zde (0xA8D0049C) | 3 (0x8) | sphere | 0 | 0 | r 0.5, c (0,0,0.5) |
| Puppet_HM_First_0.zde (0xA8D0049D) | 2 (0x4) | sphere | 0 | 0 | r 2.5, c (0,0,0.5) |
| Puppet_HM_First_1.zde (0xA8D0049E) | 2 (0x4) | box | 0 | 0 | min (−0.45,−0.35,−0.05) max (0.45,0.35,1.1) c 0 |
| Puppet_HM_First_Foot.zde (0x5AD057AC) | 1 (0x2) | sphere | 0 | 0x20 | r 0.13, c (0,0,0.1) |
| CAM.zde (0x44D019C1) | 2 (0x4) | box | 0x9, b35 1 | 0 | min (−0.15,−1,−0.15) max (0.15,40,0.15) c 0 (a 41 m beam along +Y, the sight axis) |
`CineCAM_mesh.zde` = same box as CAM, flags 0x1. The `($38D)` and Daren third-person copies are identical except `Puppet_Daren_Third_1` design 0x6.

#### A.4.4 Survey (2,607 unique)
Layer 4: 1,115, 1: 763, 2: 628, 3: 101. Shape box 2,547, sphere 58, shape 2: 2 (minimap managers). flags 9: 2,058, 1: 522, 0: 27. designFlags 0 (2,585), 0x20 (16: feet, `LD_ZDE_Zone_Clear`…), 0x6 (6: puppets). configIndex 0..9 (1 doors, 2 no-player/zombie, 3 cinematics, 5 sound, 6 AI DL, 7 nav doors, 8 minimap nav area, 9 AI resource spawner) — discarded on PC. affectsNavmesh 1 in 479 (never in the physics world).

### A.5. DLL use of the native query ABI [V: a scan of the DLL]
`RAY_*`, `COB_*`, `DYN_ZDMTestCol`: 0 sites. ZDE: `ZDE_OverlapBvPos` 15 (e.g. `FUN_10033AC0`: for ranks 0..4 `OBJ_MDFGet(obj, 0x13, rank)`, `MDF_IsApply`, then `ZDE_OverlapBvPos(zde, pos)` → "is pos in any of my zones"; also `0x1008DA80`, `0x101060B0`, `0x10146AD0`, `0x1016A9D0`, `0x10179910`, `0x1017B590`, `0x10286F70`…), `ZDE_OverlapSnPBvBvGetAllObj` 12 (`0x10022130`, `0x10030670`, `0x10041610`, `0x10043740`, `0x10065F00`, `0x10152730`…), `…GetAllMdf` 8 (`0x10012D00`, `0x1008DA80`, `0x100953D0`, `0x10131FF0`…), `ZDE_OverlapSnPBvPosGetAllObj` 3 (`FUN_10031250`: the object's first ZDE, out array of 30 (`0x1E`), then checks each hit object's gamecode instance (class 0x45) against two targets).

### A.6. Proposed names (not applied)
Exe: `zd_COB_Construct 0x6B3C40`, `zd_COB_Create 0x6B9FF0`, `zd_COB_Load 0x74CF40`, `zd_COB_SetType 0x7B1E90`, `zd_COB_SkipLegacyNavData 0x7B1D60`, `zd_COB_RayCast 0x74CB40`, `zd_COB_GetBoxes 0x74CAC0`, `zd_COB_UpdateSnPBox 0x6B3CB0`, `zd_COB_ChangeControlApply 0x6B9830`, `zd_COB_AfterLoading 0x74CE70`, `zd_COB_FilterElement 0x74CA50`, `zd_COB_FilterTriangleGmat 0x74CA60`, `zd_GMAT_LoadList 0x736F70`, `zd_GMAT_Find 0x737480`, `zd_GMAT_CreatePhysicsMaterial 0x736EE0`, `zd_GEO_GetTriangleGmatId 0x511E00`, `zd_GEO_RayCast 0x512940`, `zd_GEO_RayCastOctreeNode 0x512310`, `zd_GEO_RayCastOctreeLeaf 0x5135F0`, `zd_GEO_OctreeChildren 0x512290`, `zd_GEO_RayTriangle 0x513080`, `zd_GEO_BuildAdjacency 0x52A5D0`, `zd_OCTREE_Load 0x52AF40`, `zd_ViD_InitRayCast 0x63D130`, `zd_ViD_RayCast 0x63D350`, `zd_OBJ_RayCast 0x723500`, `zd_ViD_AddFilter 0x63C7C0`, `zd_ViD_ClearFilter 0x63C8C0`, `zd_ViD_CopyFilter 0x63C930`, `zd_ViD_FilterObject 0x63CDB0`, `zd_ViD_FilterModifier 0x63CBF0`, `zd_ViD_FilterGmat 0x63CA50`, `zd_VEC_Normalize 0x498B70`, `zd_ZDE_Construct 0x75C8A0`, `zd_ZDE_Create 0x75CC10`, `zd_ZDE_Load 0x80B220`, `zd_ZDE_SetShapeType 0x75DBD0`, `zd_ZDE_CreatePhysics 0x75CC90`, `zd_ZDE_RebuildShape 0x75EC10`, `zd_ZDE_UpdateShape 0x75E6E0`, `zd_ZDE_ApplyLayer 0x75E5D0`, `zd_ZDE_UpdateActive 0x75E3B0`, `zd_ZDE_TestCustomBits 0x75E340`, `zd_ZDE_GetPhysicsShape 0x75D330`, `zd_ZDE_IsActive 0x775DE0`, `zd_ZDE_PointInside 0x775D90`, `zd_ZDE_CollectOverlaps 0x7752E0`, `zd_PHYS_Interface_Construct 0x63FB60`, `zd_PHYS_QueryParams_Construct 0x6400A0`, `zd_PHYS_QueryParams_Commit 0x733D30`, `zd_PHYS_QueryParams_IgnoreObject 0x732740`, `zd_PHYS_Ray_Set 0x645E00`, `zd_PHYS_CastRayWorld 0x7336A0`, `zd_PHYS_CastRayBody 0x733560`, `zd_PHYS_CastSphereWorld 0x733930`, `zd_PHYS_CastCapsuleWorld 0x7331B0`, `zd_PHYS_CastBoxWorld 0x732C50`, `zd_PHYS_OverlapSphereWorld 0x733C00`, `zd_PHYS_OverlapCapsuleWorld 0x733400`, `zd_PHYS_OverlapBoxWorld 0x732F30` (body variants likewise), `zd_PHYS_Result_Construct 0x732100`, `zd_PHYS_FlushQueries 0x6446D0`, `zd_LIB_CastWorld 0x87E790`, `zd_LIB_CastBody 0x87E910`, `zd_LIB_QueueQuery 0x87D4D0`, `zd_LIB_RunQueries 0x8D2760`, `zd_LIB_RunCastBatch 0x8D1AE0`.
DLL: `g_physics_Interface 0x1039A0B8` (already so named), `rabbids_Query_CapsuleCastRun 0x100685C0`, `rabbids_Projectile_ImpactRay 0x1003C2E0`, `rabbids_Explosion_ApplyImpulses 0x1001F0B0`, `rabbids_IsPosInOwnZdes 0x10033AC0`.

### A.7. Open questions
1. ~~Library filter semantics~~: traced ([motion_library.md](motion_library.md) 9.2). Left: the names of the mask bits.
2. Second filter context `world+0x6FAC` read by the COB/gmat filters: who fills it (async rays?).
3. `obj+0x14` bit 0x400 meaning (required by COB rays; set on all objects checked).
4. COB crossable bit 0x2 and COB type 1 in practice (no shipped data uses type 1).
5. ~~Library narrowphase, sweeps and the tree's traversal~~: traced ([motion_library.md](motion_library.md) 8, 9).
6. `RAY_Async*` execution site; `RAY_*Reaper*` (`FUN_006B7A40`) semantics.
7. Where gamecode maps `GMat_Sound` soundId to footstep/impact SFX (`rabbids::GMatManager`, `SFX_MaterialSetup`): answered in [player.md](../player.md), Footsteps.
