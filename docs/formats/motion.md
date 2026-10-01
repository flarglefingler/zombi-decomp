# MOTION: the rigid-body engine (`.mtn`)

[V] = checked in code or data (address/sample given), [I] = inferred. Collision for characters (COB/DYN), the zones and the queries are in [physics.md](physics.md).

## 0. Result of the parser

- A parser of the format consumes **all 18,780 unique .mtn in the game exactly to the end** (18,831 index entries; all MOTI v56), incl. the 582 in
  `Wor_ADD0ED19`, 47 in `Wor_ADD10603`, 6 in `Wor_F6000AA9`. [V]
- For every .geo key inside a shape, section 2 has `{key, 0x10000001, role = byte offset of the key in section 1}`: 0 mismatches over the game. [V]
  Other inline keys use the same scheme: gml at section offset 0x12 (role 18), mat at 0x16 (role 22), sounds, constraint owner keys. [V: Zombie_puppet_skeleton.mtn refs]

## 1. File layout (section 1, disk order, v56 path only)

All `u32`/`f32` LE. "mem" = offset in the runtime object. Loader chain: `FUN_007c8320` (top), `FUN_006ecc80` (modifier header),
`FUN_0073e250`/`FUN_0073f990` (bodies), `FUN_007a7090`/`FUN_007a7be0` (shapes), `FUN_007c3170`/`FUN_007c3f10` (constraints),
`FUN_007a0d70`/`FUN_007a1ba0`/`FUN_007a1d10` (effectors). [V]

### 1a. Modifier header (18 bytes, `FUN_006ecc80`) [V]
| type | label | notes |
|---|---|---|
| u32 | magicnum | 0xC0DEC0DE |
| u16 | mu16_MDF_Version | 4 |
| u32 | mu32_Flags | 0x5 (12,832), 0x25 (5,734), 0x4005, 0x4025, 0x4, 0x24; loader ORs 2 and 8 |
| u16 | u16Type | 68 (= modifier type 0x44, = object reference role 68) |
| u16 | mu16_ID | 0 (3 files: 1) |
| u32 | ref key | `FUN_005ebb50`, flags 0x10000000 ("mh_Prefab_OriginalMdf"-like; nonzero in 7,960 files) |

### 1b. Motion modifier body of the file (`FUN_007c8320`) [V]
Modifier object: 0xE0 bytes, ctor `FUN_00750110`, vtable `0xCA3CD8`, `+0x10 = 0x44`.
| type | label | mem |
|---|---|---|
| u32 | gml key (m_ref.m_key, `FUN_00736f70`) | +0x44 |
| u32 | .mat key (`zd_MAT_LoadCallback`) | +0x48 |
| u32 | m_contactAnalyze | +0xA0 |
| u32 + n×u32 | soundBodiesCount, m_contactAnalyzeBodies[i] | vector +0xA4 (data +0xA8, count +0xAC) |
| f32 | m_contactAnalyzeImpactWhileContactThreshold (def 1.0) | +0xB4 |
| f32 | m_contactAnalyzeMovementVelocityThreshold (0.3) | +0xB8 |
| f32 | m_contactAnalyzeMovementVelocityHysteresis (0.2) | +0xBC |
| f32 | m_contactAnalyzePersistenceDuration (0.5) | +0xC0 |
| u32 | m_soundsOnContacts | +0xC4 |
| 3×(u32,u32) | sound key, m_soundFileType[i] | +0x4C+4i, +0x58+4i |
| u32 | m_soundImpactStopsOtherSounds | +0xC8 |
| f32 | m_skeletonExtractionPeriod (-1; one file 2.0) | +0xCC |
| u32 + bodies | bodiesCount, then per body: u32 u32BodyType + body (1c) | vector +0x30 (data +0x34, count +0x38) |
| u32 + constraints | constraintsCount, per constraint u32 constraintType + (1e) | vector (data +0x84, count +0x88) |
| u32 + effectors | effectorsCount, per effector (1f) | vector (data +0x94, count +0x98) |
| u32 | m_editorFlags (1; 3; 5) | +0xD0 |

### 1c. Body (`FUN_0073f990`, then type tail = body vt+0x14) [V]
Body base ctor `FUN_0073c050` (vtable 0xCA2E84), +0x10 physics-wrapper body, +0x14 owner modifier, +0x18 type, shapes vector data +0x20/count +0x24.
| type | label | mem | default |
|---|---|---|---|
| f32 | m_sleepingLinearVelocity | +0xB4 | 0.5 |
| f32 | m_sleepingAngularVelocity | +0xB8 | 0.5 |
| f32 | m_sleepingStillDuration | +0xBC | 0.5 |
| f32 | m_linearDamping | +0xC0 | 0 |
| f32 | m_angularDamping | +0xC4 | 0 |
| u32 | shapesCount | | |
| u32 | m_linkedEntityType (1 = skeleton bone) | +0x2C | 0 |
| u32 | m_boneChannel (32-bit bone channel id, e.g. 0xDED10611) | +0x30 | 0 |
| u32 | m_parentBodyIndex (-1 none) | +0x34 | -1 |
| u32 + n×u32 | childrenCount, childIndex | children vector | |
| f32 | m_mass | +0xAC | 0 |
| f32 | m_density (**×1000 = kg/m³**) | +0xB0 | 0.05 |
| vec3 | m_localCenterOfMass | +0xA0 | |
| f32 | m_shootSensibility | +0xC8 | 0.4 |
| f32 | m_floatingZonesSensibility | +0xCC | 0.4 |
| f32 | m_repulsiveZonesSensibility | +0xD0 | 1.0 |
| f32 | m_doorZonesSensibility | +0xD4 | 1.0 |
| u32 | m_flags | +0xD8 | 0 |
| u32 | m_editorFlags | +0xDC | 0 |
| shapes | shapesCount × {u32 u32ShapeType + shape (1d)} | | |
| tail | body-type data, see below | +0xE0.. | |

`u32BodyType` (factory `FUN_0073e250`, class size, vtable, world-side create = body vt+0x0C):
| id | meaning | size / vtable | create | tail (vt+0x14) |
|---|---|---|---|---|
| 0 | static | 0xE0 / 0xCA2EA0 | `FUN_0073eab0` -> `FUN_007250b0` -> lib `FUN_00878d90` | none (`0x61dac0`) |
| 1 | dynamic | 0xE0 / 0xCA2EBC | `FUN_0073e5c0` -> `FUN_00724f00` -> lib `FUN_008801f0` | none |
| 2 | dynamic, keyframed/kinematic [I] | same class as 1 | same | none |
| 3 | floating zone (water) | 0x130 / 0xCA2ED8 | `FUN_0073e630` | `FUN_0073fe40` |
| 4 | repulsive zone | 0x100 / 0xCA2EF4 | `FUN_0073e8c0` | `FUN_00740140` |
| 5 | door zone | 0xF0 / 0xCA2F10 | `FUN_0073e4e0` | `FUN_0073fdf0` |

Type 1 vs 2 [V code, I meaning]: `FUN_00742d10` calls wrapper vt+0xFC(`type == 2`) (= `FUN_00729350` -> lib body vt+0x44, sets a body/shape bit), and loaders of v<0x24 turned type 1 + flag 0x10 into type 2. Type 2 is used by everything that animation or scripts drive: player/NPC capsules, ragdoll bones, doors, drawers, closet doors, metal bars. Type 1 is the `PFB_GPE_PHY_*` props.

Tails:
- floating zone (`0x73fe40`): u32 visualFxCount + n×u32 key (+0xE0..), u32 soundFxCount + n×(u32 key +0xF0, u32 m_floatingZoneSoundFxFileType +0xF4), then f32 Density +0xFC, AppliedLinearHorizontalDamping +0x100, AppliedLinearVerticalDamping +0x104, AppliedAngularDamping +0x108, VelocityUpMaxNorm +0x10C, AppliedSleepingLinearVelocity +0x110, AppliedSleepingAngularVelocity +0x114, AppliedSleepingStillDuration +0x118, WavePeriod +0x11C, WaveHalfAmplitude +0x120, WaveSpeed +0x124 (all `m_floatingZone*`).
- repulsive zone (`0x740140`): f32 m_repulsiveZoneStrength +0xE0, RotationFactor +0xE4, CentrifugalInfluence +0xE8, MovementInfluence +0xEC; u32 AdaptToSkeletonBoneA0/A1/B0/B1 +0xF0..+0xFC.
- door zone (`0x73fdf0`): f32 m_doorZoneRotationStrength +0xE0, m_doorZoneCentrifugalStrength +0xE4.

Body `m_flags` bits, from the setters `FUN_0073e0f0` calls [V code]: `0x1` apply m_mass and read density back (clear: apply m_density, read mass back; `FUN_00742df0`/`FUN_00742a30`); `0x4` apply m_localCenterOfMass (clear: automatic COM, `FUN_00742970`); `0x2` -> wrapper vt+0xE4; `0x8` -> vt+0xB8(!bit); `0x20` -> vt+0xB0; `0x40` -> vt+0xDC(!bit); `0x80` -> vt+0xEC (654 of the 768 type-1 bodies); `0x100` -> wrapper flag 0x10; `0x800` -> `FUN_00729a10` (doors); `0x1000` -> `FUN_00728ff0`. Meanings not traced.
Mass check [V]: `PFB_GPE_PHY_DetergentDrum` box 0.268×0.13×0.402 m × density 0.2139×1000 = 2.995 kg, file m_mass 3; `PaperCupBottle` 0.5 kg likewise.

### 1d. Shape (`FUN_007a7be0`, type data = shape vt+0x10) [V]
Shape factory `FUN_007a7090`; class sizes 0x98/0xA0.
| type | label | mem |
|---|---|---|
| u32 | gameMaterialID (id in the .gml; -1 none) | +0x10 |
| u32 | soundMaterialID | +0x14 |
| … | type data | +0x90.. |
| u32 | m_flags | +0x88 |
| u32 | m_editorFlags | +0x8C |
| u32 | m_collisionGroup (0..19) | +0x68 |
| u64 | m_collisionRules | +0x70 |
| u32 | m_collisionLocalGroup | +0x78 |
| u32 | m_collisionLocalRules | +0x7C |
| u64 | m_queryFlags | +0x80 |
| mat44 | m_transformInBody (row-major, translation in row 3) | +0x1C |

`u32ShapeType`:
| id | shape | vtable | type data | library create |
|---|---|---|---|---|
| 0 | sphere | 0xCA880C | f32 radius (+0x90) | `FUN_00735850` -> `FUN_0087a970` |
| 1 | box | 0xCA883C | vec3 halfExtents (+0x90) | `FUN_00736270` -> `FUN_0087a690` |
| 2 | capsule | 0xCA8824 | f32 radius (+0x94), f32 halfLength (+0x90) | `FUN_00735e90` -> `FUN_0087a800` |
| 3 | triangle mesh from .geo | 0xCA8884 | u32 .geo key | `FUN_007a7430` -> `FUN_00736a80` -> `FUN_00881d10` |
| 4 | convex hull from .geo points | 0xCA886C (ctor 0x7A6DC0, which Ghidra calls "CBlobProperty") | u32 .geo key | `FUN_007a7360` -> `FUN_007366e0` -> `FUN_00881980` (margin 0.03) |

`m_flags` 0x8: rules recomputed from the group table; 0x10: query flags from the group table (`FUN_007a82a0`); every shape has both (0x18), plus 0x1 (door zones, 249) or 0x4 (props, 190). [V]
Capsule halfLength is half the cylinder part [V: Puppet_HM_First_Capsule mass 1309 = 1000·(π·0.5²·1.0 + 4/3·π·0.5³)].

**How the geometry gets in** [V]: the shape's .geo key is loaded with `zd_VISU_LoadCallback` into shape+0x90 (`FUN_007a8130`). Type 3 (`FUN_004cc020`, cached at geo+0xE0): the geo's CPU points (geo+0x30, count +0x2C) and, per element (+0x68 count, +0x6C array, 0x1C each), the first index triplet of each 30-byte (15×u16) triangle, i.e. the point indices. Type 4 copies all points into a hull (`FUN_00881980`). Both are scaled by the object's scale (`FUN_004b5c50` on obj+0x74).
**Render mesh or proxy**: comparing each .mtn's .geo with its object's .vii .geo in the two Safe House worlds gives 554 same, 49 different, 15 objects with no visual (ADD0ED19: 535 / 46 / 0; ADD10603: 19 / 3 / 15). [V: data] Level art uses the **render mesh**. The differences are the `_lod0` mesh of a `.lod`, a sibling variant, or a proper proxy: `Pr_BrL_Sta_Fur_SteelRack` collides with a 2,675-byte geo (render mesh 182,804 bytes), and `GPE_Loot_*_BaseCOL` use 2,675-byte box-like geos. Collision-only meshes with no visual: `DEC_MAP_SafeHouse_MC_Home` (533 KB), `_MC_Home_Inside`, 13 `DEC_MAP_SafeHouse_occluderNN`, all group 0.

### 1e. Constraint (`FUN_007c3f10`, factory `FUN_007c3170`: base 0x2C + info) [V]
u32 owner-object key (raw, reference flags 0x10000001: the `.obj` owning the target motion modifier, e.g. `Collector_puppet.obj`), u32 attachedModifierRank (which type-0x44 modifier of that object; `FUN_006339a0(0x44, rank)`), u32 attachedBodyIndex, u32 baseBodyIndex, then:
- 0 sixDof (200 B): vec3 anchorPointOnBase, axisX/Y/ZOnBase, anchorPointOnAttached, axisX/Y/ZOnAttached; per x,y,z linear: u32 Freedom, f32 LimitMin, LimitMax, Stiffness, Damping; per x,y,z angular: u32 Freedom, f32 LimitMin, LimitMax.
- 1 hinge (0x6C): vec3 anchorPointOnAttached, anchorPointOnBase, rotationAxisOnAttached, rotationAxisOnBase, secondaryAxisOnAttached, secondaryAxisOnBase; f32 minLimit, maxLimit; u32 useLimits.
- 2 point2Point (0x20): vec3 anchorPointOnAttached, anchorPointOnBase.
- 3 spherical (0x90): vec3 anchor Att/Base, mainAxis Att/Base, secondaryAxis Att/Base; f32 coneLimit1, coneLimit2, twistLimit; u32 useTwistLimit.

### 1f. Effector (`FUN_007a1ba0`) and configuration (`FUN_007a1d10`) [V]
Effector: u32 m_id, m_canBeUsedAtSpawn, m_extractBonesAfterApply, m_applyOnTimer, m_applyOnTimerRandomDeadline, m_applyOnContact, u32 n + n×u32 applyOnContactBodyIndex, u32 configurationsCount.
Config (0x3C B): u32 n + n×u32 bodyIndex, u32 m_immediateMoveMode (+0x14), f32 m_immediateMotorsStrength (+0x18), m_immediateMass (+0x1C), m_immediateLinearDamping (+0x20), m_immediateAngularDamping (+0x24), u32 m_immediateCollisionGroupChange (+0x28), m_immediateCollisionGroup (+0x2C), m_evolutionType (+0x30), f32 m_evolutionMotorsStrengthGoal (+0x34), m_evolutionDuration (+0x38).
Applying a config to a body (`FUN_007a1630`): mass -> vt+0x40, damping -> vt+0x68/+0x70, motor strength -> `FUN_00728f90`, move mode -> vt+0x148 (mode 2 becomes 0 on a body with no parent).

## 2. Statistics

| | files | bodies by type | shapes | gml | notes |
|---|---|---|---|---|---|
| ADD0ED19 (Safe House level art) | 582 | 582 static | 581 triMesh, 1 box | 47 with gml | group 7 ×578, group 0 ×4 (steel racks); gameMaterialID -1 ×578, 25 ×3, 9 ×1; 572 objects have 1 .mtn, 5 have 2; never shared |
| ADD10603 (Safe House LD) | 47 | 34 static, 3 dynamic, 10 type 2, 1 door zone | 35 triMesh, 16 box, 2 convex | 26 | groups 0,1,7,12,13,19 |
| F6000AA9 (player kit) | 6 | 3 type 2, 3 repulsive zone | 6 capsule | 0 | groups 3 / 16 |
| whole game | 18,780 | static 17,055; type 2 1,026; type 1 768; door 228; floating 12; repulsive 6 | triMesh 17,248, box 1,212, convex 674, capsule 205, sphere 169 | 8,625 | 248 two-body files, 5 ragdoll/cloth files (11/28 bodies) |

Only one gml exists: `GMat_LD_Basic.gml` (0x08025E1E). Ids used by props: 25 "Physics default", 10 "Metal Heavy", 11 "Metal Light", 29 "Physics plastic", 32 "cardboard", 33 "plastic bounce", 30 "wood", 13 "Wood", 9 "Grid", 19 "Physics Ragdoll default", 21/24 projectiles. [V]

**Physics props in the Safe House (type 1)**, all in ADD10603, box shape plus a query-only mesh [V]:
- `PFB_GPE_PHY_ShoppingCartGrey` at (-49.77, -10.58, 57.91): 4.50 kg, box he (0.291, 0.202, 0.186), gm 29, group 12, plus a triMesh in group 13.
- `PFB_GPE_PHY_PaperCupBottle` at (-45.97, -4.68, 58.04): 0.5 kg, gm 33, group 1.
- `PFB_GPE_PHY_DetergentDrum` at (-49.74, -5.77, 57.92): 3 kg, gm 33, group 1.

Type 2 bodies (scripted): `GPE_Door_MetalClassicBlue($DAD)_0` (148 kg box plus a door zone), `GPE_Door_MetalBar01B/F` (24.7 kg convex), drawers `GPE_Loot_*_Tiroir` (31–33 kg box), `GPE_Loot_MetalRackDoor` ×3 / `MetalClosetDoor` (box + triMesh group 13).
Game-wide type-1 bodies: median 4.9 kg (0.1–1000); shapes convex 416, box 324, triMesh 231 (**all group 13**, so query-only), capsule 32, sphere 20.

**Player capsule** (`Puppet_HM_First_Capsule.mtn`, 0x98D025B0) [V]: body type 2, one capsule, **radius 0.5, halfLength 0.5**. `m_transformInBody` rotates -90° about X (local Y -> world +Z) and moves it to (0, 0, 1.0). So it's vertical, centred 1.0 m above the object origin, and spans z = 0 … 2.0 m, 1.0 m wide. m_mass 1309 (volume 1.309 m³ × 1000), localCOM (0, 0, 1), group 3 (rules 0x40000 = group 18 only), queryFlags 0x20A4, sleeping 0.5/0.5/0.5.
**Repulsive zone** (`Puppet_HM_First_Repulsive_zone.mtn` 0x38D02003 and `Puppet_HM_First.mtn` 0xA8D0049F) [V]: type 4, capsule r 0.5, halfLength 0.75, centred at z 0.75 (z = -0.5 … 2.0), group 16 (rules 0x1012 = groups 1, 4, 12), queryFlags 0x800A8. The `_Repulsive_zone` file has Strength 1, RotationFactor 0.2, CentrifugalInfluence 0, MovementInfluence 1. `Puppet_HM_First.mtn` has 30 / 0.2 / 0.5 / 0.5. Adapt bones -1.
Third-person Daren: `Puppet_Daren_Third.mtn` r 0.35, hl 0.35, type 2, damping 0.999/0.999.

## 3. Runtime

**Component for role 68** [V]: the motion modifier, type 0x44, vtable 0xCA3CD8. Load request vt+0xBC `FUN_007c8220` -> callback `FUN_007c8270` (creates the modifier with `FUN_00750b60` and parses with `FUN_007c8320`); AfterLoading vt+0xC0 `FUN_007c8150`; script natives vt+0x34 `FUN_007c4cf0`.
**Which world** [V]: `FUN_00750b60` -> `FUN_00750be0` -> `FUN_0072ce40(name, 0)`: a "physics entity" (0x174 B, `FUN_0072c0c0`, vtable 0xCA22A8, +0x10 = world index) in **world 0 = "Physics Main World"**. World 1, "Physics Zde World", is used by modifier type 0x13 = `.zde` detection zones (`FUN_0075cc90` passes 1; .zde header u16Type 19). `.coi` (type 20) is not in these worlds.
**Init sequence** [V]:
1. AfterLoading `FUN_007c8150`: each body vt+0x18 (shape post-load); each constraint `FUN_007c2da0`; `FUN_00750c90(1)`.
2. `FUN_00750c90` creates the physics side: per body vt+0x0C (library body, table above; `FUN_00741160` binds the wrapper; `FUN_0073e0f0` applies mass/density/damping/sleep/COM/flags), then vt+0x10 `FUN_00742320` (each shape vt+0x0C builds the library shape; wrapper flags reset). Constraints/effectors: `FUN_007524b0`, `FUN_00752420`. The entity gets the contact-analysis parameters (+0xB4..+0xCC).
3. Insertion is a separate step: `FUN_00750780` (from `FUN_00750c90(0)`, vt+0x1C `FUN_007506c0`, and `FUN_007511a0`). It calls entity vt+0x18 `FUN_0072cc50`, which adds it to `physicsManager->worlds[entity+0x10]` via `FUN_00877a30`, unless object flag 0x4000000 is set. Each body then gets `FUN_00752160(1)` (wrapper flag 0x800), and constraints `FUN_007c3590`. Removal: `FUN_00751e80` / entity vt+0x1C `FUN_0072e3f0`.
   Static vs dynamic differ only in the library object created: `FUN_00878d90` (static, no mass) or `FUN_008801f0` (rigid body; type 2 also gets `vt+0xFC(true)`).
**Collision filtering** [V]: physics manager (`DAT_00d327e8`) has 20 groups. `FUN_006460a0` builds `rules[g]` (u64 at mgr+0x28+8g) from a symmetric 20×20 table at 0xDA7838 (cell 1 = collide; 0 and 2 = no). `FUN_00647340` sets default query flags (mgr+0xC8+8g). The rules:
`g0 0x1012, g1 0xD9813, g2 0x40000, g3 0x40000, g4 0xD9803, g5 0x40000, g6 0, g7 0x40000, g8 0x100, g9 0x200, g10 0x400, g11 0x41012, g12 0xD9813, g13 0, g14 0, g15 0x41012, g16 0x1012, g17 0, g18 0x498BE, g19 0x1012`.
Groups by content [I]: 0 collision proxies/COL meshes, 1 and 12 dynamic props, 2 NPC capsules, 3 player capsules, 5/6 ragdoll bones, 7 level-art render meshes, 11 misc, 13 query-only detail meshes, 15 floating (water) zones, 16 repulsive zones, 18 projectiles (grenade, molotov, flare, spitter), 19 door zones.
**Consequence**: props (1/12) collide with 0, 1, 4, 11, 12, 15, 16, 18, 19 but **not with level art (7)**, which only projectiles hit. In the Safe House, props rest on `DEC_MAP_SafeHouse_MC_Home*` (group 0).
**Worlds** [V] (`FUN_00645850`): each is `FUN_007311b0(name)` -> library world `FUN_00877890` + wrapper 0x104 B (`FUN_007302e0`, vtable 0xCA2360, 12 slots). Gravity is set by wrapper vt+0x28 (`0x731710` -> `FUN_00877b90`) to **(0, 0, -20)**, replacing the library default (0, 0, -10) from `FUN_008e3ec0`. +0x08 = 1 (enabled bit tested by the step).
- Main: +0xEC mode 0, +0xFC = 2.
- Zde: mode 0, +0xFC = 1, and `FUN_00877bf0(world, 1)` sets library world config u16 +0x28 (default 8) to 1; that field is probably the solver iteration count [I].
**Per frame** [V]: `FUN_00603290` -> `FUN_00647e00` (skipped when mgr+0x20 or +0x21 is set): dt = `FUN_00645620` = min(frame dt `DAT_00d93a64`, mgr+0x1C = 1/15). The frame dt itself is clamped to ≤ 1/6 s in `FUN_00469930`. Each world then runs `FUN_007317a0(dt)`. Step modes by +0xEC (MOTION_WorldTimingSet [I]); +0xF0 fixed step 0.02, +0xFC max/fixed steps, +0xF4 current h, +0xF8 remainder, +0x100 steps this frame:
- 0: n = +0xFC, h = dt/n (**used by both worlds: Main 2 substeps of dt/2, Zde 1**)
- 1: accumulator, h = 0.02, n = floor((dt + rem)/0.02) clamped to [1, +0xFC]
- 2: n = min(round(dt/0.02) + 1, +0xFC), h = dt/n
- 3: n = min(ceil(dt/0.02), +0xFC), fixed 0.02 steps plus a last remainder step (> 1e-7)
Frame: `FUN_00731070` (pre: modifiers `FUN_007521d0` -> per body `FUN_00741220`, which drives kinematic bodies toward object/bone targets). Per substep: `FUN_00731140` (list +0xB0), `FUN_00731ee0` -> library `FUN_00877990(h)`, `FUN_00730fd0`. Then `FUN_00730ae0` (post: effectors `FUN_007a1200`, zones, then `FUN_00752260` -> per body `FUN_00740e40` writes ragdoll bone matrices for linkedEntityType 1 and `FUN_00741d70` copies the body transform back to the object).
**Library step** [V structure, I semantics]: `FUN_00891610` collide (broadphase pairs vt+0x30/0x34, then narrow phase `FUN_0088cb10`/`FUN_0088b9a0`, state +0x20 = 1 -> 2), `FUN_00891b50(h)` solve (state 3: `FUN_00891c60` per-constraint setup with 1/h, island manager `FUN_00890620` batches islands into jobs of ≥25 bodies+constraints, up to min(workers, 16)), stats callback, `FUN_0088f370`.
- Broadphase: "Dynamic tree multi-threaded broad phase" `FUN_008e2610` (0x81C B).
- Narrow phase: `FUN_0088afc0`, collision dispatcher `FUN_00906720` with an 8×8 algorithm table (library shape types 2..7; types 6 and 7 have no algorithm against 6/7, so mesh–mesh doesn't collide).
- Island manager: "Multi threaded island manager" `FUN_0088e830`.
- World description defaults `FUN_008e3ec0`: gravity (0,0,-10); u8 1 (multithreaded); 2.0; -0.01; u16 8 (iterations? [I]); 0.1; 0.2; 0.5/0.5/0.5 and 0.001/0.001 (island/sleep parameters copied to the island manager +0x178..+0x188 [I]).
Library module "Motion" (`FUN_00882020`, "Motion worker thread"; also MotionGpu/Cloth modules). Engine body wrapper: `FUN_007237b0`, 0x13C B, vtable 0xCA2038, ~90 slots (mass vt+0x40/0x44, density +0x48/0x4C, damping +0x68..+0x74, sleep +0xC0..+0xD4, keyframed +0xFC/+0x100, move mode +0x148/+0x14C).

### 3.1 A query's filter and a hit's surface [V code, data; I the library's test]

**Query flags.** A shape with `m_flags` 0x10 takes its query flags from its collision group (`0x7A82A0` → `0x647F00(flags, group, 0)`): the bits `0x645320` answers for (0x4, 0x8, 0x10, 0x20, 0x40, 0x80) come from the file's `m_queryFlags`, the others from the group's defaults (mgr+0xC8+8g, `0x647340`):

| Group | 0 | 1 | 2 | 3 | 4, 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Query flags | 0xAA | 0x1854 | 0x40A8 | 0x20A4 | 0x200A8 | 0x10064 | 0x55 | 0x100 | 0x200 | 0x400 | 0x57 | 0x10A8 | 0x854 | 0 | 0x40058 | 0x800A8 | 0x8000 | 0x1000A8 | 0x2000A8 |

A query's params (`0x6400A0`, vtable 0xC94A20) carry a mask at +0x10, **0x52801** by default, which the commit (`0x733D30`) copies into the library's filter. [I] If the library keeps a body whose query flags share a bit with the mask (the test itself isn't traced), a default ray sees groups 1, 3, 6, 7, 11, 13 and 15 but **not group 0**: in the Safe House it hits the level art's render meshes (group 7, query flags 0x55: bit 0) and never the LD surfaces `DEC_MAP_SafeHouse_MC_Home*` (group 0, 0xAA), which lie 0.1 mm below the floors (at the spawn: `LT_Floor01SafeHouse` at z 57.9140, `DEC_MAP_SafeHouse_MC_Home_Inside` at 57.9130).

**A hit's surface** (hit vt+0xC, `0x7347D0` → `0x645540(body = hit+4, shape = hit+0xC, triangle = hit+0x14)`): on a triangle-mesh shape (the shape's vt+0xC is 5), the body's owner (body vt+4: the MOTION modifier) has its `.mat` at +0x48 (the `.mtn`'s own material list, 1b); the triangle's element is found by walking the `.geo`'s elements' triangle counts (`0x6456A0`, the triangle numbered across the elements in order), and its u16 at +4 (the element's material id) picks the list's material (`0x6457C0`; none past the list's count); the result is that `.mta`'s +0x20, its sound id (`MAT_SoundTypeIdGet`, stored by `0x54CAF0` from data offset 18), 0 without a material. On other shapes it's the shape's own soundMaterialID (+0x14). The hit's object (hit vt+0x14) is the body's owner's +0x20.

**Which `.mat`.** For the level art the `.mtn`'s `.mat` is the render material list (e.g. `LT_Floor01SafeHouse.mtn` → `LT_Floor.mat`: element 2 → `Co_Co_LoU_LinoTiles.mta`, sound 4 Concrete); the LD surfaces' is `LD_Surface.mat`, whose sound ids don't follow the Material switch's names (`Concrete.mta` 1, `Wood.mta` 3, `Metal.mta` 2, `LD_Trottoir.mta` 1) [V data]. Floor-level props with mesh bodies in group 7 (the junk and cardboard debris `PFB_Pr_Gen_Sta_Drt_*`, 1–30 mm above the floors, Dirt 1; plastic sheaths, Plastic_Boomy 34) are hit before the floor under them.

## 4. Ragdolls (outline)
- **`.tbl`/`.shp` are not physics.** They're the character outfit/part table (JD4's `TBO`: `SetShape`, `createBoneObject`) [V layout, I role].
  - `.tbl` = modifier type 7, v0, always 34 bytes (406/406 [V]): 18-byte modifier header, u32 .grp key (role 18), u32 .shp key (role 22), u32 `po_New->mu32_Default` (1 in 386), u32 `mu32_DefaultSkl`. Loader: vt+0xBC `0x73B730` -> `0x73B780` (TBL vtable 0xC9A660; natives `0x7392D0`).
  - `.grp` (GRP_ v0) lists body-part objects (e.g. `ChGen_Cas_H_M_Reg_Arms00.obj`).
  - `.shp` (SHP_ v9, `FUN_0073bb40`, 126/126 parse exactly [V]) layout: u16 m_numShapes, u16 m_flags, then per shape (`FUN_007a6a80`) char[0x40] name ("Default", "Casual01_First" …), u32 m_numEntry, entries of 76 B (`FUN_00847030`): u32 m_channel (bone channel, e.g. 0xDED10611), u32 m_id, u32 the group object's id, mat44 m_offset. The table and its shapes: [visual.md](visual.md#the-first-person-body).
- **Ragdolls are multi-body .mtn** with bone-linked bodies [V data], e.g. `Zombie_puppet_skeleton.mtn` (0x7CD0154C), `Collector_puppet_0.mtn`, `Fixed_Part_skeleton.mtn`:
  - 11 bodies of type 2 in group 5, capsules (sphere for the pelvis), each with m_linkedEntityType 1 and m_boneChannel = skeleton channel id (root 0xDED10611, the same id the .shp uses), parent/children tree;
  - 10 constraints: 6 spherical (cone 0.4–1.5, twist 0.314–1.5) and 4 hinges (elbows/knees 0..2.5);
  - 12–15 effectors (ids 1, 11–21, 50–54, 60–62) whose configurations switch move mode (vt+0x148), motor strength, mass and damping over m_evolutionDuration: powered ragdoll / hit reactions [I];
  - bone write-back `FUN_00740e40`; `m_skeletonExtractionPeriod` is 2.0 only in `Fixed_Part_skeleton`.
  - The effector runtime is in the modifier (`FUN_007a0da0` from entity vt+0x48 with event 0xE, `FUN_007a14a0`/`FUN_007a1520`/`FUN_007a1630`).
- **RagdollMaxCount** [V]: `DAT_00d32700` = **5** by default. The option parser `FUN_005fea10` changes it from `RagdollMaxCount:N` (a bare `RagdollMaxCount` gives 0). The physics interface vt+0x10C `FUN_00645530` returns it; the gamecode reads it through `g_physics_Interface->vt+0x10C` into its enemy manager +0x29C (DLL `FUN_10292110`) and compares with the live ragdoll count +0x298 (debug text "Ragdolls=%d//%d", DLL `FUN_10292d70`). So the gamecode enemy manager drives ragdolls and the engine only supplies the cap.

## 5. Proposed zd_ names (not applied)
Loader: `0x7C8320 zd_MTN_Load`, `0x7C8270 zd_MTN_LoadCallback`, `0x7C8220 zd_MTN_RequestLoad`, `0x7C8150 zd_MTN_AfterLoading`, `0x6ECC80 zd_MDF_ReadHeader`, `0x73E250 zd_MotionBody_Create`, `0x73F990 zd_MotionBody_Serialize`, `0x73FE40 zd_FloatingZone_Serialize`, `0x740140 zd_RepulsiveZone_Serialize`, `0x73FDF0 zd_DoorZone_Serialize`, `0x7A7090 zd_MotionShape_Create`, `0x7A7BE0 zd_MotionShape_Serialize`, `0x7A7FC0 zd_ShapeSphere_Serialize`, `0x7A7E50 zd_ShapeBox_Serialize`, `0x7A7EB0 zd_ShapeCapsule_Serialize`, `0x7A7F20 zd_ShapeGeo_Serialize`, `0x7A8130 zd_ShapeGeo_SetGeometry`, `0x7A82A0 zd_MotionShape_ApplyGroupDefaults`, `0x7C3170 zd_MotionConstraint_Create`, `0x7C3F10 zd_MotionConstraint_Serialize`, `0x7A0D70 zd_MotionEffector_Create`, `0x7A1BA0 zd_MotionEffector_Serialize`, `0x7A1D10 zd_EffectorConfig_Serialize`.
Modifier and bodies: `0x750110 zd_MTN_Construct`, `0x750B60 zd_MTN_Create`, `0x750BE0 zd_MTN_CreateEntity`, `0x750C90 zd_MTN_CreatePhysics`, `0x750780 zd_MTN_AddToWorld`, `0x751E80 zd_MTN_RemoveFromWorld`, `0x750E90 zd_MTN_DestroyEntity`, `0x751B10 zd_MTN_Duplicate`, `0x7521D0 zd_MTN_PrePhysics`, `0x752260 zd_MTN_PostPhysics`, `0x73C050 zd_MotionBody_Construct`, `0x73E0F0 zd_MotionBody_ApplyProperties`, `0x73EAB0 zd_MotionBody_CreateStatic`, `0x73E5C0 zd_MotionBody_CreateDynamic`, `0x73E630 zd_FloatingZone_Create`, `0x73E8C0 zd_RepulsiveZone_Create`, `0x73E4E0 zd_DoorZone_Create`, `0x742D10 zd_MotionBody_ApplyKeyframed`, `0x741220 zd_MotionBody_DriveKinematic`, `0x741D70 zd_MotionBody_WriteBackTransform`, `0x740E40 zd_MotionBody_ExtractBones`, `0x7A7430 zd_ShapeTriMesh_Build`, `0x7A7360 zd_ShapeConvex_Build`, `0x7A1630 zd_EffectorConfig_ApplyToBody`.
Physics manager, worlds and wrappers: `0x63FB60 zd_Physics_Construct`, `0x645850 zd_Physics_CreateWorlds`, `0x647E00 zd_Physics_Update`, `0x645620 zd_Physics_GetStepDt`, `0x645820 zd_Physics_GetWorld`, `0x645530 zd_Physics_GetRagdollMaxCount`, `0x6460A0 zd_Physics_InitCollisionRules`, `0x647340 zd_Physics_InitQueryFlags`, `0x6451C0 zd_Physics_GetGroupRules`, `0x647F00 zd_Physics_GetGroupQueryFlags`, `0x7311B0 zd_PhysicsWorld_Create`, `0x7302E0 zd_PhysicsWorld_Construct`, `0x731710 zd_PhysicsWorld_SetGravity`, `0x7317A0 zd_PhysicsWorld_Step`, `0x731070 zd_PhysicsWorld_PreFrame`, `0x731140 zd_PhysicsWorld_PreSubstep`, `0x731EE0 zd_PhysicsWorld_Substep`, `0x730FD0 zd_PhysicsWorld_PostSubstep`, `0x730AE0 zd_PhysicsWorld_PostFrame`, `0x72CE40 zd_PhysicsEntity_Create`, `0x72C0C0 zd_PhysicsEntity_Construct`, `0x72CC50 zd_PhysicsEntity_AddToWorld`, `0x72E3F0 zd_PhysicsEntity_RemoveFromWorld`, `0x7237B0 zd_PhysicsBody_Construct`, `0x7250B0 zd_PhysicsBody_CreateStatic`, `0x724F00 zd_PhysicsBody_CreateRigid`, `0x729350 zd_PhysicsBody_SetKeyframed`.
Library: `0x877890 mot_World_Create`, `0x890A50 mot_World_Construct`, `0x8E3EC0 mot_WorldDesc_Construct`, `0x877990 mot_World_Step`, `0x891610 mot_World_Collide`, `0x891B50 mot_World_Solve`, `0x8E2610 mot_DynamicTreeBroadPhase_Construct`, `0x88AFC0 mot_NarrowPhase_Construct`, `0x906720 mot_CollisionDispatcher_Init`, `0x88E830 mot_IslandManager_Construct`, `0x890620 mot_IslandManager_BuildJobs`, `0x878D90 mot_StaticBody_Create`, `0x8801F0 mot_RigidBody_Create`, `0x881980 mot_ConvexHull_CreateFromPoints`, `0x881D10 mot_TriMesh_Create`, `0x882020 mot_Module_Construct`.
TBL/SHP: `0x73BB40 zd_SHP_Load`, `0x7A6A80 zd_SHP_SerializeShape`, `0x847030 zd_SHP_SerializeEntry`, `0x5FEA10 zd_ParseEngineOption`.
(The JD4 ELF has no rigid-body library symbols; it only gave the TBO/TBL naming.)

## 6. Open questions
- What body type 2 means exactly in the library (lib body vt+0x44 / `FUN_008e54b0` bit 0x8 at +0x4A), and move modes 0/1/2/3 (wrapper vt+0x148/+0x14C).
- Library shape type ids for the 8×8 dispatcher, and the solver iteration field (+0x28 = 8, Zde 1): not traced to the solver loop.
- Meanings of most body/shape flag bits, and of query-flag bits (mgr+0xC8 table).
- Who calls modifier vt+0x1C (`FUN_007506c0`) and `FUN_007511a0`, i.e. which object event puts bodies into the world at level start.
- How the gamecode triggers effectors and ragdolls (entity vt+0x48 event 0xE -> `FUN_007a0da0`); probably through `g_physics_Interface` (its vtable: [physics.md](physics.md), appendix A.3).
- Player movement doesn't seem to use this world for walls or floors: the player capsule (group 3) only collides with projectiles. The DYN/COB system ([physics.md](physics.md)) probably handles character collision.

## 7. In the engine

MOTION isn't simulated. `motion/file` reads a `.mtn` up to its bodies and shapes (1b–1d); `motion/collision_group` the query flags above; `motion/world` is a stand-in for the static bodies of "Physics Main World" as a ray sees them (docs/deviations.md T16): the mesh shapes (type 3) of the level's MOTION components (`k3d::Scene::motionObjects`, role 68) in their objects' transforms, the nearest triangle a segment crosses (either face) among the shapes whose query flags share a bit with the ray's mask, and the surface `0x645540` reads there, with the game material `0x645210` reads (the triangle's layer-0 id in the `.geo`'s per-triangle game materials, `0x645280`; 0 when it has none). `physics::Queries` (the engine's `physics::Interface`) answers a ray's hits and positions from the collision objects (T8) and their surfaces (vt+0xC) and game materials (vt+0x10) from this stand-in, which is what the footsteps and landings read ([../player.md](../player.md), Footsteps) and the pistol's bullet's penetration ([../gameplay/firearms.md](../gameplay/firearms.md) 4.2).

A run-time object's MOTION component (class `0x44`) is a `motion::Modifier` holding its parsed file (shared between copies of an object), with each body's `m_linkedEntityType` and `m_boneChannel` kept: the capsule sweep and ray stand-ins test the bone-linked bodies (type 1, a ragdoll's) at their bones' poses, which is how the cricket bat and the pistol's bullet find a zombie's body parts (`Zombie_puppet_skeleton.mtn`; [physics.md](physics.md) A.3; [../gameplay/melee.md](../gameplay/melee.md) 4.2; deviations.md T37).
