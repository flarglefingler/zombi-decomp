# MOTION: the rigid-body engine (`.mtn`)

MOTION is LyN's rigid-body module: physics props, ragdolls, the zones that push bodies (the characters' "force fields", doors, water), and the world the gamecode's rays, sweeps and overlaps are cast in. This page has the `.mtn` format, the engine's layer between the gamecode and the library (entities, bodies, move modes, effectors, the bones, contact sounds, zones), the ragdolls, the props, the gamecode's use, and the implementation plan. The library underneath (the step, the solver, collision, the queries' algorithms) is [motion_library.md](motion_library.md). Character collision (COB / DYN), which doesn't use MOTION, and the ZDE zones are [physics.md](physics.md). The ragdoll's gameplay side is [../gameplay/melee.md](../gameplay/melee.md) 5.3 and [../gameplay/zombies.md](../gameplay/zombies.md) 7.6; gore's bodies are [../gameplay/gore.md](../gameplay/gore.md) 4.3 and 5.1; the bullets' rays [../gameplay/firearms.md](../gameplay/firearms.md) 4.

**Conventions.** [V] read in code, bytes or data (address or sample given), [I] inferred, with the reason. `0x10…` addresses are the DLL's, others the exe's. Names we propose are prefixed `zd_` (the engine's functions) or `mot_` (the library's), not applied in Ghidra. "Entity" is the engine's physics entity of one `.mtn` component (`0x72C0C0`); "body wrapper" the engine's body (vtable `0xCA2038`); "body" alone the `.mtn`'s.

## Summary

- **In-house** [V]: the library is LyN's own "Motion" module ([motion_library.md](motion_library.md) 1). No Havok, PhysX or other middleware is in the exe.
- **Format** [V]: a `.mtn` (MOTI v56, modifier class `0x44`, object role 68) holds sounds for contacts, bodies (static, dynamic, keyframed, and three zone kinds) with their shapes (sphere, box, capsule, triangle mesh and convex hull from a `.geo`), constraints (spherical and hinge in the shipped data) and effectors (named configurations of the bodies that a command switches to). A Python parser of the full format reads **all 18,780 files to the last byte**, constraints and effectors included.
- **The step** [V]: once a frame, after the object pass and the old-transform pass and before the world's event 1 (`0x603290` → `0x647E00`), each world runs 2 substeps of min(frame dt, 1/15) / 2 (Zde 1) with gravity (0, 0, −20): the keyframed bodies are first driven toward their bones or objects, then the library steps (8 PGS iterations, sleeping after 0.5 s under 0.5 m/s), then effectors, evolutions, zones, the bones' write-back, contact analysis and its sounds.
- **The zombie's ragdoll** is `Fixed_Part_skeleton.mtn` (`38D02628`), the second MOTION component of every zombie body: 11 bone-linked bodies (Hips, thighs, shins, Spine1, Head, upper arms, forearms), 6 spherical joints and 4 hinges, 15 effectors. Its bodies start keyframed to the animation; the gamecode's commands `0x32`–`0x3E` are effector ids 50–62: **50** powers the limbs toward the animation by joint motors, **51** (after 0.9 × the death animation, or at the first contact of the thighs, spine, head or upper arms) makes everything limp in 0.2 s, **53** limp at once (behaviour 9, corpses), **52** / **54** blend back to the animation for the get-up. The physical pose overwrites the skeleton's local matrices with no weight; a body leaving keyframed switches its collision group from 5 (animated: touches only projectiles) to 4 (touches the level's LD surfaces and props).
- **Props** (the 519 `PFB_GPE_PHY_*` objects and the like, none with an AI) are pure MOTION: they fall, collide with the LD collision surfaces (group 0) but not the render meshes (group 7), are pushed by the player's and the zombies' repulsive zones, by bullets, the bat, explosions and scripts, and play their own impact and slide sounds from the contact analysis.
- **The gamecode** reaches MOTION only through `physics::Interface` ([physics.md](physics.md) A.3): queries, `vt+0x2C` (an `.mtn`'s entity), its bodies, effector commands, impulses, `RagdollMaxCount` (5). **All 108 `MOTION_*` script natives are empty on PC**, and the DLL calls none of them.
- **In the engine** (10): MOTION runs (the library's bodies, contacts, joints and step; the zombie's ragdoll, the props, the repulsive zones; packages 1–6 of the plan, 11); the queries (rays, sphere and capsule sweeps) are the library's since package 7.

## 1. The `.mtn` file

All `u32` / `f32` little-endian; "mem" is the offset in the runtime object. Loader chain: `0x7C8320` (top), `0x6ECC80` (modifier header), `0x73E250` / `0x73F990` (bodies), `0x7A7090` / `0x7A7BE0` (shapes), `0x7C3170` / `0x7C3F10` (constraints), `0x7A0D70` / `0x7A1BA0` / `0x7A1D10` (effectors) [V].

**The parser** [V data]: every one of the 18,780 unique `.mtn` (18,831 index entries; all MOTI v56) reads exactly to its end with the layout below, constraints and effectors included. For every `.geo` key inside a shape, section 2 has `{key, 0x10000001, role = byte offset of the key in section 1}` (0 mismatches); other inline keys use the same scheme (the gml at 0x12, role 18; the mat at 0x16, role 22; the sounds; the constraints' owner keys).

### 1a. Modifier header (18 bytes, `0x6ECC80`) [V]

| Type | Label | Notes |
|---|---|---|
| u32 | magicnum | 0xC0DEC0DE |
| u16 | mu16_MDF_Version | 4 |
| u32 | mu32_Flags | 0x5 (12,832), 0x25 (5,734), 0x4005, 0x4025, 0x4, 0x24; the loader ORs 2 and 8 |
| u16 | u16Type | 68 (= modifier class 0x44 = object role 68) |
| u16 | mu16_ID | 0; 1 for an object's second `.mtn` (the zombie's ragdoll) |
| u32 | ref key | `0x5EBB50`, flags 0x10000000 (nonzero in 7,960 files) |

### 1b. The modifier's body of the file (`0x7C8320`) [V]

Modifier object: 0xE0 bytes, ctor `0x750110`, vtable `0xCA3CD8`, `+0x10 = 0x44`.

| Type | Label | Mem |
|---|---|---|
| u32 | gml key (`m_ref.m_key`, `0x736F70`) | +0x44 |
| u32 | `.mat` key (`zd_MAT_LoadCallback`) | +0x48 |
| u32 | m_contactAnalyze | +0xA0 |
| u32 + n×u32 | soundBodiesCount, m_contactAnalyzeBodies[i] | vector +0xA4 (data +0xA8, count +0xAC) |
| f32 | m_contactAnalyzeImpactWhileContactThreshold (1.0) | +0xB4 |
| f32 | m_contactAnalyzeMovementVelocityThreshold (0.3) | +0xB8 |
| f32 | m_contactAnalyzeMovementVelocityHysteresis (0.2) | +0xBC |
| f32 | m_contactAnalyzePersistenceDuration (0.5) | +0xC0 |
| u32 | m_soundsOnContacts | +0xC4 |
| 3 × (u32, u32) | sound key, m_soundFileType[i]: slot 0 the impact, slot 1 the slide loop, slot 2 never read (4.7) | +0x4C+4i, +0x58+4i |
| u32 | m_soundImpactStopsOtherSounds | +0xC8 |
| f32 | m_skeletonExtractionPeriod (−1; 2.0 in `Fixed_Part_skeleton` only): the period of the bones' de-penetration (4.4) | +0xCC |
| u32 + bodies | bodiesCount, then per body u32 u32BodyType + body (1c) | vector +0x30 (data +0x34, count +0x38) |
| u32 + constraints | constraintsCount, per constraint u32 constraintType + (1e) | vector (data +0x84, count +0x88) |
| u32 + effectors | effectorsCount, per effector (1f) | vector (data +0x94, count +0x98) |
| u32 | m_editorFlags (1; 3; 5) | +0xD0 |

A sound's file type is its SLib loader type ([sound.md](sound.md)): 3 a `.set`, 7 a `.smp` (`0x752500` loads it with that type).

### 1c. Body (`0x73F990`, then the type's tail, body vt+0x14) [V]

Body base ctor `0x73C050` (vtable `0xCA2E84`): +0x10 the body wrapper, +0x14 the owner modifier, +0x18 the type, shapes vector data +0x20 / count +0x24.

| Type | Label | Mem | Default |
|---|---|---|---|
| f32 | m_sleepingLinearVelocity | +0xB4 | 0.5 |
| f32 | m_sleepingAngularVelocity | +0xB8 | 0.5 |
| f32 | m_sleepingStillDuration | +0xBC | 0.5 |
| f32 | m_linearDamping (log scale: the library keeps 1 − 10^(−6d), [motion_library.md](motion_library.md) 4.2) | +0xC0 | 0 |
| f32 | m_angularDamping (likewise) | +0xC4 | 0 |
| u32 | shapesCount | | |
| u32 | m_linkedEntityType: 0 the object, 1 a skeleton bone | +0x2C | 0 |
| u32 | m_boneChannel (the bone's 32-bit channel, e.g. 0xDED10611 Hips) | +0x30 | 0 |
| u32 | m_parentBodyIndex (−1 none) | +0x34 | −1 |
| u32 + n×u32 | childrenCount, childIndex | children vector | |
| f32 | m_mass | +0xAC | 0 |
| f32 | m_density (**× 1000 = kg/m³**) | +0xB0 | 0.05 |
| vec3 | m_localCenterOfMass | +0xA0 | |
| f32 | m_shootSensibility (scales the impulses with the "shot" flag, 4.2) | +0xC8 | 0.4 |
| f32 | m_floatingZonesSensibility | +0xCC | 0.4 |
| f32 | m_repulsiveZonesSensibility | +0xD0 | 1.0 |
| f32 | m_doorZonesSensibility | +0xD4 | 1.0 |
| u32 | m_flags (below) | +0xD8 | 0 |
| u32 | m_editorFlags | +0xDC | 0 |
| shapes | shapesCount × {u32 u32ShapeType + shape (1d)} | | |
| tail | the type's data | +0xE0.. | |

`u32BodyType` (factory `0x73E250`; the world-side create is body vt+0x0C):

| Id | Meaning | Size / vtable | Create | Tail (vt+0x14) |
|---|---|---|---|---|
| 0 | static | 0xE0 / `0xCA2EA0` | `0x73EAB0` → `0x7250B0` → library `0x878D90` | none (`0x61DAC0`) |
| 1 | dynamic | 0xE0 / `0xCA2EBC` | `0x73E5C0` → `0x724F00` → library `0x8801F0` | none |
| 2 | dynamic, **keyframed at creation** (`0x742D10`: wrapper vt+0xFC(type == 2)) | same class as 1 | same | none |
| 3 | floating zone (water) | 0x130 / `0xCA2ED8` | `0x73E630` (a static library body) | `0x73FE40` |
| 4 | repulsive zone | 0x100 / `0xCA2EF4` | `0x73E8C0` (rigid, keyframed) | `0x740140` |
| 5 | door zone | 0xF0 / `0xCA2F10` | `0x73E4E0` (rigid, keyframed) | `0x73FDF0` |

Zones are triggers (library phantoms, `0x8E5410`): they report overlaps, never contacts. Tails:

- floating zone (`0x73FE40`): u32 visualFxCount + n×u32 key (+0xE0..), u32 soundFxCount + n × (u32 key +0xF0, u32 m_floatingZoneSoundFxFileType +0xF4), then f32 Density +0xFC, AppliedLinearHorizontalDamping +0x100, AppliedLinearVerticalDamping +0x104, AppliedAngularDamping +0x108, VelocityUpMaxNorm +0x10C, AppliedSleepingLinearVelocity +0x110, AppliedSleepingAngularVelocity +0x114, AppliedSleepingStillDuration +0x118, WavePeriod +0x11C, WaveHalfAmplitude +0x120, WaveSpeed +0x124 (all `m_floatingZone*`).
- repulsive zone (`0x740140`): f32 m_repulsiveZoneStrength +0xE0, RotationFactor +0xE4, CentrifugalInfluence +0xE8, MovementInfluence +0xEC; u32 AdaptToSkeletonBoneA0 / A1 / B0 / B1 +0xF0..+0xFC.
- door zone (`0x73FDF0`): f32 m_doorZoneRotationStrength +0xE0, m_doorZoneCentrifugalStrength +0xE4.

**`m_flags`**, from the setters `0x73E0F0` calls [V]:

| Bit | Effect |
|---|---|
| 0x1 | apply m_mass and read the density back (clear: apply m_density, read the mass back; `0x742DF0` / `0x742A30`) |
| 0x2 | wrapper vt+0xE4: wrapper flag 4 [open] |
| 0x4 | apply m_localCenterOfMass (clear: automatic, `0x742970`) |
| 0x8 | **never sleeps** (vt+0xB8(false) → library +0x6E bit 1, `0x878B90`) |
| 0x20 | **ignores gravity** (vt+0xB0 → library +0x6E bit 3) |
| 0x40 | **disabled** at the start (vt+0xDC(!bit)) |
| 0x80 | contact reports on (vt+0xEC); 654 of the 768 dynamic bodies |
| 0x100 | effector on contact (set at run time by an armed effector, 4.5) |
| 0x800 | when the body stops being keyframed, the bodies its box overlaps are ignored until they separate (wrapper flag 0x2000; `0x726080` from `0x729350`: a box overlap of its AABB, up to 20 bodies, each pair disabled through the world's deferred list +0xDC, re-enabled once a box test finds them apart). The ragdolls' bodies and 213 door bodies have it |
| 0x1000 | library body +0x6E bit 6 (`0x878BC0`) [open] |
| 0x2000 | a repulsive capsule follows the skeleton (wrapper flag 0x4000, 4.8): the zombie's |

Mass check [V]: `PFB_GPE_PHY_DetergentDrum` box 0.268 × 0.13 × 0.402 m × density 0.2139 × 1000 = 2.995 kg, file m_mass 3; `PaperCupBottle` 0.5 kg likewise. The files' m_mass, m_density and m_localCenterOfMass are the editor's read-backs of the library's values (`0x742320`, `0x72A450`, `0x72A250`, `0x72A180`): the engine's bodies made from `Fixed_Part_skeleton.mtn` (`zd_physics --motion`) get every body's mass and centre of mass as the file has them (the hips 9.3651 kg, centre (0.0349852, 0.0225221, −4.5e−10)).

**How a body gets its mass** [V `0x73E0F0`, `0x735850`, `0x87B210`, `0x87ED80`]: the shapes are made first, each with the body's density as the wrapper reads it then (vt+0x4C: mass / (volume × 1000), **0.05 while the body has no volume**), so every shape's entry starts at 50 kg/m³ × its volume; then flag 0x1 sets m_mass (vt+0x40: each volumetric entry's mass scaled by m / the old mass, `0x8EC930`) or else m_density (vt+0x48: density × 1000 × the volume), each only when it differs, is positive and the body has a volume; the centre of mass is the entries' mass-weighted centres (`0x8EC9A0`), the inertia [motion_library.md](motion_library.md) 4.6.

### 1d. Shape (`0x7A7BE0`, type data = shape vt+0x10) [V]

Shape factory `0x7A7090`; class sizes 0x98 / 0xA0.

| Type | Label | Mem |
|---|---|---|
| u32 | gameMaterialID (id in the `.gml`; −1 none) | +0x10 |
| u32 | soundMaterialID | +0x14 |
| … | type data | +0x90.. |
| u32 | m_flags: 0x1 no collision detection (the door zones), 0x2 no contact reports, 0x4 the library entry's flag 0x10 and body +0x6C bit 0 (`0x7433E0`; props 0x1C) [open], 0x8 rules from the group table, 0x10 query flags from the group table (`0x7A82A0`) | +0x88 |
| u32 | m_editorFlags | +0x8C |
| u32 | m_collisionGroup (0..19) | +0x68 |
| u64 | m_collisionRules | +0x70 |
| u32 | m_collisionLocalGroup (within one entity: a ragdoll's body index) | +0x78 |
| u32 | m_collisionLocalRules | +0x7C |
| u64 | m_queryFlags | +0x80 |
| mat44 | m_transformInBody (rows, translation in row 3) | +0x1C |

`u32ShapeType`:

| Id | Shape | Vtable | Type data | Library create (type) |
|---|---|---|---|---|
| 0 | sphere | `0xCA880C` | f32 radius (+0x90) | `0x735850` → `0x87A970` (0x8002) |
| 1 | box | `0xCA883C` | vec3 halfExtents (+0x90) | `0x736270` → `0x87A690` (0x8003) |
| 2 | capsule (axis local Y) | `0xCA8824` | f32 radius (+0x94), f32 halfLength (+0x90) | `0x735E90` → `0x87A800` (0x8004) |
| 3 | triangle mesh from a `.geo` | `0xCA8884` | u32 `.geo` key | `0x7A7430` → `0x736A80` → `0x881D10` (6) |
| 4 | convex hull from a `.geo`'s points | `0xCA886C` | u32 `.geo` key | `0x7A7360` → `0x7366E0` → `0x881980` (0x8005; 0.03 is quickhull's tolerance in the points' unit box, not a margin; [motion_library.md](motion_library.md) 8.1) |

Every shipped shape has 0x18 (rules and query flags from the tables), plus 0x1 (door zones, 249) or 0x4 (190). Capsule halfLength is half the cylinder part [V: `Puppet_HM_First_Capsule` mass 1309 = 1000 · (π·0.5²·1.0 + 4/3·π·0.5³)].

**How the geometry gets in** [V]: the shape's `.geo` key is loaded with `zd_VISU_LoadCallback` into shape +0x90 (`0x7A8130`). Type 3 (`0x4CC020`, cached at geo +0xE0): the geo's CPU points (+0x30, count +0x2C) and, per element (+0x68 count, +0x6C array, 0x1C each), the point indices of each triangle; the library drops degenerate triangles but reports hits by the original index, numbered across the elements in order ([motion_library.md](motion_library.md) 8.3). Type 4 copies all the points into a hull. Both are scaled by the object's scale (`0x4B5C50` on obj +0x74). A mesh's per-triangle game materials (`0x7A7A10`) are written at each triangle's index within its element instead of its global index (known-bugs.md #64).

**Render mesh or proxy** [V data]: comparing each `.mtn`'s `.geo` with its object's `.vii` `.geo` in the two Safe House worlds gives 554 same, 49 different, 15 objects with no visual. Level art uses the **render mesh**; the differences are a `.lod`'s `_lod0` mesh, a sibling variant, or a proxy (`Pr_BrL_Sta_Fur_SteelRack` collides with a 2,675-byte geo, its render mesh 182,804 bytes). Collision-only meshes with no visual: `DEC_MAP_SafeHouse_MC_Home` (533 KB), `_MC_Home_Inside`, 13 `DEC_MAP_SafeHouse_occluderNN`, all group 0; in `SafeHouse_Common` the subway's `DEC_TOPO_Subway_*`, `COL_SAS_SubwaySewer` and the stairs (26 static group-0 meshes).

### 1e. Constraint (`0x7C3F10`; factory `0x7C3170`: a 0x2C base + its info) [V]

u32 owner-object key (raw, reference flags 0x10000001: the `.obj` owning the target modifier, e.g. `Zombie_Puppet_Fixed_Part_Ref.obj` for its own ragdoll), u32 attachedModifierRank (which class-0x44 modifier of that object, `0x6339A0(0x44, rank)`), u32 attachedBodyIndex, u32 baseBodyIndex, then:

- 0 sixDof (200 B): vec3 anchorPointOnBase, axisX/Y/ZOnBase, anchorPointOnAttached, axisX/Y/ZOnAttached; per x, y, z linear: u32 Freedom, f32 LimitMin, LimitMax, Stiffness, Damping; per x, y, z angular: u32 Freedom, f32 LimitMin, LimitMax.
- 1 hinge (0x6C): vec3 anchorPointOnAttached, anchorPointOnBase, rotationAxisOnAttached, rotationAxisOnBase, secondaryAxisOnAttached, secondaryAxisOnBase; f32 minLimit, maxLimit; u32 useLimits.
- 2 point2Point (0x20): vec3 anchorPointOnAttached, anchorPointOnBase.
- 3 spherical (0x90): vec3 anchor Att / Base, mainAxis Att / Base, secondaryAxis Att / Base; f32 coneLimit1, coneLimit2, twistLimit; u32 useTwistLimit.

The shipped data has **only spherical (78) and hinge (17)** constraints [V data]. The gamecode makes one point-to-point at run time (the hung zombie's rope, 7).

### 1f. Effector (`0x7A1BA0`) and configuration (`0x7A1D10`) [V]

Effector (0x40): u32 m_id (+4), m_canBeUsedAtSpawn (+8), m_extractBonesAfterApply (+0xC), m_applyOnTimer (+0x10), m_applyOnTimerRandomDeadline (+0x14), m_applyOnContact (+0x1C), u32 n + n×u32 applyOnContactBodyIndex (+0x24 / +0x28), u32 configurationsCount (+0x34 / +0x38).

Configuration (0x3C): u32 n + n×u32 bodyIndex, u32 m_immediateMoveMode (+0x14), f32 m_immediateMotorsStrength (+0x18), m_immediateMass (+0x1C), m_immediateLinearDamping (+0x20), m_immediateAngularDamping (+0x24), u32 m_immediateCollisionGroupChange (+0x28), m_immediateCollisionGroup (+0x2C), m_evolutionType (+0x30), f32 m_evolutionMotorsStrengthGoal (+0x34), m_evolutionDuration (+0x38). "Unchanged" values (`0x7A1630`): move mode −1, motors < 0, mass ≤ 0, damping < 0, group change 0, evolution type other than 0 and 1. The reset (`0x7A2320`): mode −1, motors 1.0, mass 0, damping −1, group 5, evolution −1, goal −1, duration 0.

## 2. Statistics [V data]

| | Files | Bodies by type | Shapes | gml | Notes |
|---|---|---|---|---|---|
| ADD0ED19 (Safe House level art) | 582 | 582 static | 581 triMesh, 1 box | 47 | group 7 ×578, group 0 ×4 (steel racks) |
| ADD10603 (Safe House LD) | 47 | 34 static, 3 dynamic, 10 type 2, 1 door zone | 35 triMesh, 16 box, 2 convex | 26 | groups 0, 1, 7, 12, 13, 19 |
| ADD09BF6 (`SafeHouse_Common`: the subway) | | static (26 group-0 meshes, 46 group-7), 19 dynamic props, type 2, 26 door zones | | | |
| F6000AA9 (player kit) | 6 | 3 type 2, 3 repulsive zone | 6 capsule | 0 | groups 3 / 16 |
| whole game | 18,780 | static 17,055; type 2 1,026; dynamic 768; door 228; floating 12; repulsive 6 | triMesh 17,248, box 1,212, convex 674, capsule 205, sphere 169 | 8,625 | 95 constraints (78 spherical, 17 hinge); 4 ragdoll files |

- **Ragdoll and jointed files**: `Fixed_Part_skeleton.mtn` (the zombies', 5), `Zombie_puppet_skeleton.mtn` (`7CD0154C`, of the unused `Zombie_puppet.obj`), `Zombie_puppet_skeleton_5.mtn` (`38D01768`, the nurse's `Nurse_Z_F_Third.obj`), `Collector_puppet_0.mtn` (RTS); the plastic curtain `PFB_GPE_RideauPlastique` (28 bodies, 27 joints); the hanging nurse and the rotten-meat hangers (2 dynamic bodies and a joint, plus `HangBase*` type-2 anchors joined to another object); the six `VFX_Flesh_Pendulum*` (6).
- **Effector ids** across the game: 1, 11, 12, 13 (2 files each), 15–21, 50, 51, 52, 60 (4), 53 (2), 54, 61, 62 (1: `Fixed_Part_skeleton`).
- **Contact sounds**: 662 files analyse contacts, 661 play sounds: 654 single-body dynamic props, 4 static, 3 ragdolls; slot 0 an impact `.set` (`GPE_PHY_*_Impact_Rd.set`), slot 1 a slide loop (`…_Friction_Lp.set`); the zombie's ragdoll's impact is `Zmb_Bsc_Sfx_Body_Land-Fall_SWITCH_RAGDOLL.smp` (type 7, a Material switch) and its slide `Zmb_Gen_Sfx_BodySlide_Lp.set`. The four thresholds are 1 / 0.3 / 0.2 / 0.5 in every file; m_soundImpactStopsOtherSounds is 0 in every file.
- **The one gml**: `GMat_LD_Basic.gml` (`0x08025E1E`, [physics.md](physics.md) A.1.8). Ids the bodies use: 25 Physics default (friction 1, restitution 0.2), 10 / 11 Metal Heavy / Light, 29 plastic, 32 cardboard, 33 plastic bounce, 30 / 13 wood, 9 Grid, **19 Physics Ragdoll default (4.0 / 0.2)**, **27 Ragdoll slide (0.3 / 0.2)**, 21 / 24 projectiles.

**Physics props in the Safe House** [V]: in ADD10603 `PFB_GPE_PHY_ShoppingCartGrey` at (−49.77, −10.58, 57.91): 4.50 kg, box he (0.291, 0.202, 0.186), gm 29, group 12, plus a triMesh in group 13; `PFB_GPE_PHY_PaperCupBottle` at (−45.97, −4.68, 58.04): 0.5 kg, gm 33, group 1; `PFB_GPE_PHY_DetergentDrum` at (−49.74, −5.77, 57.92): 3 kg, gm 33, group 1. In the subway (`SafeHouse_Common`): six `PFB_GPE_PHY_Package` (3 kg box, cardboard), three `GaragePlasticCrate` (8 kg box), three `PlasticBucket` (10 kg hull), four `WetFloorCone` (1 kg hull), and two `GazTank` and a `GazTankLittle` (hulls; `GPE_Destructible_Gen` objects).

**Keyframed bodies (type 2)** besides the ragdolls: the doors (`GPE_Door_MetalClassicBlue($DAD)_0`, 148 kg box plus a door zone; `GPE_Door_MetalBar01B/F`, 24.7 kg convex), the drawers `GPE_Loot_*_Tiroir` (31–33 kg box), `GPE_Loot_MetalRackDoor` ×3 / `MetalClosetDoor` (box + triMesh in group 13), the shelves `PFB_GPE_Shelves` (group-0 meshes), the player's and the zombies' capsules.

**Player** [V]: `Puppet_HM_First_Capsule.mtn` (`0x98D025B0`), type 2, one capsule **r 0.5, halfLength 0.5**, turned upright and centred 1.0 m up (z 0 … 2.0 m), m_mass 1309, group 3 (rules 0x40000: projectiles only), queryFlags 0x20A4. Its repulsive zone, `Puppet_HM_First_Repulsive_zone.mtn` (`0x38D02003`) and `Puppet_HM_First.mtn` (`0xA8D0049F`): capsule r 0.5, halfLength 0.75, centred at z 0.75, group 16 (rules 0x1012: groups 1, 4, 12), queryFlags 0x800A8; Strength 1, RotationFactor 0.2, Centrifugal 0, Movement 1 (`Puppet_HM_First.mtn`: 30 / 0.2 / 0.5 / 0.5). Third-person Daren: `Puppet_Daren_Third.mtn` r 0.35, halfLength 0.35, damping 0.999 / 0.999. **Who carries them** [V data]: the player's fixed part `Player_Fixed_Part_First.obj` (`0x38D01FF5`, kit world F6000AA9) has `Puppet_HM_First_Repulsive_zone.mtn` (its MTN rank 0) and `Puppet_HM_First_Capsule.mtn` (rank 1), so the live player's puppet (`Casual_First_H_M_Reg_Test.obj`'s copy, which merges the fixed part) carries the repulsive zone that pushes the props (group 16 collides with 1, 4 and 12; the user confirmed in retail that drums, carts and cones move when the player walks into them, 12); `Puppet_HM_First.mtn` (Strength 30) belongs to `Puppet_HM_First.obj` (`0xA8D00496`), which no level or kit loads [I].

**Zombie** [V]: `Fixed_Part_capsule_6.mtn` (`38D02627`, MTN rank 0) is a **repulsive zone** (capsule r 0.5, halfLength 0.75 at z 0.75, group 16; Strength 1.5, RotationFactor 0.2, Centrifugal 0, Movement 1; body flag 0x2000: it follows the skeleton between the feet (A0 `0x58988870`, A1 `0x9B14362C`) and the head (B0 = B1 `0x07C159A2`)); `Fixed_Part_skeleton.mtn` (rank 1) the ragdoll (5).

## 3. Runtime: the manager, the worlds, the frame

**Component for role 68** [V]: the motion modifier, class 0x44, vtable `0xCA3CD8`. Load request vt+0xBC `0x7C8220` → callback `0x7C8270` (creates the modifier with `0x750B60` and parses with `0x7C8320`); AfterLoading vt+0xC0 `0x7C8150`; script natives vt+0x34 `0x7C4CF0` (the 108 `MOTION_*`, all bound to the empty `0x829D80`, 4.9).

**The physics entity** [V]: `0x750B60` → `0x750BE0` → `0x72CE40(name, 0)`: an entity (0x174 bytes, `0x72C0C0`, vtable `0xCA22A8`, +0x10 world index) in **world 0, "Physics Main World"**, with its own library entity (`0x877D10`), so each `.mtn` modifier is one library entity (which the pair filter and the queries' ignore lists go by). World 1, "Physics Zde World", holds the `.zde` zones (`0x75CC90` passes 1).

**Creation and insertion** [V]:

1. AfterLoading `0x7C8150` creates the physics side with the entity's lists frozen (entity +0xC = 1), then thaws them: `0x750C90` per body vt+0x0C (the library body, the wrapper bound by `0x741160`, `0x73E0F0` applying mass, damping, sleep, the centre of mass and the flags), then vt+0x10 `0x742320` (the shapes); `0x7524B0` the contact-analysis flag (entity vt+0x4C), `0x752420` the contact-analysed bodies (vt+0x58, +0x54), the contact sounds (`0x752500`); each constraint's link `0x7C2DA0` (4.6).
2. **Activation**: the object's init `0x632250` calls the modifier's vt+0x1C `0x7506C0`: the entity's activation frame (+0x158 = the manager's physics frame), the skeleton resolved (`0x752120`: the object's first SKL component with a skeleton, kept at mdf +0x2C), every body snapped to its target (`0x740350`), then `0x750780`: the entity added to its world (vt+0x18 `0x72CC50` → library `0x877A30`) unless the object's +0x18 has 0x4000000 (its setter isn't traced), each body flagged inserted (`0x752160`, wrapper 0x800) and the joints created (`0x7C3590`, retried at every insertion for the modifier's own constraints and for those other modifiers link to it). Removal: vt+0x14 → `0x751E80` / entity vt+0x1C `0x72E3F0`.

**Apply changes** [V]: modifier vt+`0x9C`, `0x7503F0`, propagates apply changes to every body. Its flag is set for sector-driven changes (`0x632250`), which require owner control bit `0x400`; the clear-flag path (`0x630A10`, also direct modifier control) is suppressed by owner flag `0x10000`. `0x7403F0` changes wrapper flag 2 and calls `0x729D10`, whose active test requires flags 2, 1 and `0x800` together. An enabled nonstatic sleeper is woken with zero linear and angular velocities; applying the modifier also refreshes the entity's activation frame. This callback is mirrored. Its absence left an inactive third-person capsule colliding with the player's thrown molotov ([../gameplay/throwables.md](../gameplay/throwables.md) 3); the correction also removes contact sounds generated by inactive bodies. On reactivation, the refreshed timestamp suppresses contact sounds for the next 20 physics frames (`0x72FCF0`), including the old placed-body frame-2/3 sounds. Disabling an unused player puppet also removes its stale query obstruction, changing attack clearance and candidate backpack cameras. The [full regression audit](../gameplay/throwables-regression-audit.md) lists every affected case and the original's lifecycle calls. The MOTION solver is unchanged.

**The manager and its worlds** [V]: the physics manager (`DAT_00D327E8`, also `physics::Interface`, `0x63FB60`) makes both worlds (`0x645850` → `0x7311B0(name)`: a library world `0x877890` and a wrapper of 0x104 bytes, `0x7302E0`, vtable `0xCA2360`), each with gravity **(0, 0, −20)** (`0x731710` → `0x877B90`, over the library's −10). Main: step mode 0 with 2 steps; Zde: mode 0 with 1 step and 1 solver iteration (`0x877BF0`).

**The frame** [V `0x603290`]: event 2, the object pass (`0x601010`: the AIs, the action kits, the DYNs), the apply pass (`0x601280`), events 6 and 3, the old-transform pass (`0x610BE0`), **the physics** (`0x647E00(1)`), event 1 (the AfterPhysics callbacks), event 4, … the render pass (`0x63B910`). So MOTION sees this frame's animated bones and the gamecode's AfterPhysics callbacks see this frame's physics.

**The physics** (`0x647E00`, skipped while the manager's +0x20 or +0x21 is set, a pause): each world `0x7317A0(dt)` with dt = min(frame dt, mgr+0x1C = 1/15) (`0x645620`; the frame dt is itself at most 1/6 s, `0x469930`), then the manager's frame counter (+0x14) and physics time (+0x18) advance and query context 1 is flushed (iface vt+0xFC(1): the asynchronous rays). Step modes by world +0xEC (+0xF0 fixed step 0.02, +0xFC max/fixed steps, +0xF4 current h, +0xF8 remainder, +0x100 steps this frame):

- 0: n = +0xFC, h = dt/n (**both worlds: Main 2 substeps of dt/2, Zde 1**)
- 1: accumulator, h = 0.02, n = floor((dt + rem)/0.02) clamped to [1, +0xFC]
- 2: n = min(round(dt/0.02) + 1, +0xFC), h = dt/n
- 3: n = min(ceil(dt/0.02), +0xFC), fixed 0.02 steps plus a last remainder step (> 1e−7)

**A world's step** (`0x7317A0`) [V]:

```
pre-frame (0x731070, frame dt; the world's list +0xC):     each MTN entity's drive (0x7521D0 → per body 0x741220, 4.3);
                                                          each ZDE's (0x75E4E0)
per substep:
    pre-substep (0x731140): buoyancy (list +0xAC, 4.8)
    the library's step (0x731EE0 → 0x877990(h), motion_library.md 3)
    post-substep (0x730FD0): contacts gathered for the bodies with reports (+0x5C, 0x799C50), overlaps for the zones (+0x6C, 0x799DB0)
post-frame (0x730AE0, frame dt), in this order:
    1 floating-zone exits (0x79D6C0)        2 overlap reports         3 contact reports (0x7995B0: one per other body)
    4 effectors (+0xBC, last to first, 4.5)  5 evolutions (+0xCC, last to first)
    6 repulsive zones (+0x7C)  7 door zones (+0x8C)  8 floating zones (+0x9C)
    9 the write-back (+0x1C: 0x752260, 4.3)  10 contact analysis (+0x2C)  11 contact sounds (+0x3C, 4.7)
    12 the disabled pairs re-tested (+0xDC, 0x72A600)  13 extraction (+0x4C, last to first, 4.4)
```

**The lists** (`0x72F9A0`, per entity; `0x729E10` per body) [V]: pre-frame: in a world and with an enabled keyframed body, or a dynamic body whose parent joint is motorised; post-frame: in a world and with a dynamic body, or a keyframed body in a pose blend; analysis, sounds and extraction: a dynamic body and their own switch (extraction: a period ≥ 0). **A purely dynamic prop is never in the pre-frame list**: moving a prop's object by script doesn't move its body (only a teleport, entity vt+0x40, does).

**The disabled pairs** [V `0x7307A0`, `0x7308E0`, `0x730950`, `0x731240`, `0x8779F0`, `0x877AB0`]: the world's vt+`0x14` keeps two bodies from colliding: when both library bodies are enabled (`0x878B10`), each has a shape that detects (body vt+`0x98`, `0x7262A0`: a shape's vt+`0x6C`, the entry's bits 0x2 and 0x4) and both entities are inserted (+8's +0x14), and the pair isn't apart already (vt+`0x1C` → `0x877AB0`: A's world's broadphase vt+`0x18`, `0x914930`), the library's broadphase keeps it apart (`0x8779F0` → vt+`0x10`, `0x911FF0`: the canonical entry's serials, taken out of every update's pairs, [motion_library.md](motion_library.md) 8.3). vt+`0x10` does it for a body and each body of an entity, vt+`0xC` for each body of one entity and each of another's. The gamecode's: a thrown hat and its zombie (`0x1008CA20`), the spit and its owner's ragdoll (`0x1004A1B0`). Mirrored in `motion::PhysicsWorld` (`disablePair`, `disablePairs`, `pairDisabled`); the flag's contact drop (`0x7302B0`, `0x730A00`) and the post-frame's re-test (12, `0x72A600`) aren't (no caller passes the flag; deviations.md T51).

**Collision groups** [V `0x6460A0`, the 20 × 20 table at `0xDA7838` filled at the first call]: `rules[g]` (u64 at mgr+0x28+8g) has bit c when the table's cell (min(g, c), max(g, c)) is 1. A pair of bodies of different entities collides when `(A.rules & B.groupBit) | (B.rules & A.groupBit)` is nonzero; two bodies of one entity also need their local groups and rules to pass the same test ([motion_library.md](motion_library.md) 8.2). The rules:

`g0 0x1012, g1 0xD9813, g2 0x40000, g3 0x40000, g4 0xD9803, g5 0x40000, g6 0, g7 0x40000, g8 0x100, g9 0x200, g10 0x400, g11 0x41012, g12 0xD9813, g13 0, g14 0, g15 0x41012, g16 0x1012, g17 0, g18 0x498BE, g19 0x1012`.

| Group | Holds [V data; I the names] | Collides with |
|---|---|---|
| 0 | LD collision surfaces (`DEC_MAP_*`, `DEC_TOPO_*`, `COL_*`), loot furniture | 1, 4, 12 |
| 1, 12 | dynamic props, hats, pendulums | 0, 1, 4, 11, 12, 15, 16, 18, 19 |
| 2 / 3 | NPC / player capsules | 18 |
| **4** | **a ragdoll's bodies while physical** | 0, 1, 11, 12, 15, 16, 18, 19 |
| **5** | **a ragdoll's bodies while keyframed** (the file's group) | 18 |
| 6 | a ragdoll's hit shapes (larger capsules for rays and sweeps) | nothing |
| 7 | level art render meshes | 18 |
| 11 | misc | 1, 4, 12, 18 |
| 13, 14 | query-only detail meshes | nothing |
| 15 | floating (water) zones | 1, 4, 12, 18 |
| 16 | repulsive zones | 1, 4, 12 |
| 18 | projectiles (grenade, molotov, flare, spitter) | 1–5, 7, 11, 12, 15, 18 |
| 19 | door zones | 1, 4, 12 |

**Groups 4 and 5 swap** [V `0x7A0320`, from the keyframed switch `0x729350`]: when a body stops being keyframed, each of its group-5 shapes becomes group 4 (rules recomputed from the table, `0x79FE10(4, 1)`); when it becomes keyframed, group 4 becomes 5. So an animated ragdoll touches only projectiles (and the library skips keyframed–static pairs anyway), and a physical one lands on the LD surfaces (group 0), never on the render meshes (group 7), and pushes props; ragdolls don't touch each other (4 isn't in rules[4]). The effectors' own group change (`m_immediateCollisionGroupChange`) is 0 in every shipped configuration.

**Query flags** [V]: a shape with `m_flags` 0x10 takes its query flags from its group (`0x7A82A0` → `0x647F00(flags, group, 0)`): the bits `0x645320` answers for (0x4, 0x8, 0x10, 0x20, 0x40, 0x80) from the file's `m_queryFlags`, the others from the group's defaults (mgr+0xC8+8g, `0x647340`):

| Group | 0 | 1 | 2 | 3 | 4, 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Query flags | 0xAA | 0x1854 | 0x40A8 | 0x20A4 | 0x200A8 | 0x10064 | 0x55 | 0x100 | 0x200 | 0x400 | 0x57 | 0x10A8 | 0x854 | 0 | 0x40058 | 0x800A8 | 0x8000 | 0x1000A8 | 0x2000A8 |

### 3.1 A query's filter and a hit's surface [V]

A query's params (`0x6400A0`, vtable `0xC94A20`) carry an any-mask at +0x10 (**0x52801** by default), an all-mask at +0x18 (0) and the materials' masks at +0x20 (−1) / +0x24 (0); a shape passes when `(queryFlags & any) != 0`, `(queryFlags & all) == all` and its material's `queriesFlags` pass likewise (every material's are 0xFFFFFFFF) ([motion_library.md](motion_library.md) 9.2). So a default ray sees groups 1, 3, 6, 7, 11, 13 and 15 but **not group 0**: in the Safe House it hits the level art's render meshes (group 7, query flags 0x55) and never the LD surfaces `DEC_MAP_SafeHouse_MC_Home*` (group 0, 0xAA), which lie 0.1 mm below the floors (at the spawn: `LT_Floor01SafeHouse` at z 57.9140, `DEC_MAP_SafeHouse_MC_Home_Inside` at 57.9130). A zombie's group-6 hit shapes (0x10064) answer 0x52801 and the bullets' 0x50801 by bit 0x10000, never the lines of sight' 0x801; its group-4/5 shapes (0x200A8) answer only masks with bits 0x8, 0x20, 0x80 or 0x20000. Rays and sweeps meet mesh triangles **from the front only** (front: (P1 − P0) × (P2 − P1) in the `.geo`'s index order).

**A hit's surface** (hit vt+0xC, `0x7347D0` → `0x645540(body = hit+4, shape = hit+0xC, triangle = hit+0x14)`): on a triangle-mesh shape (the shape's vt+0xC is 5), the body's owner (the MOTION modifier) has its `.mat` at +0x48 (1b); the triangle's element is found by walking the `.geo`'s elements' triangle counts (`0x6456A0`), and the element's material id (its u16 at +4) picks the list's material (`0x6457C0`; none past the list's count); the result is that `.mta`'s +0x20, its sound id (`MAT_SoundTypeIdGet`, stored by `0x54CAF0` from data offset 18), 0 without a material. On other shapes it's the shape's own soundMaterialID (+0x14). The hit's object (hit vt+0x14) is the body's owner's +0x20.

**Which `.mat`** [V data]: for the level art the `.mtn`'s `.mat` is the render material list (e.g. `LT_Floor01SafeHouse.mtn` → `LT_Floor.mat`: element 2 → `Co_Co_LoU_LinoTiles.mta`, sound 4 Concrete); the LD surfaces' is `LD_Surface.mat`, whose sound ids don't follow the Material switch's names (`Concrete.mta` 1, `Wood.mta` 3, `Metal.mta` 2, `LD_Trottoir.mta` 1). Floor-level props with mesh bodies in group 7 (the junk and cardboard debris `PFB_Pr_Gen_Sta_Drt_*`, 1–30 mm above the floors, Dirt 1; plastic sheaths, Plastic_Boomy 34) are hit before the floor under them.

## 4. The engine's layer

### 4.1 The entity (`0xCA22A8`, 0x174 bytes) [V]

| Offset | Field |
|---|---|
| +4 / +8 | owner modifier / library entity |
| +0xC | u8: lists frozen |
| +0x10 / +0x14 | world index / world wrapper while inserted |
| +0x18 | u8 m_contactAnalyze |
| +0x1C | the contact-analysed bodies' indices (data +0x20, count +0x24) |
| +0x2C / +0x38 | previous / current averaged velocity v̄ |
| +0x44 / +0x48 / +0x4C / +0x54 | impact threshold / movement threshold / hysteresis / persistence |
| +0x50 | u8 moving |
| +0x58 / +0xDC | current / last contact record (0x7C bytes, vtable `0xCA2274`) |
| +0xD4 | persistence timer |
| +0xD8 | contact state bits (initial 0x22; 4.7) |
| +0x158 | the physics frame at activation |
| +0x15C / +0x15D | u8 m_soundsOnContacts / m_soundImpactStopsOtherSounds |
| +0x160 … +0x168 | sound handles |
| +0x16C / +0x170 | m_skeletonExtractionPeriod / its timer |

| Slot | Function | Meaning |
|---|---|---|
| 04 / 08 | `0x72DE60` / `0x72DEA0` | the owner if it's an MTN (0x44) / a ZDE (0x13) |
| 0C | `0x72DE40` | the modifier's rank among its object's MTNs (`0x7510C0`) |
| 10 / 14 | `0xBCA130` / `0x72DFA0` | world wrapper / is in a world |
| 18 / 1C | `0x72CC50` / `0x72E3F0` | add to / remove from its world |
| 20 | `0x72EE70(bool)` | every body's enable (vt+0xDC) |
| 24 / 28 / 2C | `0x72DC90` / `0x72DCB0(i)` / `0x72E390(i)` | body count / body wrapper i / destroy body i |
| 30 / 34 / 38 | `0x72DD30` / `0x72DCF0(i)` / `0x72E3C0(i)` | joint count / joint i / destroy joint i |
| 3C | `0x72DBB0(out)` | the enabled bodies' AABB |
| 40 | `0x72CD10` | every body snapped to its target, velocities zeroed (`0x740350`): a teleport |
| 44 | `0x72D030` | extraction, `0x72CFB0(0.5, one-way)` (4.4) |
| 48 | `0x72CD40(id, f)` | **effector command** → `0x7A0DA0` (4.5) |
| 4C / 50 | `0x72EEE0(bool)` / `0x72DF80` | contact analysis on / off (each listed body's reports, vt+0xEC) / get |
| 54 / 58 / 5C / 60 | `0x72C580` / `0x72CD80` / `0x72DD70` / `0x72DD90` | add / clear / count / get a contact-analysed body |
| 64 … 78 | `0x72F110`, `0x72DDE0`, `0x72F0A0`, `0x72DDC0`, `0x72F180`, `0x72DE00` | set / get the movement threshold, hysteresis, persistence |
| 7C / 80 | `0x72DE20` / `0x72DD50` | contact state bits (+0xD8) / &last contact record (+0xDC) |

### 4.2 The body wrapper (`0xCA2038`, 0x13C bytes, ctor `0x7237B0`) [V]

+4 the `.mtn` body, +8 the entity, +0xC the library body, +0x10 the joint to its parent (the joint's attached body), +0x14 flags (1 enabled, 4, 8 contact reports, 0x10 effector on contact, 0x40 overlaps (zones), 0x100 repulsive zone, 0x200 repulsive all round, 0x400 floating zone, 0x800 inserted, 0x2000 the `.mtn` flag 0x800, 0x4000 a capsule following the skeleton, 0x8000 door zone), +0x18 / +0x24 linear / angular damping, +0x2C the substeps' library contacts (0x108 bytes each), +0x3C / +0x40 contact reports (0x7C each), +0x4C / +0x50 the substeps' library overlaps (0x10 each) and +0x58 their counts per substep, +0x6C / +0x70 overlap reports (0x10 each; 4.8), +0x88 … +0x94 the shoot / floating / repulsive / door sensibilities, +0x98 the floating zone it's in, +0xBC its submerged fraction, +0xC0 / +0xC4 / +0xCC / +0xD0 a repulsive zone's Strength, RotationFactor, Centrifugal and Movement (30, 0.2, 0.5, 0.5 from the constructor) and +0xD4 … +0xE0 its bones.

| Slot | Function | Meaning |
|---|---|---|
| 08 | `0x725990` | the body's index in its entity |
| 0C | `0x726450` | is static |
| 10 / 14 / 18 | | shape count / shape i / a shape's index |
| 1C | `0x725480(out)` | AABB |
| 20 / 24 | `0x729610(v, wake)` / `0x725A50` | set / get the linear velocity |
| 28 / 2C | `0x728F50` / `0x725540` | set / get the angular velocity |
| 30 | `0x7249B0(J, shot, wake)` | central impulse: v += J/m (library `0x8EBEE0`) |
| 34 | `0x724A30(J, P, shotJ, shotP, wake)` | impulse at a world point (`0x8EBCA0`) |
| 38 | `0x724AF0` | impulse at a local point, always wakes |
| 3C | `0x724930(J, shot, wake)` | angular impulse: ω += I⁻¹J |
| 40 / 44 | `0x7296B0` / `0x725B10` | set / get the mass |
| 48 / 4C / 50 | `0x729040` / `0x7257D0` / `0x725F60` | density (× 1000 × volume) / get / volume |
| 54 … 60 | | set / get the local centre of mass, the world one, automatic |
| 64 | `0x7259C0` | inertia tensor |
| 68 … 74 | `0x729520`, `0x725A10`, `0x728EC0`, `0x725500` | linear / angular damping (through `0x724D90`) |
| 78 / 7C | `0x729CB0` / `0x725F00` | set / get the world matrix |
| 80 / 84 | `0x729950` / `0x725C20` | set / get the position |
| 88 | `0x728BB0(group, fromTable)` | every shape's collision group (`0x79FE10`) |
| 8C … AC | | per-shape setters (rules, query bits, …); AC `0x728D40`: every shape's collision on / off (the doors) |
| B0 / B4 | `0x7292F0` / `0x725950` | ignore gravity |
| B8 / BC | `0x728E60` / `0x7254C0` | can sleep (false: never sleeps) |
| C0 … D4 | | sleeping linear velocity, angular velocity, still duration |
| D8 | `0x726410` | **is asleep** (library state 2) |
| DC / E0 | `0x729120` / `0x7261B0` | **enable** / is enabled (wrapper flag 1; a disabled body leaves the world's lists) |
| EC / F0 | `0x79B930` | contact reports |
| F4 / F8 | | contact count / contact i |
| FC / 100 | `0x729350` / `0x7261E0` | set / get keyframed (4.3) |
| 104 / 108 | `0x729470` / `0x7294B0` | the library's move-to actions (a position / a matrix) |
| 134 / 138 / 140 | `0x7263E0` / `0x729990` / `0x729970` | is a repulsive zone (flag 0x100) / its Strength (+0xC0) / its RotationFactor (+0xC4) (4.8) |
| 148 / 14C | `0x729880` / `0x725B60` | **set / get the move mode** (4.3) |
| 150 … 15C | | parent body index; children count / child i |

**The "shot" flags** [V]: on the impulse (`0x7247C0`) J × m/√(0.4 + 0.6m) × the shoot sensibility (+0x88) × (in a floating zone: the zone's +0x118, else 1); on the point (`0x724660`) P × 0.4 + the centre of mass × 0.6.

**The joint wrapper** (`0xCA2198`, 0x24 bytes, `0x72AB70`): +8 base body, +0xC attached body, +0x10 the library joint, +0x14 / +0x18 the spherical motor's on flag and strength, +0x1C / +0x20 the hinge's. Slots: vt+4 the library type (3 hinge, 5 spherical), +0x10 / +0x14 motor on, +0x18 the spherical motor's target matrix, +0x1C / +0x20 the hinge motor's mode, +0x24 the hinge's target angle. A motor strength s in [0, 1] becomes the library gain 10^(6s) − 1 (`0x72AC60`; 999,999 at the info's strength 1), the description's maximum force, and a strength of 0 is a motor off.

### 4.3 Move modes, the bones' drive and the write-back [V]

**Move modes** (`0x729880` set, `0x725B60` get):

| Mode | Set | Meaning |
|---|---|---|
| 0 | keyframed off, parent motor off | free (physical, limp) |
| 1 | keyframed on, motor off | **keyframed**: driven by velocity toward the bone or the object |
| 2 | keyframed off, parent motor on | **powered**: physical, its joint to its parent motorised toward the animation |
| 3 | (getter only: a static body) | |

Mode 2 on a body without a parent becomes 0 (`0x7A1630`: there's no joint to motorise). Every type-2 body starts in mode 1.

**Pre-frame drive** (`0x741220`, once a frame with the frame dt, for a body whose library body is enabled, `0x878B10`):

```
mode 0: not bone-linked and the target differs from the body by more than 1e-4 (a row's x, y or z): teleport to Target()   // 0x729C50
mode 1: T = in a pose blend (evolution 0): interp(the captured start, AnimLocal(), p) (0xBB8290) × (the parent body's physics
             matrix, or the object's for a root; 0xB6AD40)  else Target()
        DriveTo(T, dt, 100, 1000 × π)                                                     // 0x7267B0
mode 2: the parent joint's motor toward inverse(AnimLocal())                              // 0x7264D0
mode 3: teleport to Target()

Target (0x73F200): linked 0: the object's matrix; linked 1: the bone's world matrix (skeleton[bone] × object, 0x637A70);
                   no skeleton or an unknown channel: identity; then orthonormalised (0xB6B760)
AnimLocal (0x73CEF0): skeleton[bone] × inverse(skeleton[the parent body's bone]) (the bones' matrices in the object, 0x637F50;
                   the inverse of a rigid matrix inlined: the 3x3 transposed, T' = ((X'·(−T.x) + (0,0,0,1)) + Y'·(−T.y)) + Z'·(−T.z))
DriveTo (0x7267B0): the current matrix (0x878A60); at the target (every row's x, y, z within 1e-4): each velocity with a
         lane above 1e-3 set to zero (vt+0x20 / +0x28, woken); else
         1/dt by rcpps and two Newton steps; v = (T's centre of mass − the current one)·(1/dt), each ((r0·c.x + t) + r1·c.y) + r2·c.z
         with the local centre (vt+0x58); q = q_T ⊗ conj(q_current) (0xBB8780; q_T negated when (x + z) + (y + w) of their
         products isn't positive), ω = 2·asin(q.xyz)·(1/dt) per lane (asin(x) = π/2 − √(1 − |x|)·P(|x|), the vector maths'
         polynomial, x's sign ORed in); |v|² = x² + (y² + z²) ≥ 100² or |ω|² ≥ (1000π)²: teleport to T (a NaN passes),
         else v and ω set (vt+0x20, +0x28, woken)
Mode 2 (0x7264D0): a hinge's target angle (joint vt+0x24) = the angle (0xB67030) from the base's secondary axis to the attached
         one's through the matrix ((r1·b.y + r0·b.x) + r2·b.z), signed about the base's axis (the library's description
         unswapped, 0x87C5E0); a spherical joint's target matrix (vt+0x18) the matrix itself
```

**Post-frame write-back** (`0x752260`, the post-frame list, bodies in index order; each with its library body enabled):

```
a bone-linked body with a parent:  the bones from its bone's father up to (not including) the parent body's bone get
    their bind local matrix back (0x740E40: skl+0x3C ← the skeleton's bind locals; skl+0x64 = 0, +0x65 = 1)
write-back (0x741D70), skipped in mode 3, in mode 1 outside a pose blend, and in mode 0 asleep and not bone-linked:
    W = the physics matrix (0x73F400)
    linked 0: the object's matrix and position ← W
    linked 1: skl.local[bone] = W × inverse(P), P = the world matrix of the bone's skeleton father (0x637A70, or the
              object's for the skeleton's root; the inverse inlined as AnimLocal's)         // 0x73C930
```

So **the physical pose replaces the animated one outright** (no weight, no blend): the skeleton's local matrices are overwritten after the animation wrote them, the bones between two bodies (Spine, Neck, the shoulders) sit at their bind pose while the entity has a physical body, and **the object doesn't follow** a bone-linked ragdoll (the root bone's local carries the displacement; the gamecode moves the object under the hips itself, 5.3). The only blend is the evolution type 0 of a keyframed body: from the pose captured when the effector applied to the animated pose (4.5).

### 4.4 Extraction [V `0x72D060`]

"Extract" is a de-penetration of a ragdoll from the walls, not the bones' extraction: from body 0, recursively over the children, a world ray (mask 2) from the parent's AABB centre to the child's (with entity vt+0x44's factor 0.5, first pushed outward along their offset by a ray against the child body itself, iface vt+0x80, mask 0x20000; the periodic run also casts back, and a child passes only if both agree); a blocked child (or one whose parent was) is moved by the offset to the last clear ancestor's centre. Entity vt+0x44 runs it after an effector with `m_extractBonesAfterApply` (`0x72D030`: factor 0.5, one way); the world's list +0x4C runs it every `m_skeletonExtractionPeriod` seconds (2.0 for the zombie) while body 0 is awake (`0x730200`: factor 0, both ways). The push's ray (against the ragdoll's own entity, mask 0x20000, from the child's box centre along the offset over half its box's diagonal, `0x72DEE0`) starts inside the child's sphere or capsule, which the library's rays don't hit from inside: no push, so a child is tested on the line between the two centres. Both ways, a child is clear when the two rays agree (both hit or neither); one way, when the ray doesn't hit. A blocked child is moved (vt+0x84, vt+0x80) by the offset from its box centre to the reference: the last clear ancestor's centre.

### 4.5 Effectors [V]

```
entity vt+0x48 (0x72CD40)(id, f) → zd_MTN_EffectorCommand (0x7A0DA0):
    id == 14: a random effector among those with m_canBeUsedAtSpawn (seed DAT_00D91CC0 = (seed·0xF25 + 0x7385) & 0x1FFFF,
              index ((seed >> 8) ^ seed) % count); none in the zombie's file
    else the first effector whose m_id == id
Trigger (0x7A1FC0):
    the world's pending effectors of this modifier cancelled (0x731560)
    no timer and no contact, or a timer and f == 0: Apply now
    else pending (world list +0xBC): timer = f (× the exe's random table DAT_00DB9360[(DAT_00DBB360++) & 0x7FF] with
         m_applyOnTimerRandomDeadline); the contact bodies flagged (m_flags 0x100, wrapper 0x10)
Update (0x7A1200; post-frame, last to first): the timer counts down by the frame dt (fires at 0); any contact body
    with a contact fires; firing clears the contact flags, applies and leaves the list
Apply (0x7A14A0): each configuration on each of its bodies (0x7A1520 → 0x7A1630), then the extraction when
    m_extractBonesAfterApply (entity vt+0x44)
per body (0x7A1630): mass > 0 → vt+0x40; linear / angular damping ≥ 0 → vt+0x68 / +0x70; motors ≥ 0 → the parent
    joint's strength (0x728F90); move mode ≠ −1 → vt+0x148 (2 → 0 without a parent); group change → vt+0x88(group, 1);
    evolution 0 → a pose blend at rate 1/|duration| (0x73F4B0, the start pose captured); evolution 1 → a motor
    evolution at rate 1/|duration| toward the goal (0x73F570)
Evolution (0x742030; post-frame, frame dt):
    type 0: p += dt·rate; ends when p crosses 1 (0x741EA0)
    type 1: s' = s − dt·rate; ends at the goal when it crosses it; written through 0x740460
```

The motor evolution's rate doesn't depend on its start: 0.1 → 0 "over 2 s" takes 0.2 s, and a goal above the strength would never end (known-bugs.md #65). The strength an evolution reads (`0x73F160`) and writes (`0x740460`) is the constraint info's (+0x68 a hinge's, +0x8C a spherical joint's) whose attached body the body is (`0x7A8990`), which the joint's strength setters write too (`0x72B5E0`, `0x72B790`). A pending effector's cancel (`0x731560`) doesn't clear its contact bodies' flags. A pose blend's start (`0x73F4B0`) is a bone-linked body's physics matrix against its parent body's (`0x73D830`, the same inverse) or another's own.

### 4.6 Joints [V]

AfterLoading (`0x7C2DA0`) links each of the modifier's constraints to its attached body: the owner object named by the info's key (the loader's resource of that key: `DAT_00DB9258` is `loa::Interface`, set by `0x608580`, and its vt+0x28 `0xB92EE0` → `0xB88A00` returns the loaded resource's pointer, under its mutex; the world's object of that key, as `OBJ_IsLoaded`) and that object's MOTION modifier of the given rank (`0x6339A0(0x44, rank)`), linked by `0x7C48C0` (out of the old target's back list, `0x73EEF0`, into the new one's, mdf +0x70, `0x857EC0`) with the attached body's index; none when there's no such object or modifier (`0x7C48C0(0, 0, 1)`). A modifier's entry into the world (`0x750780`) tries its own constraints' joints, then those of its back list: a constraint of another object's file is joined when the later of the two enters. `0x7C3590` makes the joint, once, when both bodies have wrappers in one world, differ and aren't both static (`0x7C2E20`; retried at every insertion, 3): hinge `0x7C3610` → `0x72B030` → `0x87C2D0`, spherical `0x7C3840` → `0x72B2C0` → `0x87C4B0`, point-to-point `0x72B1E0` → `0x87C3A0` (sixDof `0x7C32C0` → `0x72AD10`, which no file has): the base body first, the anchors and axes in each body's frame, a hinge without limits ±10000; into the entity when both bodies are of one (`0x8E4420`), else into the world ([motion_library.md](motion_library.md) 5.1). The constraint info's motor fields hold their constructor's values, which nothing in the data changes (hinge: mode 0 at +0x5C, target 0 at +0x60, maximum velocity 1000 at +0x64, strength 1 at +0x68; spherical: motor off at +0x60, the identity target at +0x64, 1000 at +0x88, strength 1 at +0x8C), and go into the library's description, the strength as its gain 10^(6s) − 1 (4.2). The joint wrapper (4.2) keeps the motor's switch or mode and its strength; when both bodies are of one entity, the attached body's wrapper points to it (+0x10, its parent joint). Two bodies joined aren't excluded from colliding: only their local rules decide (the ragdoll's do).

**The motors and the move modes** (4.3): mode 2 turns the parent joint's motor on (`0x729810`: a hinge's mode 1, a spherical joint's switch), modes 0 and 1 off; a strength (`0x7297B0`, a configuration's `m_immediateMotorsStrength`, 4.5) sets the gain (`0x72B5E0` / `0x72B790`), a strength of 0 turning the motor off without changing its mode or switch (`0x72B900`, `0x72B970`). A hinge's mode 1 drives toward its target angle at most at its maximum velocity, mode 2 (never set by the engine) reads the target as the velocity. The targets come from the pre-frame drive's mode 2 (`0x7264D0`: the wrapper's vt+0x24 for a hinge's angle, vt+0x18 for a spherical joint's matrix, each only while its motor is on).

### 4.7 Contact analysis and sounds [V]

```
Analyze (0x72F470, post-frame, an entity with m_contactAnalyze and a dynamic body):
    prev = cur; cur = average of the listed bodies' linear velocities (disabled ones count in the size)
    impact = found && |cur − prev| > 1.0 (the impact threshold)
    moving = |cur| > 0.3 ∓ 0.2 (the hysteresis: 0.1 to stay moving, 0.5 to start)
    the record of this frame (+0xDC, cleared first, 0x72EB20): the first listed body's first report (0x72EFA0)
    a contact: the timer = the persistence, the held record (+0x58) = this frame's (0x72F1F0); none while the timer
        (0.5 s) runs: kept found, the timer down by dt (to 0), this frame's = the held one
    state = found ? (was found ? 8 : 4) : (was found ? 2 : 1)
          | moving ? (was moving ? 0x80 : 0x40) : (was moving ? 0x20 : 0x10) | impact ? 0x100 : 0
Sounds (0x72FCF0), active(i) = SND vt+0x74(handle i) != 1, nothing in the first 20 physics frames after activation:
    (state & 0x104) and slot 0 not active: play slot 0 (the impact); SND parameter 0x7D = |cur − prev|
    in contact and moving, slot 1 not active (and slot 0 not active when m_soundImpactStopsOtherSounds): play slot 1 (the slide)
    slot 1 active: parameter 0x7D = |cur|
    no longer in contact and moving (or the impact stops it): stop slot 1
Play (0x72ED60): the sound's switch (SND vt+0x38, vt+0x4C with the surface), played, attached to the object;
    the surface = a 1 m ray along the contact's normal through its point, mask 1, its sound id (0x647B30 → 0x645540)
```

The DLL reads the state with entity vt+0x7C and this frame's contact with vt+0x80 (+0xDC; the ragdoll's rest, 5.3; the decay's effect, 7). **The reports** a body's analysis and contact triggers read (`0x7995B0`, post-frame, the bodies with reports): one per other body, from the first of the library's contacts with it gathered each substep (`0x799C50` → `0x8789D0`: every point of every manifold of the body's records, from its side, the normal toward the other body), none whose either object is destroyed. The surface ray (`0x647B30`, record vt+0x20) goes along the normal through the other body's point from half its length before it.

### 4.8 Zones [V]

| Zone | Library body | Wrapper flags | World list | Update |
|---|---|---|---|---|
| floating | static phantom | 0x40, 0x400 | +0x9C | buoyancy per substep (`0x79C6D0`), entries (`0x79D140`), exits (`0x79D6C0`) |
| repulsive | keyframed phantom | 0x40, 0x100 | +0x7C | `0x79D7D0` |
| door | keyframed phantom | 0x40, 0x8000 | +0x8C | `0x79ECB0` |

**What a zone overlaps** [V]: the library keeps an overlap record for each broadphase pair with a phantom body instead of a contact record ([motion_library.md](motion_library.md) 8.5). A zone's wrapper (flag 0x40, the world's list +0x6C) gathers after each substep its library body's overlaps (`0x799DB0` → `0x878AB0`: per record from its ring's head, {self, other, state, pair count}; the substep's count pushed on +0x58), and the post-frame (step 2, `0x799780`) remakes its **overlap reports** (+0x68, 0x10 bytes, vtable `0xCA8220`: +4 the state, +8 the zone's wrapper, +0xC the other's): one per gathered entry, unless an entry gathered in an earlier substep had the same other body and state, nor when either side's object is destroyed (`+0x18 & 2`); the gathered entries and counts are then cleared. A report's state is the record's: 0 the bodies began to overlap this step, 1 they still do, 2 they've parted; 3 marks a deactivated body (`0x799F00`, on a wrapper's deactivation: not mirrored, T60). The post-frame's list `+0x78`, which `0x799780` walks after the reports, is cleared with them first (`0x799370(0)`), so that walk never runs.

**A repulsive zone's parameters** (`0x73E8C0`, after the properties): Strength → +0xC0 (vt+0x138, `0x729990`), RotationFactor → +0xC4 (vt+0x140, `0x729970`), the `.mtn` flag 0x400 → wrapper 0x200 (all round, `0x743020`), Centrifugal → +0xCC, Movement → +0xD0, the flag 0x2000 → wrapper 0x4000 (`0x742FB0`), the bones A0, A1, B0, B1 → +0xD4..+0xE0. A wrapper made otherwise keeps the constructor's 30 / 0.2 / 0.5 / 0.5.

A repulsive zone skips the bodies it overlaps that are static (vt+0xC), keyframed (vt+0x100), of its own object, or of an object its object holds by a table link (`obj+0x58`'s first entry). So it **only pushes**: the player's movement is the DYN's (the COBs), which never sees MOTION's bodies, and the zone's own body is keyframed on the player, so nothing pushes back (one-way: the player walks through a corpse, moving it, at an unchanged speed).

```
repulsive (0x79D7D0, post-frame step 6, once a frame, no dt), per report (the count taken first), state ≠ 3:
    c = the body's AABB centre ((min + max)·0.5, 0x7255A0), v = its velocity (vt+0x24); zc the zone's AABB centre
    s = |vZ| (the zone's velocity, vt+0x24); dir = vZ/s when s > 0.001, else 0; s = 5 when 5 − s < 0; vZ = dir·s
    d = (c − zc) with d.z = 0; n = d/|d| when |d| > 0.001, else 0
    skip when not all round (wrapper 0x200) and (d.x·dir.x + d.y·dir.y) + d.z·dir.z < 0     // behind its motion
    k = n × Centrifugal
    a = 0xB6BCD0(dir, n, up)  (MTH_VecAngle's: from dir to n, counter-clockwise about up positive; π/2 for a zero vector)
    vR = 0x5D09D0(vZ, −a/2, up)  (it turns clockwise, so vZ goes half way toward n); u = vR/|vR| (1 when |vR| ≤ 1e−7)
    m = (vR − v) × Movement when (v.x·u.x + v.y·u.y) + v.z·u.z < |vR|, else 0
    J = (((k + m) × mass (vt+0x44)) × Strength) × the body's repulsive sensibility (+0x90)
    P = c − d × (RotationFactor × the AABB's largest extent: x against y, then against z, ties to the first)
    impulse J at P (vt+0x34 with shotJ and shotP 0; 0x8EBCA0), waking the body when |k + m| > 0.2
then, every frame, a skeleton-following capsule (shape 0 of engine type 3 and wrapper 0x4000; the skeleton is the
    MTN modifier's +0x2C, all four bones found): mid1 = (A0 + A1)·0.5, mid2 = (B0 + B1)·0.5 in the object's space,
    half = |mid1 − mid2|·0.5 (√((dy² + dx²) + dz²), 0x479410); when half > 1e−7 the shape's frame is 0xB631A0's
    (Y = (mid2 − mid1)/(2·half)) at (mid1 + mid2)·0.5 (shape vt+0x1C: the entry's transform, 0x87B4A0) and its half
    length half (vt+0xA0, 0x87A5B0)
door: ω = the zone's yaw rate, arc = 2r·sin(ω·dt/2); a body on the side the door turns toward gets its velocity
    along the zone's Y set to sensibility × RotationStrength × arc/dt and along X to sensibility × CentrifugalStrength
floating: below VelocityUpMaxNorm, an upward impulse volume × f² × Density·1000 × |g| × h × sensibility (f the
    submerged fraction; the water level waves within 20 m of the camera); entering plays its effects and sounds
```

The floating zones in full (the parameters, entering and leaving, the buoyancy's point, the splash, ripples and sound, the deactivation's exits `0x799F00`, the gamecode's vt+`0x130`) are in [../gameplay/water.md](../gameplay/water.md) 2; `motion/zone_floating.cpp` mirrors them.

**What the repulsive push does to a dead body** [V: the formula above with the data; the headless mode]: the player's zone has Strength 1 and Movement 1, and every body of the zombie's ragdoll a repulsive sensibility of 1.2 (`Fixed_Part_skeleton.mtn` +0xD0, which `0x743090` hands to the wrapper's +0x90; none of the sensibilities' setters is virtual, so the gamecode can't change them), so each push sets a body ahead of the player to 1.2 × vR, about 3.6 m/s at the 3 m/s walk; between the pushes the floor's friction and the joints to the bodies behind slow it. A body straight ahead stays ahead (the push turns only half way toward it) until the zone's centre passes its own, so walking through the middle of a lying body shoves it along at about 2.4 m/s for as long as the player keeps walking into it: 3.4 m in `zombie_dead_body` (the `_4` body's hips from y 2.33 to −1.05; the push ends at frame 185 as the player passes the hips, which stop within 0.25 m), 1.2 m in `player_corpse_push` (the player stopping 0.7 m past where it lay). A body to the side of the walk is pushed half way out of it and escapes. A zombie's zone (Strength 1.5) throws the bodies ahead of it at 1.8 × its speed. 12.11 asks retail.

### 4.9 `physics::Interface`'s other methods, the script natives, options and debug [V]

The interface's queries and the gamecode's calls are [physics.md](physics.md) A.3; its other slots (vtable `0xC94840`): +0xC make the worlds, +0x14 a world by name, +0x24 / +0x28 make / destroy an entity (world 0), +0x30 / +0x34 a rigid / static body, +0x38 … +0x48 sphere / capsule / box / hull / mesh shapes, +0x50 … +0x58 mesh descriptors, **+0x5C a point-to-point joint** (`0x643C40` → `0x72B1E0`: world, body, body, anchor A, anchor B; the hung zombie's rope), +0x60 a hinge, +0x64 a sixDof, +0x68 a spherical, +0x6C destroy a joint, +0x70 delete an object (the rope), +0x74 the default library material ("Default material", friction 0.25), +0x78 / +0x7C make / destroy a material, +0x100 … +0x108 ballistic helpers (a launch velocity for a distance and an apex height with |g|; speeds to reach a target), +0x10C RagdollMaxCount, +0x110 … +0x124 empty.

**The script natives**: all 108 `MOTION_*` (`MOTION_WorldGravitySet`, `MOTION_BodyLinearImpulseApply`, `MOTION_Report*`, `MOTION_RayCast*` …; `data/abi_map.csv`) are bound to `0x829D80`, an empty function shared with `EVE_Skip` (103 of them; 5 have no native: `MOTION_WorldGravityGet`, `WorldActivationSet`, `BodyCenterOfMassSet`, `BodySetIsDetectingCollision`, `BodyMatIdSet`), and the DLL calls none [V]. Their names still tell the library's vocabulary: "ray cast flags" for the query flags, "collision flags" for the group, "response flags" for the rules, "resting distance".

**Options** (`0x5FEA10`): `RagdollMaxCount[:N]` (`DAT_00D32700`, 5; a bare option gives 0) is the only physics one. **Debug**: no physics draw exists; `RDP_DisplayDebugInfo` is bound to the empty native; the error formatter "World %s / Object %s / Body %s / Shape %s / Material %s / Constraint %s / Mesh Descriptor %s / Mesh Triangle Index %d / Entity %s" (`0x641460`) builds a string nobody prints; the "[PHYSICS] [%s] Body rank is invalid." and "You need to have a SKL associated to this object." messages (`0x73F200`) are never printed (a bone-linked body without a skeleton targets the identity). The enemy manager's debug text has the ragdoll count (5.4).

## 5. Ragdolls

### 5.1 The zombie's: `Fixed_Part_skeleton.mtn` [V data]

The MTN of rank 1 (component 11) of `Zombie_Puppet_Fixed_Part_Ref.obj` (`38D0262B`), merged into every zombie body ([../gameplay/zombies.md](../gameplay/zombies.md) 2.2); the gamecode reaches it with `OBJ_MDFGet(obj, 0x44, 0, 1)`. All bodies type 2, `m_linkedEntityType` 1, sleeping 0.85 / 0.75 / 0.4 s, linear damping 0, angular damping 0.8998 (a log scale: each second keeps 10^−5.4 of the spin, [motion_library.md](motion_library.md) 4.2), flags 0x880 (contact reports; the overlap ignore when leaving keyframed). Each has two shapes: a collision shape in group 5 (rules from the table, query 0x200A8) and a larger hit shape in group 6 (query 0x10064) for the rays and sweeps.

| # | Bone (`H_M_reg_Skelet.skn`) | Parent | Mass kg | Collision shape (group 5) | Hit shape (group 6) | gm | Sound |
|---|---|---|---|---|---|---|---|
| 0 | Hips `DED10611` | − | 9.37 | sphere r 0.16 | sphere r 0.19 | 19 | 38 Body |
| 1 | RightUpLeg `757F1291` | 0 | 9.73 | capsule r 0.100, hl 0.164 | r 0.13 | 19 | 40 Leg |
| 2 | LeftUpLeg `176183F0` | 0 | 9.32 | r 0.095, hl 0.164 | r 0.13 | 19 | 40 |
| 3 | LeftLeg `060DF401` | 2 | 4.25 | r 0.080, hl 0.184 | r 0.13 | **27** / 19 | 40 |
| 4 | RightLeg `863D09FC` | 1 | 4.27 | r 0.081, hl 0.184 | r 0.13 | **27** / 19 | 40 |
| 5 | Spine1 `8F39FA4E` | 0 | 10.89 | r 0.18, hl 0.10 | r 0.20, hl 0.114 | 19 | 38 |
| 6 | Head `07C159A2` | 5 | 10.0 | r 0.12, hl 0.03 | r 0.17, hl 0.017 | 19 | 37 Head |
| 7 | LeftArm `EB830ADA` | 5 | 10.0 | r 0.075, hl 0.150 | r 0.10 | 19 | 39 Arm |
| 8 | LeftForeArm `89B93A80` | 7 | 5.0 | r 0.072, hl 0.124 | r 0.10 | **27** / 19 | 39 |
| 9 | RightArm `6BB3F727` | 5 | 10.0 | r 0.075, hl 0.150 | r 0.10 | 19 | 39 |
| 10 | RightForeArm `7257A1AA` | 9 | 5.0 | r 0.072, hl 0.124 | r 0.10 | **27** / 19 | 39 |

gm 19 is "Physics Ragdoll default" (friction 4, restitution 0.2), 27 "Ragdoll slide" (0.3, 0.2): the shins' and forearms' collision shapes slide. **Local groups**: each body's local group is its index and its local rules keep it from touching its neighbours: 0 not 1–5; 1 not 0, 4, 5; 2 not 0, 3, 5; 3 not 0, 2; 4 not 0, 1; 5 not 0, 1, 2, 6, 7, 9; 6 not 5; 7 not 5, 8; 8 not 7; 9 not 5, 10; 10 not 9. Since physical bodies are all in group 4 and 4 isn't in rules[4], a ragdoll's bodies never touch each other anyway (3, groups 4 and 5).

**Joints** (owner itself, rank 1): spherical 0→1 and 0→2 (cones 0.35 / 0.6, twist 0.314), hinge 0→5 (−0.6 … 0), spherical 5→6 (0.6 / 0.5, twist 1.3), 5→7 and 5→9 (1.2 / 1.2, twist 0.7), hinges 1→4 and 2→3 (−2.2 … 0), 7→8 and 9→10 (−2.3 … 0.2).

**Contacts**: analysed on bodies 0, 1, 2, 5, 6, 7, 9; impact `Zmb_Bsc_Sfx_Body_Land-Fall_SWITCH_RAGDOLL.smp`, slide `Zmb_Gen_Sfx_BodySlide_Lp.set`; extraction every 2 s.

### 5.2 Its effectors and who sends them [V data, code]

The gamecode's command ids are the effector ids (`0x10276080` → entity vt+0x48).

| Command | Effector | Triggers | Configurations | Meaning |
|---|---|---|---|---|
| 0x32 | 50 | at once; extract | bodies 1–10 mode 2, motors 0.5 (gain 999) | **powered**: the limbs follow the animation by motors, the hips stay keyframed |
| 0x33 | 51 | **timer (f) or the first contact of 1, 2, 5, 6, 7, 9**; extract | all mode 2 (the hips → 0), motors 0.1, evolution 1 → 0 at 0.5/s (0.2 s) | **limp** |
| 0x3C | 60 | at once; extract | all mode 2, motors 0.1 → 0 (0.2 s) | limp |
| 0x35 | 53 | timer (f; 0: at once); extract | all mode 0, motors 0 | **limp at once** |
| 0x34 | 52 | at once | all mode 1, pose blend over 2 s | **back to the animation** (the get-ups) |
| 0x36 | 54 | at once | all mode 1, pose blend over 0.5 s | back to the animation (from sleeping) |
| 0x3D | 61 | at once; extract | bodies 0–6, 8, 10 mode 2, motors 0.2, damping 0.1 / 0.2 | hanging, powered |
| 0x3E | 62 | at once; extract | all mode 2, damping 0.1 / 0.2, motors → 0 in 0.2 s | hanging, limp |
| 0xE | (random spawn effector) | | none in this file | nothing |

Effectors 15–21 are never sent by the zombie's code or its kit. **Who sends** [V]:

- the hit's enter (`0x10260650`, [../gameplay/melee.md](../gameplay/melee.md) 5.3): down, or a leg hit without a fall, and the gate (5.4): `+0x283` = `+0x284` = 1, **0x32(0)** then **0x33(0.9 × the generic's length)** (`0x10273300`; 0.9 at `0x1031DC54`), lying;
- the burn death (behaviour `0xB`, `0x102602B0`): the gate, 0x32(0), 0x33(1.0), generic `0x10001B`, lying;
- behaviour 9's enter (`0x10261440`) and the corpses (`0x10254CC0`): `+0x284` = 1, **0x35(0)**; a spawner's scripted phase with `m_Ragdoll` (`0x100ADA60`): lying, 0x35(0.1);
- the kit's signal list 3000 (`0x10271420`: each signal beginning this frame, its id and its length (`ACT_CurSignalLengthGet`); 0x3C only with `+0x283`; 0x3C, 0x33 and 0x35 lay the body down): `DEATH_Front_Heavy_Head_var1` / `_var2` 0x32 and 0x33 (1.467 / 1.533 s) at 0.033 s; `DEATH_Explode_*` 0x32 and 0x33 (0.400 / 0.433 s); `HIT_Back_Light_RightLeg_NoFall` 0x3C at 0.1 s; the `LYING_*_TO_STANDUP` get-ups 0x34 at 0.133–0.167 s; `SLEEPING_*_TO_CRAWL` 0x34 / 0x36; `Spawn_Hanging_Wait` 0x3E, `Spawn_Hanging_Booh1–3` 0x3D then 0x3E at 2.8 s;
- the body's start (`0x1008DEB0`): 0xE(0), which does nothing.

A new command cancels the modifier's pending effector (4.5): a death animation's 0x32 at 0.033 s cancels the hit's armed 0x33, which its own 0x33 re-arms with the signal's length.

### 5.3 A ragdoll's life [V; I where marked]

1. **Keyframed** (mode 1, group 5): every frame the bodies are driven by velocity onto their bones (4.3); the hit shapes (group 6) are what the bat's sweep and the bullets' rays hit.
2. **0x32** (the hit, a death animation): the limbs go powered: physical, in group 4, motorised toward the animation's relative rotations (gain 999), the hips still keyframed; leaving keyframed, each body ignores what it overlaps until clear (1c, 0x800); the extraction pulls blocked bodies back. The bones take the physical pose; the bones between the bodies sit at bind (4.3).
3. **0x33** fires at 0.9 × the death animation, or when a thigh, the spine, the head or an upper arm first touches something: every body powered with motors 0.1 falling to 0 in 0.2 s, the hips free: the body falls limp. Behaviour 9 and the corpses' 0x35 make it limp at once (mode 0).
4. **While it lies** the puppet's state (`0x10275F30`, every AI update after the steering's, with the object applied): `+0x280` some body is in mode 0 or 2, `+0x282` all are; `+0x281` idle (every such body asleep or disabled; 1 from the constructor `0x102708B0`), with the enemy manager's live count (+0x298) going up when a ragdoll wakes and down when it sleeps. Fully ragdolled, the steering (`0x102806F0`, after the root motion, before the push into the DYN) moves the object to the ground under the hips (a 1 m ray down from body 0, mask 2, nothing ignored, one hit; without a hit to the hips themselves): the velocity to that point over dt becomes its speed and direction (`0x10282190`), and the target's sight the way body 5 lies (`0x10276160`: its pose by `0x10276320` with ±0.707 (`0x3F34FDF4`) picks its row Y (poses 1, 2), X (3) or −X (4–6), made horizontal), faced at once; the repulsive zones of the object's first MOTION component are switched off (`0x10276F90`: on only with `m_bAuthorizeForcefield` and not fully ragdolled). `+0x282` also makes both of the push's special states ([../player.md](../player.md), Into the DYN; `0x1027FB50`): no ground snap, no vertical speed kept, gravity 0 and the feet sphere (ZDM 0) off, so the object stays where the follow put it; and the sight's magic-box turn (custom flag `0x1000`, `0x1027E6E0`) is skipped (mirrored since 2026-10-08; before, `+0x282` was read as 0 there, deviations.md T24 (9)). In the checks a lying body's object sits at the ground under its hips (the subway's floor: z 55.4592, where the DYN's feet sphere held it at 55.4593–55.4595) with no ground report (`gt` 0 in the headless mode's rows), and the sight at the frame a zombie goes limp keeps the target's (`motion_ragdoll_zcmd` at 2.167 s), which carries into its get-up.
5. **At rest** (behaviour 9's update, after at least 1 s, at most 5 s; `0x1008D780`): fully ragdolled, the hips asleep, or with contact analysis on, the state's "not moving" bits (0x30); otherwise the steering speed under 1e−7.
6. **The get-up** (behaviour `0x31`, [../gameplay/melee.md](../gameplay/melee.md) 5.3): the lying pose read from body 5's matrix picks `LYING_*_TO_STANDUP`, whose list 3000 sends **0x34**: every body keyframed again, blending from the pose it lay in to the animation over 2 s (its bodies back to group 5); `+0x283` = `+0x284` = 0.
7. **A death** stays limp. Once a death has lasted the actor's vt+0x170 (`0x10254EC0`), the enemy manager's cadaver loop (`0x10292D70`, the list sorted by `0x10291710`) calls each corpse's vt+0x1A0 (`0x10095FD0` → `0x10254CC0`): with 0 (a corpse past `ms_MaxCadaverCount` 8, which is also released, or one that isn't "cheap") the corpse is sent **0x35** every frame until it's fully ragdolled (the cap bypassed by `+0x284`); with 1 (cheap, `0x10254F20`, once `ms_MaxNonCheapCadaverCount` 2 corpses aren't) its modifiers other than the MTNs are switched off (its AI, kit and DYN), so it's frozen with its bodies still in the world, its state read once more (`0x10275F30`) and then no longer while its AI is off (its live count stays as it was). The cheap test: cheap already or at rest (the actor's vt+0x74: its puppet's vt+0xB4), no paf queued, its death its only behaviour, and its puppet quiet (vt+0x158 `0x100CF020`: the ragdoll idle and no effect going on, `0x10265D00`). The time dead (`+0x2F4`, 0 at the death's start) runs while vt+0x188: not with `m_KeepCadaver` (the subway's dead bodies keep theirs), and for a dead stance (`+0xE8A`, below) only once fully ragdolled (BunnyActor vt+0x184 `0x10095CC0`). The decay (behaviour 3, `0x10262B30`, once released: vt+0x19C) switches the repulsive zone off and every ragdoll shape's collision off (vt+0xA0(0, 0) [I]).
8. **A scripted dead body** (a spawner's phase with `m_Ragdoll`, `0x100ADA60`: the subway's 17 `LD_Spawner_Dead_01` bodies and its hung man): laid down (category 2), `+0x284`, **0x35(0.1)** at its phase's start, so it falls limp from its stance, the cap bypassed; a dead stance (category 2) sets the actor's `+0xE8A`. Their ragdolls count while awake: in the subway they hold the cap for the first seconds (11). **A living sleeper with `m_Ragdoll`** (the Palace's `SPW_Zombie_Echaffaud_Sleeper` at (−315.17, 68.80, 11.956), on the scaffold over the fire room, M06) is laid limp the same way from its `SLEEPING` pose at 0.383 s (0x35(0.1)). Two things the data gives it [V: headless rows, the library's contacts and joints at that frame; `zd_physics --motion-drop` probes]: its spawner stands on the COB 4.4 cm below the LD collision plank's top (`COL_Fire_Plank` / `COL_Salle02`, group 0, z 12.0), so its bodies start up to 10.7 cm inside the plank (the head; the shins 8 cm), and the sleeping pose bends the neck so that the spine–head joint's anchors are 0.12 m apart (the hips–thighs' 0.06 m); the first step throws the bodies at up to 5.2 m/s and 28 rad/s, mostly from the joints' correction (the 0.4 factor closes 0.12 m in a 1/120 s step at up to 5.8 m/s, where the contacts' Baumgarte term gives at most 1.2 m/s for 10.7 cm), and the body bounces and turns for 3 s. The plank's collision ends at y 68.95 along the whole walkway (bodies dropped at y 68.9 rest on it, at y 69.0 they fall), while the sleeper lies across that edge with its left arm at y 69.2 and its head at 68.9: it slides off at 3.6 s and falls 6 m to the fire room's floor (z 6.2) by 5.2 s, which is where its neck ends up below its hips. Nothing in this is the engine's own (the COB and MOTION surfaces, the spawn point, the pose and the ragdoll's anchors are data; the contacts, joints and solver are the traced library's), so 12.12 asks retail where it lies.

### 5.4 The cap [V]

`RagdollMaxCount` (5) reaches the enemy manager's `+0x29C` at its reset (`0x10292110`, the AI manager's init: `+0x298` = 0, `+0x29C` = physics vt+0x10C). The gate (`0x10276530`): `m_bAuthorizeRagdoll` and (`+0x280` or `+0x284` or `+0x298` < `+0x29C`, unsigned). **The cap counts awake ragdolls, not existing ones** (5.3, 4): a sleeping ragdoll frees its slot. The manager's debug text (`DAT_10379E8C+0x1080`): "Enemies alive=%d dead=%d cadaver=%d//%d (non-cheap=%d//%d)\nRagdolls=%d//%d". [I] A reset while ragdolls are awake would let later decrements wrap the count.

## 6. Props, hats, pendulums [V]

**Props** (the 519 `PFB_GPE_PHY_*` objects and the like; of the 731 objects with a dynamic body, the most common are packages, cans, plastic barrels, chairs, metal barrels, buckets, cones, bottles and tires, the rest hats, projectiles and explosive barrels) have no AI component: MOTION alone runs them. A prop is a dynamic body with a box or a hull (some with a query-only mesh in group 13), groups 1 or 12, contact reports and analysis on its body 0, its impact and slide sounds. What moves them: gravity and contacts (with the LD surfaces, group 0; other props; physical ragdolls); the player's and the zombies' repulsive zones (4.8); bullets (`0x1003C2E0`: an impulse along the shot × 10 at the hit, scaled by the shot flags; never on a zombie's body), the bat's wall hit (`0x100675AC`: central, along the swing's horizontal, the bat's `m_Effect_PafImpulse` 40) and the push (`0x100681D3`: along the pitched sight at the hit, the boots' 15), explosions (`Effect_Explosion`, `0x100407A0`: a sphere overlap with mask 0x110800, central impulses × (1 − 0.3·d/R)), mines and some special attacks (sphere overlaps, 10 × (1 − d/R)), scripts (`sharedLib::TriggerExec`'s `Exec_AddLinearImpulse` `0x1001EEA0` and `Exec_AddSphereImpulse` `0x1001F0B0`). `rabbids::GPE_MovableObjects` would push props by characters' zones and hits, but no object uses it ([../gpe/commodes.md](../gpe/commodes.md)); `GPE_Destructible_Gen` (28 explosive barrels and gas tanks) reads its body's centre for its effects.

**Hats** (`0x1008CA20`, [../gameplay/gore.md](../gameplay/gore.md) 4.3): the outfit's hat object (`ChGen_*_Hat*.obj`, its `.mtn` one 4 kg dynamic body, box and sphere, group 1, gm 25) duplicated, its MTN applied, each body set to the hat's matrix and given the impulse normalize(normalize(dir) + 1.5 up) × `m_HatEjection_ImpulsionFactor` at the hit point; the hat and the zombie's repulsive zone don't collide (world vt+0xC between the two entities). **Pendulums** (`VFX_Flesh_Pendulum1..6`): a type-2 sphere on the effect's own bone and a dynamic sphere (0.52 kg, damping 0.3 / 0.3) on a spherical joint (cones 3.14, twist 0.785), group 12: the effect spawn (`0x102728D0`) duplicates the object, links it to the stump's bone and snaps its bodies (entity vt+0x40); MOTION swings it, no command. **CUT** (`0x102663C0`) disables the lost part's own body (shin 3 / 4, forearm 8 / 10, head 6) with vt+0xDC(0) (written back to the `.mtn` body's flag 0x40, `0x72A2A0`).

**Hung zombies** (`0x100994A0`): the rope object is the tuning's `m_Constraint` (the subway's `GPE_cable_pendu.obj`, `m_ConstraintLength` 1.25; the spawner places the zombie `m_ConstraintLength` + 1.5 m under it); every ragdoll body's sleep thresholds lowered (angular 0.3, linear 0.3, still 0.4 s), then a point-to-point joint (iface vt+0x5C → `0x72B1E0`, "Hung zombie rope constraint") from the rope's MOTION body 0 at its origin to the head (body 6) at (`m_ConstraintLength`, 0, 0) in it, kept at `+0xEF4`; a later take releases the last one first (vt+0x70: `0x72B540` deletes the joint's wrapper, whose destructor `0x72AC10` leaves the library's joint in place); the hanging animations send 0x3D / 0x3E. **The rope's visual** is a skinned mesh on the rope object's own skeleton (`GPE_Cable_Pendu.skn`: `B_NurseHunged_base` `0xF00211B5`, its child `B_NurseHunged_Neck` `0xB09596B9` 1.38 m down at bind): the take keeps the rope's object (`+0xEF0`) and skeleton (`+0xEEC`), puts the base bone at the rope's origin (`SKL_GlobalTranslationSet`, native 1478 `0x716C50`) and hands the rope to the body (`0x1008D940`: `+0xA68` the object, `+0xA6C` its skeleton); after every physics step the body's callback (`0x100867A0`, after the look-at) banks the rope's object the way from the zombie's Neck (`0x8023796D`) to the rope's origin (`OBJ_BankingSet`, its sight kept) and puts the rope's neck bone at the zombie's Neck, turned as it (`SKL_GlobalTranslationSet`, `SKL_GlobalRotationGet` / `Set`), so the noose follows the body. (The engine draws a level object's skinned visual as a run-time item once the gamecode poses its skeleton: deviations.md T22 (1).) **The subway's hanged man** (`LD_Spawner_Scripted_Hunged Man`, in `SafeHouse_Common.wor`, applied from the level's load; checks `hanged_man_pose`, the object's and bodies' rows every 0.5 s for 5 s, and the render `subway_hanged_rope` at 5 s): his tuning is `Animation` `0x100022`, stance 2, `m_Ragdoll` 1, so his one scripted phase (`0x100ADA60`) lays him down (category 2: one of its random children 18–21), sends **0x35(0.1)** (armed: limp in 0.1 s) and plays action 642 `Spawn_Hanging_Booh1` (`ZMB_ACT_STD_Hanging_Booh_1`), whose list 3000 sends **0x3D** at 0.033 s (crossed 3 frames after the enter: the anim's time steps over 0.0333 at its third frame) and **0x3E** at about 3.1 s. The 0x3D cancels the armed 0x35 (`0x7A1FC0` → `0x731560`: every pending effector of the same modifier) and powers bodies 0–6, 8 and 10, leaving the upper arms 7 and 9 keyframed (mode 1), so `+0x282` stays 0 until the 0x3E: until then the push keeps gravity on and the object falls from 64.71 to the floor (63.70 by 0.5 s), the keyframed upper arms (driven onto the animation's pose at the object) pull the spine about 1 m down while the rope holds the head (body 6 at 66.24): the Neck bone stays 1.49–1.55 m above the object (65.19–65.25), a stretched neck under the noose. From the 0x3E every body is in mode 2, `+0x282` is set, and the object follows the hips with gravity off (66.07 at 3.0 s, 65.56 at 5.0 s; Neck 66.14 at 3.0 s, 66.08 at 5.0 s, head 66.23), the noose on the neck. The traced code gives no other way to keep him up in those 3 s: the scripted move's exit only clears the steering's `+0x1B4` (its only setter is the reset's push, `0x10282410`), its `+0x23D` is set only by the player's vault (`0x100FD722`) and that reset, the DYN's apply switches off only when the actor may not think (the zombie's vt+0x130, `0x10095790`: the game's global gates `0x10288E70` / `0x10288DA0`, not its life), those categories descend from 2 (not 3), and action 642's item has no custom flags; the effectors' timers count the frame's dt once a frame (`0x730AE0` → `0x7A1200`). So the stretch is the original's (known-bugs.md #106), in the first 3 s after the load, before the player (who starts this state 23 m away, at (−34.9, −50.6)) can be beside him; the retail check (he always hangs with the cord at his neck) is what both show from 3.1 s. (The supermarket's `Spawn_Mission_Hanged`, which M02's `LD_ZDE_WakeHunged` sequencer makes play 0x100024, `Spawn_Hanging_Booh3`, when the player enters its zone, isn't checked.)

**Hanging props** (the supermarket, `M08_SupermarketEXTtoSupermarketIN`; checks `strip_curtain_walk`, `freezer_carcass_walk`, renders `strip_curtain_swing`, `freezer_carcass_swing`): no AI component, MOTION and a skinned mesh. **The strip curtain** `PFB_GPE_RideauPlastique.obj` (the doorway at x 186.83, y 179.3–181.6): 28 bodies on the bones of its own skeleton, body 0 static (the rail), 27 dynamic in group 12, nine strips of three, each hung by a spherical joint from the one above (the rail's anchors 0.2 m down, then 0.8 m apart), all of its own file. **The carcasses** (`GPE_RottenMeatPork*`, `GPE_RottenMeat_Base*`, ten): two dynamic bodies on their own skeleton's bones (40 kg and 120 or 284 kg, capsules, group 1, joined 1.2 m apart), and a hook, `HangBaseRottenMeat*.obj`, a keyframed never-sleeping box in group 12 whose own file's spherical joint (cones 0.785, twist 3.14) holds the carcass's body 0 0.108 m under it: the joint's owner key names the carcass object (each pair's files name their own pair), so it's made through the world's objects (4.6). The player's and the zombies' repulsive zones (4.8) push both; the bodies' write-back (4.3) poses the skeletons, which their skinned meshes follow. In the checks the walking player wakes the strips at 1.3 s: the bottom segments he goes through swing through the doorway and up (body 23 from 2.73 to 3.75 m high, 1.8 m from its rest at 2.0 s) and back within 0.15 m of rest by 3.3 s, the strips he misses asleep throughout; the carcass he walks into (`GPE_RottenMeat_Base`, reached at 1.6 s) swings its heavy body 0.8 m by 2.2 s, back and 0.4 m the other way by 3.2 s, from its hook, and the others stay within 2 cm (their hooks never sleep, so neither do they). Before, the hooks' joints weren't made (deviations.md T55 (1)): every carcass fell to the floor in its first second, under the scene's static draw of it still hanging, and the curtain's bodies swung under a static draw (T22 (1)).

**Projectiles** (grenade, molotov, flare, spitter: `Projectile_SentFromHand`, `0x1004A1B0`): body 0's velocity and spin set at the throw, collisions between it and the thrower's ragdoll entity off (world vt+0x10); group 18 collides with groups 1–5, 7, 11, 12, 15 and 18 but not 0, so projectiles bounce on the render meshes, not on the LD surfaces.

## 7. The gamecode's calls [V]

Every DLL use of an entity (`physics::Interface` vt+0x2C) or a body, by class; the queries are [physics.md](physics.md) A.3.3.

| Function | Class (slot) | Use |
|---|---|---|
| `0x1001EEA0` / `0x1001F0B0` | `sharedLib::TriggerExec` `Exec_AddLinearImpulse` / `Exec_AddSphereImpulse` | an impulse on a body / on the bodies in a sphere (not the explosions) |
| `0x1003C2E0` | `Effect_BulletImpact` | the bullet's impulse at the hit (not a zombie's body) |
| `0x10044CC0`, `0x10045570`, `0x1004A1B0`, `0x1004A7D0`, `0x1004C520` | the projectiles | the water test, the launch ray's body part, the throw's velocities, the cartridge's ejection |
| `0x100576E0`, `0x1025C0A0` | `Weapon_Entity`, the hit records | a hit body's position (vt+0x84), the head's critical |
| `0x1006E1B0` | a turret item [I] | aims at body 0 (the hips) of an MTN with more than 5 bodies |
| `0x1008CA20` | `BunnyPuppet` | the hat (6) |
| `0x1008D780` | `BunnyPuppet` vt+0xB4 | the rest test (5.3) |
| `0x1008DEB0` | `BunnyPuppet` start | the ragdoll's MTN kept (+0xB1C), command 0xE; the Wii U's head scales |
| `0x10093C00`, `0x100994A0` | `BunnyActor` | the hung zombie's rope (6) |
| `0x100C1680` | `GenericEnemy_Puppet` (unused) | its capsule's size |
| `0x10100F80`, `0x1010F300`, `0x1010F740`, `0x10117310`, `0x1011B2D0` | an item's placement, RTS tests [I] | rays against one body (vt+0x80) |
| `0x10131AD0` / `0x10131FF0` | `GPE_MovableObjects` (unused) | body 0's velocity |
| `0x1013FDC0`, `0x10142930` | `GPE_Destructible` / `_Gen` | its body's centre for its effects (`0x10142930` reads the local centre of mass as a world point [open]) |
| `0x101547F0`, `0x101574C0` | `Door` | the leaf's body collision on, the door zone's off ([../gpe/doors.md](../gpe/doors.md) 8.3) |
| `0x10261440` | behaviour 9 | 0x35 and the paf's impulse: normalize(dir, z flattened when −0.9 < z < 0) × the paf's impulse, **central** (vt+0x30) on the first record's body |
| `0x10262B30`, `0x1026AE00` | the decay, `CharacterVFX` | collisions off; the decay effect oriented by the ragdoll's last contact normal [I] |
| `0x102663C0`, `0x10268630`, `0x102728D0`, `0x10275080` | `CharacterVFX`, `Puppet` | CUT's body off; the snaps (entity vt+0x40) of a teleport and of spawned effects |
| `0x10275F30`, `0x10276080`, `0x10276160`, `0x10276320`, `0x10276F90` | `Puppet` | the ragdoll's state, commands, lying pose, the repulsive zone's switch (5) |
| `0x102806F0` | `Steering` | the object under the hips (5.3) |
| `0x10292110` | `EnemyManager` | RagdollMaxCount (5.4) |

## 8. Proposed names (not applied)

Loader: `0x7C8320 zd_MTN_Load`, `0x7C8270 zd_MTN_LoadCallback`, `0x7C8220 zd_MTN_RequestLoad`, `0x7C8150 zd_MTN_AfterLoading`, `0x6ECC80 zd_MDF_ReadHeader`, `0x73E250 zd_MotionBody_Create`, `0x73F990 zd_MotionBody_Serialize`, `0x73FE40 zd_FloatingZone_Serialize`, `0x740140 zd_RepulsiveZone_Serialize`, `0x73FDF0 zd_DoorZone_Serialize`, `0x7A7090 zd_MotionShape_Create`, `0x7A7BE0 zd_MotionShape_Serialize`, `0x7A7FC0 zd_ShapeSphere_Serialize`, `0x7A7E50 zd_ShapeBox_Serialize`, `0x7A7EB0 zd_ShapeCapsule_Serialize`, `0x7A7F20 zd_ShapeGeo_Serialize`, `0x7A8130 zd_ShapeGeo_SetGeometry`, `0x7A82A0 zd_MotionShape_ApplyGroupDefaults`, `0x7A7A10 zd_ShapeTriMesh_SetTriangleMaterials`, `0x7C3170 zd_MotionConstraint_Create`, `0x7C3F10 zd_MotionConstraint_Serialize`, `0x7A0D70 zd_MotionEffector_Create`, `0x7A1BA0 zd_MotionEffector_Serialize`, `0x7A1D10 zd_EffectorConfig_Serialize`.

Modifier: `0x750110 zd_MTN_Construct`, `0x750B60 zd_MTN_Create`, `0x750BE0 zd_MTN_CreateEntity`, `0x750C90 zd_MTN_CreatePhysics`, `0x7506C0 zd_MTN_Activate`, `0x7506A0 zd_MTN_Deactivate`, `0x750780 zd_MTN_AddToWorld`, `0x751E80 zd_MTN_RemoveFromWorld`, `0x750E90 zd_MTN_DestroyEntity`, `0x751B10 zd_MTN_Duplicate`, `0x752120 zd_MTN_ResolveSkeleton`, `0x7521D0 zd_MTN_PrePhysics`, `0x752260 zd_MTN_PostPhysics`, `0x7524B0 zd_MTN_ApplyContactAnalyze`, `0x752420 zd_MTN_ApplyContactBodies`, `0x752500 zd_MTN_LoadContactSound`, `0x7A0DA0 zd_MTN_EffectorCommand`.

`.mtn` bodies: `0x73C050 zd_MotionBody_Construct`, `0x73E0F0 zd_MotionBody_ApplyProperties`, `0x73EAB0 zd_MotionBody_CreateStatic`, `0x73E5C0 zd_MotionBody_CreateDynamic`, `0x73E630 zd_FloatingZone_Create`, `0x73E8C0 zd_RepulsiveZone_Create`, `0x73E4E0 zd_DoorZone_Create`, `0x742D10 zd_MotionBody_ApplyKeyframed`, `0x741220 zd_MotionBody_PrePhysics`, `0x741D70 zd_MotionBody_WriteBack`, `0x740E40 zd_MotionBody_ResetInBetweenBones`, `0x73F200 zd_MotionBody_GetTarget`, `0x73CEF0 zd_MotionBody_GetAnimLocalTarget`, `0x73F400 zd_MotionBody_GetPhysicsMatrix`, `0x740350 zd_MotionBody_ResetToTarget`, `0x73F4B0 zd_MotionBody_StartPoseBlend`, `0x73F570 zd_MotionBody_StartMotorEvolution`, `0x742030 zd_MotionBody_UpdateEvolution`, `0x741EA0 zd_MotionBody_EndEvolution`, `0x73F160 / 0x740460 zd_MotionBody_Get/SetMotorStrength`, `0x7A7430 zd_ShapeTriMesh_Build`, `0x7A7360 zd_ShapeConvex_Build`, `0x7A0320 zd_MotionShape_SwapRagdollGroup`.

Effectors: `0x7A1FC0 zd_MotionEffector_Trigger`, `0x7A14A0 zd_MotionEffector_Apply`, `0x7A1200 zd_MotionEffector_Update`, `0x7A1520 zd_EffectorConfig_Apply`, `0x7A1630 zd_EffectorConfig_ApplyToBody`, `0x7A22A0 zd_MotionEffector_Reset`, `0x7A2320 zd_EffectorConfig_Reset`.

Entity: `0x72CE40 zd_PhysicsEntity_Create`, `0x72C0C0 zd_PhysicsEntity_Construct`, `0x72CC50 / 0x72E3F0 zd_PhysicsEntity_Add/RemoveFromWorld`, `0x72DCB0 zd_PhysicsEntity_GetBody`, `0x72CD10 zd_PhysicsEntity_ResetBodiesToTargets`, `0x72D030 zd_PhysicsEntity_ExtractBones`, `0x72D060 zd_PhysicsEntity_ExtractBody`, `0x72CD40 zd_PhysicsEntity_EffectorCommand`, `0x72F9A0 zd_PhysicsEntity_UpdateWorldLists`, `0x72F470 zd_PhysicsEntity_AnalyzeContacts`, `0x72FCF0 zd_PhysicsEntity_UpdateContactSounds`, `0x72ED60 zd_PhysicsEntity_PlayContactSound`, `0x730200 zd_PhysicsEntity_UpdateSkeletonExtraction`, `0x647B30 zd_Physics_GetSurfaceAlongRay`.

Body wrapper, joints, world: `0x7237B0 zd_PhysicsBody_Construct`, `0x7250B0 zd_PhysicsBody_CreateStatic`, `0x724F00 zd_PhysicsBody_CreateRigid`, `0x729350 zd_PhysicsBody_SetKeyframed`, `0x729880 / 0x725B60 zd_PhysicsBody_Set/GetMoveMode`, `0x7267B0 zd_PhysicsBody_DriveTo`, `0x729C50 zd_PhysicsBody_Teleport`, `0x7264D0 zd_PhysicsBody_SetMotorTarget`, `0x726080 zd_PhysicsBody_IgnoreOverlapping`, `0x7247C0 zd_PhysicsBody_ScaleShotImpulse`, `0x724660 zd_PhysicsBody_PullPointToCom`, `0x724D90 zd_PhysicsBody_DampingToLib`, `0x728BB0 zd_PhysicsBody_SetCollisionGroup`, `0x79FE10 zd_PhysicsShape_SetGroup`, `0x72AB70 zd_PhysicsJoint_Construct`, `0x72AC60 zd_PhysicsJoint_StrengthToGain`, `0x729810 zd_PhysicsJoint_EnableMotor`, `0x72AD10 / 0x72B030 / 0x72B1E0 / 0x72B2C0 zd_PhysicsJoint_Create{SixDof,Hinge,PointToPoint,Spherical}`, `0x72BAC0 zd_PhysicsMaterial_Create`, `0x7C2DA0 zd_MotionConstraint_AfterLoading`, `0x7C48C0 zd_MotionConstraint_Link`, `0x7C2E20 zd_MotionConstraint_CanCreate`, `0x7C3590 zd_MotionConstraint_CreateJoint`, `0x7307A0 / 0x731410 / 0x731240 zd_PhysicsWorld_Disable/Enable/IsDisabledPair`, `0x72A600 zd_PhysicsWorld_CheckDisabledPair`, `0x731560 zd_PhysicsWorld_RemovePendingEffectorsOf`.

Zones and reports: `0x79D7D0 zd_RepulsiveZone_Update`, `0x79ECB0 zd_DoorZone_Update`, `0x79D140 zd_FloatingZone_Update`, `0x79C6D0 zd_FloatingZone_ApplyBuoyancy`, `0x799C50 / 0x799DB0 zd_PhysicsBody_GatherContacts/Overlaps`, `0x7995B0 / 0x799780 zd_PhysicsBody_BuildContact/OverlapReports`.

Manager and worlds: `0x63FB60 zd_Physics_Construct`, `0x645850 zd_Physics_CreateWorlds`, `0x647E00 zd_Physics_Update`, `0x645620 zd_Physics_GetStepDt`, `0x645820 zd_Physics_GetWorld`, `0x645530 zd_Physics_GetRagdollMaxCount`, `0x6460A0 zd_Physics_InitCollisionRules`, `0x647340 zd_Physics_InitQueryFlags`, `0x6451C0 zd_Physics_GetGroupRules`, `0x647F00 zd_Physics_GetGroupQueryFlags`, `0x7311B0 zd_PhysicsWorld_Create`, `0x7302E0 zd_PhysicsWorld_Construct`, `0x731710 zd_PhysicsWorld_SetGravity`, `0x7317A0 zd_PhysicsWorld_Step`, `0x731070 zd_PhysicsWorld_PreFrame`, `0x731140 zd_PhysicsWorld_PreSubstep`, `0x731EE0 zd_PhysicsWorld_Substep`, `0x730FD0 zd_PhysicsWorld_PostSubstep`, `0x730AE0 zd_PhysicsWorld_PostFrame`; `0x5FEA10 zd_ParseEngineOption`. The library's are [motion_library.md](motion_library.md) 10.

TBL / SHP (not physics: the outfit tables, [visual.md](visual.md#the-first-person-body)): `0x73BB40 zd_SHP_Load`, `0x7A6A80 zd_SHP_SerializeShape`, `0x847030 zd_SHP_SerializeEntry`.

## 9. Open questions

1. Who sets an object's +0x18 flag 0x4000000 (not inserted into its world), and who calls the modifier's vt+0x14 (removal: sectors?).
2. The body flags 0x2 (wrapper flag 4), 0x1000 (library +0x6E bit 6) and the shape flag 0x4 (entry flag 0x10, body +0x6C bit 0, world events 4 / 5); the body wrapper's vt+0xA4, the decay's vt+0xA0(0, 0).
3. `skl+0x65`, which the write-back sets and no SKL reader traced so far reads.
4. ~~The keyframed drive's centre of mass and mode 2's conventions~~: transcribed (4.3).
5. The floating zone's +0x118 (the shot factor in water) is never set by `0x73E630`: it keeps the wrapper constructor's 0.5 (`0x7237B0`), which a shot's impulse in water takes (`0x7247C0`; [../gameplay/water.md](../gameplay/water.md) 2.1). Whether any other code writes it isn't scanned.
6. Whether `GPE_Destructible_Gen` (`0x10142930`) really uses a local centre of mass as a world point (an original bug if so).
7. The library's own open points: [motion_library.md](motion_library.md) 11.

## 10. In the engine, and what it lacks

**Has** (2026-10-01): `motion/mtn/file` reads a `.mtn` in full (1b–1f; `zd_physics --motion-check`: all 18,780 files to their last byte, the counts of 2); `motion/collision_group` the query flags and the groups' rules above. **The engine's layer, package 1** (11): the manager (`motion::Physics`, `zd_Physics`: both worlds with their step modes, gravity (0, 0, −20), dt = min(frame dt, 1/15)) steps in the frame's slot (`tools::PlayerSession::frame`, after the old-transform pass, before the world's event 1); a run-time object's MOTION modifier makes its entity and bodies when it enters the world (AfterLoading `0x7C8150`: each body's library body, shapes, mass, damping, sleep, flags, keyframed switch and enable as `0x73E0F0` applies them) and puts them in world 0 at its object's init (`0x7506C0`: each body snapped to its target, then inserted); the world's entity and body lists (`0x72F9A0`, `0x729E10`) are kept; each frame the pre-frame list's keyframed bodies are placed on their targets (`0x73F200`: the object's matrix or the bone's world matrix, orthonormalised by `0xB6B760`; deviations.md T50: placed, not driven). `zd_physics --motion <file>` lists a file and the bodies made from it, `--motion-level` the level's MOTION components made as entities; `ZOMBI --headless --motion` prints the run-time objects' bodies (a zombie's 11 ragdoll bodies sit on their bones within 2.4e−7 of `skeleton[bone] × object`). **The library, package 2** (`engine/src/engine/physics/mot`, [motion_library.md](motion_library.md)): the step (collide, solve) with the broadphase's pairs in the original's order (the pair test, the serials' sort, the exclusions, the difference with the last update), the narrowphase's records (qsorted by serials as MSVC's `qsort` does, `crt/qsort`) and manifolds, the sphere and capsule against triangle meshes (the mesh data's degenerates dropped, the coplanar patches and their internal-edge filter), the island manager (the statics' and still keyframed bodies' islands, wakes, merges, splits, the sort by row count, sleeping islands), the solver (the bodies' init with gravity and damping, the contact rows of one and two moving bodies with patch friction, 8 iterations, the normal impulses kept), the integration and the sleep test, and the `.gml`'s game materials on the shapes and a mesh's triangles (known-bugs.md #64 reproduced). `zd_physics --motion-drop` drops the zombie ragdoll's hips (a sphere) and right thigh (a capsule), made physical, from 1 m onto the Safe House room's floor. **The joints, package 3** ([motion_library.md](motion_library.md) 5): the library's point-to-point, hinge and spherical joints (their order and swap, the island linking, the rows with the cone, the twist, the limits and the motors), the `.mtn` constraints linked at AfterLoading and their joints made at the insertion (`motion/mtn/mtn_constraint`), the joint wrapper and its motor (`motion/joint`), the move modes and the parent joint's motor; `zd_physics --motion-chain [powered]` drops the zombie's ragdoll whole, limp or held. What isn't mirrored is deviations.md T49–T55. Besides: `motion/world` is a stand-in for the static bodies of "Physics Main World" as a ray sees them (deviations.md T16): the mesh shapes (type 3) of the level's MOTION components (`k3d::Scene::motionObjects`, role 68) in their objects' transforms, the nearest triangle a segment crosses from its front among the shapes whose query flags share a bit with the ray's mask, and the surface `0x645540` and the game material `0x645210` read there (the triangle's layer-0 id in the `.geo`'s per-triangle game materials, `0x645280`; 0 when it has none). `physics::Queries` (the engine's `physics::Interface`) answers a ray's hits and positions from the collision objects (T8) and their surfaces (vt+0xC) and game materials (vt+0x10) from this stand-in (`physics::Queries::motionSurface`, the one reading of them, which the capsule sweeps' collision contacts make too), which is what the footsteps and landings read ([../player.md](../player.md), Footsteps). A run-time object's MOTION component (class `0x44`) is a `motion::Modifier` holding its parsed file (shared between copies of an object), with each body's `m_linkedEntityType` and `m_boneChannel` kept: the capsule sweep and ray stand-ins test the bone-linked bodies (a ragdoll's: the zombies' `Fixed_Part_skeleton.mtn`) at their bones' poses, which is how the cricket bat and the pistol's bullet find a zombie's body parts ([physics.md](physics.md) A.3; [../gameplay/melee.md](../gameplay/melee.md) 4.2; T37). RagdollMaxCount answers 0 and the effector commands do nothing (T38).

**The queries on the library, package 7** (2026-10-08, first step: the rays): a ray (`physics::Interface` vt+0x84, `0x7336A0` → `0x87E790` → `0x87D990`) is the library's ([motion_library.md](motion_library.md) 9; `mot/queries/`): the record (the params' masks and flags, the ignored objects' MOTION entities, maxHits), the candidates (the broadphase's proxies whose query flags answer and whose box meets the ray's, [I] in join order: T52), each body's test (`0x8D41F0`: the ignore list, the early-out on the farthest kept hit, each shape entry's query flags and material, the ray in the shape's frame, the save and restore), the five shapes' casts and any-hit tests (the sphere, the box, the capsule `0x8EE890` decoded, the hull, the mesh's triangles from the front or, with flag 0x80, both faces), the sorted insert (`0x8E0A30`) and the engine's hit (`0x7348A0`: the body wrapper, the surface `0x645540` and game material `0x645210` from the hit's entry and triangle, the object, the body kind as the MTN's rank and the part as the body's index). Checked under the emulator: the shapes' routines (30,000 rays) and the per-body chain (500 bodies), bit for bit. In play the rays now see what the library's see: the props (a footstep on a package reads the package's surface, a bullet's ray meets the plastic crate behind a zombie, the zombies' obstacle avoidance and the lines of sight meet the chairs, cones and buckets: T68), the render meshes over the COBs, the zones whose query flags answer (the landing at the Tower Beach's water edge meets `LD_FakeWater_ExtThames`, query flags 0x40058, by 0x40000: the water landing), and the zombies' bodies at their driven poses (the head without the look-at's turn: a shot aimed at a looking zombie's head can pass it, `pistol_critical_jammer`). Second step, the sweeps (2026-10-08): a sphere sweep (vt+0x8C, `0x645F20`'s unit direction and length → `0x87DCB0`) and a capsule sweep (vt+0x94 → `0x7331B0` → `0x87D810`) are the library's too: the per-body tests (`0x8D47F0`, `0x8D3950`), the dispatch per shape (`0x8C6AF0`, `0x8C6D50`), the conservative advancement against each convex shape and a mesh's nearest triangle (`0x8C5230`, `0x8C5D10`; [motion_library.md](motion_library.md) 9.3), checked under the emulator; the COB and bone-capsule stand-ins and the static mesh stand-in with its surface probe (T16, T25 (3), T37 (1)) are gone. Third step, the consumers: the melee's wall impulses on the hit's body (+8, `zd_CastHit::zd_BodyGet`): the swing's (`0x100675AC`, through the centre as a shot's, waking it) and the push's (`0x100681D3`, at the hit's point); the bullets' (`0x1003C2E0`) already reached the props with the rays. Checks: `pistol_prop_push` (a shot pushes the subway's package 1.4 cm), `bat_prop_knock` (a swing knocks the supermarket's office chair, 26 cm), and `prop_package_push`'s footsteps on the package (its cardboard, Material 36, since the rays).

**The engine's ragdoll, package 4** (4.3–4.7): the pre-frame drive of every move mode (the drive by velocity, the pose blend, mode 2's motor targets, the teleports), the write-back into the skeleton (the bones between the bodies at bind), the effectors and their configurations (commands through physics::Interface: vt+0x2C answers the modifiers' entities), the evolutions (the pose blend, the motor evolution through the constraint's strength), the library's contacts gathered per substep and reported per frame, the effectors' contact triggers, contact analysis and its impact and slide sounds (the Material switch from the surface under the contact), the extraction after an effector and every 2 s, and the level's static MOTION components in ZOMBI's headless mode and window (T51 (1)). `ZOMBI --headless --zcmd` sends a ragdoll commands, `--motion zombie` prints its bodies (move mode, sleep, contacts).

**The gamecode's ragdoll, package 5** (5.3, 5.4, 6): physics::Interface vt+0x10C answers `RagdollMaxCount` (5), the enemy manager's cap; the puppet reads its ragdoll's state every frame (`0x10275F30`: the live count), switches its repulsive zones (`0x10276F90`) and, fully ragdolled, its object follows the hips (`0x102806F0`); the rest test (`0x1008D780`), behaviour 9's central paf impulse (body vt+0x30, a shot's), the scripted dead bodies' `0x35(0.1)` (`0x100ADA60`), the time dead and the enemy manager's cadaver list (the cheap switch, `0x10254CC0`), CUT's body switch, the hung zombie's rope (a point-to-point joint through vt+0x5C); the ABI's new calls (entity vt+0x50 / +0x7C, body vt+0x30, +0xC0 / +0xC8 / +0xD0, +0xD8, +0xDC / +0xE0, +0x134, +0x14C, interface vt+0x5C / +0x70). the headless mode's `--melee` prints each zombie's `ragdoll` line (the commands the gate let through, the flags, the corpse, the counts).

**The repulsive zones** (4.8; package 6's first part, 2026-10-02): the library's overlap records for the pairs with a phantom (`0x88DF90`, `0x88D900`, their tree, the bodies' rings, the sweep; [motion_library.md](motion_library.md) 8.5) and the overlap tests of the sphere and capsule pairs, a body's overlaps (`0x8E5030`), the wrappers' overlap reports (`0x799DB0`, `0x799780`), the repulsive zones' parameters (`0x73E8C0`) and update (`0x79D7D0`, with the impulse at a point `0x724A30` → `0x8EBCA0` and the zombie's capsule refitted to its skeleton). The player's zone (`Puppet_HM_First_Repulsive_zone.mtn`, Strength 1) pushes the dead bodies it walks into and the zombies' (Strength 1.5) push those they walk past; the player's walk is the DYN's, unchanged. The check is `player_corpse_push` (`ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -0.57,6.5,55.5,270 --input 150~.;100~W;60~. --every 10 --motion Casual_Third_Z_M_Fat`): the dead body of `LD_Spawner_Dead_01($DAD)_4`, asleep at (−0.563, 2.328, 55.618) by 2.3 s, is reached by the walking player's zone at frame 213 (3.55 s, the zone's origin at y 3.77) and woken by its first push; its hips are pushed 1.2 m along the walk to (−0.880, 1.166, 55.732) by 5.0 s while the player's rows (feet, speed, view) are identical to main's and to a run with that body's spawner moved away (`--zplace`); the render `corpse_push_mid` shows the body at the player's feet as it's pushed. (The `--motion` filter names the body's outfit, which the picks choose: since the textile sets' picks (2026-10-07) `_4` wears `Casual_Third_Z_M_Fat($38D)`, with the office's and `LD_Spawner_Dead_01($DAD)`'s bodies, where the filter was `Trader_Third_Z_M_Reg_Test` and no longer listed it; asleep at (−0.546, 2.252), the fat body is woken at frame 219 (3.65 s) and its hips pushed 1.25 m to (−0.504, 0.998) by 5.0 s.) **Cases that change**: the subway's roaming zombie starts beside the dead body of `LD_Spawner_Dead_01($DAD)_5` (4.12, 0.23) and now pushes it as it walks toward the player (from 2.25 s in `zombie_fight`: the body's fall and slide sounds, the zombie's footsteps and puffs on the concrete instead of on the body, blood splashes and rays meeting the body where it was pushed), and the omniscient one the bodies along its way (`zombie_door_bash`: sounds only, its path unchanged); the dead bodies so woken raise the enemy manager's count of awake ragdolls, so a later hit can find the cap (5) full and play its animation instead of going limp (`pistol_body` at 3.45 s: 5 awake where there were 4, the knock-down animated and the fifth shot meeting the dead body; the later course of `zombie_fight` and `zombie_finish`); `zombie_dead_body`'s `_4` body follows the player's push; the renders of the roaming zombie over that body (`bat_blood_on_cam`, `zombie_half_head`, `zombie_in_splatter`, `zombie_finish_blow`, `zombie_death_down`, `zombie_death_fall`, `subway_domino`) show it moved; the player's rows are unchanged in every case but `zombie_fight` (from 20 s, after the fight's course changed). **Props, package 6** (2026-10-08): the library's box and hull pairs ([motion_library.md](motion_library.md) 8.4: the convex polytopes' SAT and clipping for box–triangle, box–hull and hull–hull, box–box, sphere–box, box–capsule and the shared GJK, sphere–hull, capsule–hull, the mesh drivers for the box and the hull) and their overlap tests (sphere–box, box–box, MPR `0x91ACF0` for box–capsule and every pair with a hull), all bit for bit against the exe under the emulator; the convex hull built as the exe builds it (quickhull, its polytope, mass properties and support map, 8.1); in ZOMBI's headless mode and window the level's objects with moving MOTION bodies and no gamecode instance taken into the world after the zones (`wor::Objects::loadLevelBodies`: 37 props in the subway), so they rest from the start (asleep within a second), the player's and the zombies' zones push them with their impact and slide sounds (4.7), and their write-back moves the objects the scene draws; the door zones (`0x79ECB0`, 4.8); a shot's impulse on the body it hits (`0x1003C2E0`, which the props don't get yet: the queries, T68). The object pass now reads its rank lists as they grow (`0x601010`, `0x6108D0`), so the spitter's slime ball starts its flight before the physics step and lands (zombie_types.md 5). Checks: `props_rest` (the subway 10 s: every prop asleep by 1 s but two: the cone a dead zombie's ragdoll settles against at 1.2 s, pushed 25 cm and asleep again by 3 s, and the hanged man's chair, which his body's repulsive zone pushes from 0.62 s as it sways above it, 7 cm, asleep by 4 s), `prop_package_push` (the package pushed 1.9 m, `GPE_Phy_CardBoard_Impact_Rd` and `GPE_Phy_Cardboard_Friction_Lp`), `prop_cone_push` (the cone pushed 2.2 m and tipped over; a cone's `.mtn` sounds are the shopping cart's), `prop_drum_push` (the Safe House's detergent drum, 27 cm, with `GPE_PHY_DetergentDrum_Impact_Rd` and `_Friction_LP`), the render `prop_cone_pushed`, `zombie_type_spitter`.

**Lacks**: the library's sphere–sphere, sphere–capsule and capsule–capsule pairs and type 7's (T53), its trees (T52), 6-DOF joints (T55), CCD, actions and callback constraints (T54); the meshes' and type 7's overlap tests (T60) (a deactivated body's exits and the floating zones are in since 2026-10-15, [../gameplay/water.md](../gameplay/water.md) 2); the library's overlap queries (no engine call needs them); the gamecode's ragdoll's leftovers (T59: the decay, the burn death, the specials' parts), hats and pendulums (T38 (2), gore.md package 7), the bodies' teleports (T24, T42 (9)), the doors' and commodes' bodies and zones (T26 (6), T29 (7)).

## 11. Implementation plan

The engine work goes in `engine/src/engine/physics/motion` (the `.mtn` side and the engine's layer, one concept per file: `file`, `modifier`, `entity`, `body`, `joint`, `effector`, `contact_analysis`, `zone_repulsive`, `zone_door`, `zone_floating`, `world`, `manager`) and the library in a module of its own beside it, `engine/src/engine/physics/mot` (our name [I]: the exe calls it only the "Motion" module; its own concepts: `world`, `broadphase`, `narrowphase` with one file per pair routine the data needs, `shape_sphere` / `_box` / `_capsule` / `_hull` / `_mesh`, `rigid_body`, `island_manager`, `solver` and its rows, `joint_hinge`, `joint_spherical`, `joint_p2p`, `query`); the gamecode's side stays in `engine/src/gamecode/rabbids` and reaches it only through `physics::Interface` (`abi/physics.h`). Every package is sized for one agent, ends with its check, and states its temporary differences in [../deviations.md](../deviations.md). The library is built single-threaded in the original's island order, in single precision with the exe's operation order and no fused multiply-adds, like the DYN (determinism, 11.1).

**Order.** 1 → 2 → 3 → 4 → 5 is the zombie's ragdoll (the first payoff, at the traced switch); 6 the props; 7 the queries (retiring T8, T16, T37 (1) and firearms' stand-in); 8 gore's bodies; 9 the doors and commodes. 6 needs 2–4; 7 needs 2; 8 needs 5; 9 needs 3. A package that changes a regression case says which and why.

1. **The data and the world's shell** (engine). The reader completed (constraints, effectors, contact analysis and sounds; a check that all 18,780 files read to their end, as the Python parser does); the manager (`zd_Physics`: both worlds, gravity −20, dt = min(dt, 1/15), mode 0 with 2 / 1 steps, the group rules (3) and query flags tables); entities and body wrappers for the level's MOTION components and the run-time objects' (activation and insertion as 3 says, the object flag 0x4000000 [I] unset); MOTION's step in the frame's slot (after the old-transform pass, before event 1) with only the keyframed bodies following their bones and objects, placed on their targets (a stand-in [I] for the drive by velocity until package 3; nothing dynamic yet: the library comes with 2); `physics::Interface` vt+0x2C answering real entities and bodies (vt+0x24, +0x28, +0x7C, +0x84 from the driven bodies). Check: `zd_physics --motion` (new) lists the subway's bodies by world, group, kind and transform; a zombie's 11 ragdoll bodies on their bones each frame within 1e−5 of `SKL_GlobalGet`; every existing case identical (the stand-ins still answer the queries). [I]s left: 0x4000000; the removal's caller; the keyframed bodies placed rather than driven (until 3). **Done** (2026-10-01): the reader (`zd_physics --motion-check`: 18,780 of 18,780 to their last byte), the manager, the entities and bodies of the run-time objects (the level's in zd_physics only, T51 (1)), the frame's slot, the keyframed bodies placed; `zd_physics --motion` lists `Fixed_Part_skeleton.mtn` and `PFB_GPE_PHY_DetergentDrum.mtn` (regression cases `motion_check`, `motion_files`), `ZOMBI --headless --motion` the subway's zombies' bodies on their bones within 2.4e−7 (`motion_zombie_bones`); every existing case identical. Not done here: vt+0x2C's switch to the real entities (the queries' package, 7).
2. **The library, bodies and contacts** (engine, `mot`). Rigid and static bodies with their shapes (sphere, box, capsule, triangle mesh, hull: mass, inertia, AABB), the broadphase (its pairs in the original's order: the serials, the radix sort, the exclusions), the narrowphase for the pairs the first payoff needs (capsule and sphere against a triangle mesh with the coplanar-patch filter; capsule–capsule, sphere–capsule, sphere–sphere), manifolds with the feature-id warm start, the island manager (the sort with MSVC's `qsort` reproduced, merges and splits), the solver (rows 0 / 1 and patch friction 4 / 5, 8 iterations, Baumgarte 0.1 and −0.01, restitution's cut), integration and sleeping. Check: a new headless case `motion_drop` (`zd_physics --motion-drop`): a capsule of the ragdoll's thigh and a 0.16 m sphere (group 4) dropped from 1 m onto the subway's `DEC_TOPO_Subway_Main` (group 0), positions and velocities every substep (the free fall at −20 m/s² in dt/2 steps, the contact, the rest, asleep after 0.5 s), the numbers in the commit; every existing case identical. [I]s left: the module's sleep callback, the special islands, the inertia's parallel-axis signs until transcribed from the assembly. **Done** (2026-10-01): the step, the broadphase, the narrowphase's records and manifolds, the sphere and the capsule against a triangle mesh with the patch filter, the island manager, the solver's contact rows for one and two moving bodies (types 0, 1, 4, 5, 6, 7), the integration and sleeping, the game materials (4.6 of [motion_library.md](motion_library.md) and its 4.3, 4.4, 8.1, 8.3, 8.4; the inertia's signs transcribed, known-bugs.md #73). The check is `motion_drop` (`zd_physics --wog M01M02_SafeHouseRoomSASS --motion-drop --frames 400`): the ragdoll's hips (a sphere, 9.3651 kg) and right thigh (a capsule, 9.72501 kg) from `Fixed_Part_skeleton.mtn`, made physical (group 4) and dropped side by side from 1 m above the Safe House room's floor (−83.720, −5.064, 57.913), the floor being the level's MOTION meshes (800 components): free fall at −0.166667 m/s per 1/120 s step; the hips touch at frame 17.1 (one point, rebounding at 0.921 m/s from the Baumgarte term, the sphere's offset spinning the body), the thigh at 18.0 (two points, 1.200 m/s); the thigh asleep at frame 43.1 (z 58.003925), the hips at 94.1 (z 58.066776); every existing case identical. Not done here: the convex pairs (T53: no case needs them yet), the trees (T52), CCD, actions, zones' overlaps (T54).
3. **Joints, motors, keyframed bodies** (engine). Spherical (the anchor block, the elliptical cone, the twist rows, the orientation motor) and hinge (the 5-DOF block, the limits, the motor) joints with the 0.4 joint factor; keyframed bodies (zero inverse mass, their set velocities), the move modes, the joint wrapper and its motor gain, the keyframed switch with the group swap 4 ↔ 5 and the 0x800 overlap ignore, point-to-point (the hung zombie). Check: `motion_chain`: the zombie's ragdoll alone (its 11 bodies, all mode 0 from its bind pose 1 m above the subway's floor): its fall, its joints within their limits, at rest and asleep; the same with the hips keyframed and the limbs in mode 2 (motors toward the bind pose): the limbs held. [I]s left: the cone ellipse's and the motor rows' exact algebra until transcribed. **Done** (2026-10-01): the library's joints (point-to-point, hinge, spherical: the constraint base and its order, the descriptions, the island linking with its wakes, merges and splits and the world's events, the rows of types 8–15 and 22 / 23 for one and two moving bodies, the cone's ellipse, the twist rows, the orientation motor, the 0.4 factor; [motion_library.md](motion_library.md) 5; known-bugs.md #75), `__libm_sse2_asinf` and `_atan2` (deviations.md #9), the engine's constraints at run time (`motion/mtn/mtn_constraint`: linked at AfterLoading, made at the insertion) and its joint wrapper (`motion/joint`: the motors' switches, modes, strengths and targets, the gain), the move modes and the parent joint's motor (`0x729880`, `0x725B60`, `0x729810`, `0x7297B0`), with package 1's keyframed switch and its group swap. The check is `motion_chain` (`zd_physics --wog M01M02_SafeHouseRoomSASS --motion-chain --frames 300`): the zombie's ragdoll alone, its 11 bodies and 10 joints from `Fixed_Part_skeleton.mtn`, in a bind pose rebuilt from the joints' frames (tools only, deviations.md T55 (6)), its lowest body 1 m above the Safe House room's floor (−83.720, −5.064, 57.913), all limp: the hips fall from z 59.338203, the lowest bodies reach the floor at frame 16, the widest gap between a joint's anchors 0.019 m (frame 22) and the worst limit overrun 0.150 rad (frame 21) during the impact, all 11 bodies asleep at frame 118 (hips z 58.117722) with the gaps at most 0.0022 m and the overruns 0.038 rad (the right hip's cone; the hinges within 0.008). `motion_chain_powered` (`--motion-chain powered --frames 150`): the hips keyframed (mode 1), the limbs in mode 2 with their motors' targets the bind pose's relative rotations: the hips held at z 59.342369, the limbs in their bind pose (swings at most 0.0135 rad, hinge angles 0.0005), the gaps at most 0.0045 m and the overruns 1.2e−4 rad, nothing asleep (each motor's setup wakes its A). `motion_zombie_bones` changes: the zombies' keyframed bodies now have their joints, so they aren't still keyframed bodies (`0x8E5190`) and their islands are solved and integrated each substep, the transform rebuilt from the centre of mass (`0x8EC3F0`): 5 of its 330 rows move, the largest distance from the bone 4.8e−7 → 3.8e−6 m (deviations.md T50). Every other case identical. Not done here: the drive by velocity and the motors' targets from the animation (`0x7267B0`, `0x7264D0`: package 4's pre-frame drive, T50), the overlap ignore when leaving keyframed (`0x726080`: it needs the queries, T51 (9)), 6-DOF and the owner keys' lookup (T55).
4. **The engine's ragdoll** (engine). The pre-frame drive (DriveTo, the motor targets from AnimLocal), the write-back into the skeleton (the in-between bones at bind, the root's local), effectors (the trigger, the timer, the contact trigger, the configurations, the cancel), the evolutions, the extraction and its period, contact reports and analysis, the contact sounds through the sound kits (the switch's surface ray), `physics::Interface` vt+0x10C answering `RagdollMaxCount` (5, the option parser's default) and vt+0x48 running commands. Check: `ZOMBI --headless --zombie Roaming_00` with a scripted command sequence on the subway zombie (a tools-only `--zcmd 0x32,0;0x33,1.0`): the bodies' modes, groups, positions and the bones written each frame; the body lies on the floor (body 0's height, body 5's matrix); the impact sound `Zmb_Bsc_Sfx_Body_Land-Fall` on the Material switch (`--sound`). The gamecode's paths still read 0 from the cap until 5. [I]s left: the drive's centre-of-mass and rcpps details. **Done** (2026-10-01): the drive (`0x741220`, `0x7267B0`, `0x7264D0`; the arithmetic of the drive, the slerp `0xBB8FF0` (now exact in its general branch too), the angle `0xB67030` and the inlined rigid inverse checked against the exe's own instructions run on random inputs: bit for bit), the write-back, the effectors, the evolutions, the contacts, their analysis and sounds, the extraction; physics::Interface vt+0x2C answers the modifiers' entities; vt+0x10C still answers 0 (T38 (1)), the option's 5 kept for package 5. The check is `motion_ragdoll_zcmd` (`ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5.5,55.5,-90 --input 300~. --every 10 --zombie Roaming_00 --zcmd 1:0x32,0;1:0x33,1.0 --motion zombie --sound`): at 1 s the subway zombie's limbs go powered (bodies 1–10 mode 2, group 4) while its hips stay keyframed on the walk; 0x33's timer fires at 2.0 s (the hips to mode 0, the motors 0.1 falling to 0 in 0.2 s); the body falls on the stairs, its impact `Zmb_Gen_Sfx_BodyFall_Gen_Rnd.set` (the `Body_Land-Fall` switch on Material 4) and the slide loop at 2.233 s, asleep at 4.17 s with the hips at z 55.693 (the bones within 1e−5 of their bodies). The keyframed bodies now follow their bones by velocity: `motion_zombie_bones` shows the drive's integration (half its rows within 4e−6 of the bone, 90% within 5.3e−5, at most 5.8e−4 for a leg turning fast). Cases that change: `motion_zombie_bones`, `melee_zombie` (a splash 1e−4 off: the hit body's position is the driven body's), `zombie_finish` and `zombie_finish_lying` (behaviour 9's and the corpses' 0x35, which bypass the cap, now make the dead zombie limp: its fall and contact sounds). [I]s left: T57.
5. **The zombie's ragdoll in the gamecode** (gamecode; retires T38 (1)). The enemy manager's cap from vt+0x10C at its reset, the gate, the commands from the hit's enter, the burn death, behaviour 9 (its paf impulse, central), the corpses' 0x35 in the cadaver loop, list 3000's signals, the puppet's ragdoll state (`0x10275F30`) and the live count, the rest test (`0x1008D780`), the steering's follow under the hips (`0x102806F0`), the repulsive zone's switch (`0x10276F90`), the lying pose from body 5's real matrix, the get-up's 0x34. Check: `zombie_kill`, `zombie_death_fall`, `zombie_death_down`, `zombie_combo`, `zombie_finish_lying` (their numbers change: the commit gives them): the death's 0x32 then 0x33 at 0.9 × its length or the first contact, the body limp and asleep on the subway's floor, the object under the hips; a knock-down's get-up blending from the lying pose; a render `zombie_ragdoll` of the lying body; the cap: six zombies knocked down at once (`--zpaf` on six), the sixth plays its animation (behaviour 8). [I]s left: none new (the cap's wrap is the original's). **Done** (2026-10-01): the cap (vt+0x10C: the manager's `RagdollMaxCount`), the puppet's state and the live count (`0x10275F30`), the repulsive zones' switch (`0x10276F90`), the steering's follow (`0x102806F0`, `0x10282190`, `0x10276160`), the rest test (`0x1008D780`; the Puppet's `0x1005E9D0`), behaviour 9's central paf impulse (body vt+0x30, `0x7249B0` with the shot's scaling `0x7247C0`; its `+0x283` no longer cleared), the start's 0xE, the scripted dead bodies' 0x35(0.1) and `+0xE8A` (`0x100ADA60`), the time dead (`+0x2F4`, vt+0x184 / +0x188 / +0x18C) and the enemy manager's dead and cadaver lists (`0x10292D70`: the sort `0x10291710`, the cheap switch `0x10254CC0` / `0x10095FD0` and test `0x10254F20`), CUT's body switch (the `.mtn` flag 0x40's write-back `0x72A2A0`), the hung zombie's rope (`0x100994A0`, through vt+0x5C → `0x72B1E0`); the lying pose's and the follow's thresholds are the DLL's 0.707 (`0x3F34FDF4`; the code had √½). The burn death isn't (T59 (7)): no fire weapon. **In the subway** the 17 dead bodies and the hung man are laid limp at their spawn (0.27–1.13 s, 0x35(0.1), the cap bypassed): 18 ragdolls awake at 1.25 s, 7 at 3.0 s, 4 at 3.2 s, 2 at 5.2 s: the hung man, swinging on his rope (`GPE_cable_pendu.obj`, his head 1.22 m under it) until 7.8 s, and one dead body (`LD_Spawner_Dead_01($DAD)_20`, at (−3.9, 47.5, 51.3), its head 0.3 m above its hips) whose bodies creep by millimetres a second and stay awake through 15 s. So `zombie_kill`'s headshot at 3.0 s finds 7 awake: the hit's and the death animation's 0x32 / 0x33 are refused and the death plays its animation, as before; `zombie_death_fall` (2.4 s) likewise. **The checks**: `zombie_ragdoll_kill` (the same headshot at 9.0 s, 2 awake): 0x32(0) and 0x33(3.21) at 9.017 s; the hips keyframed on the death animation, 0x33 fires on the first contact at 9.43 s (every body limp or powered: fully ragdolled), the object follows the hips 1.71 m back to (4.108, 6.914) with its sight turned by body 5 (0.493, 0.870), the hips asleep at 10.65 s (the ragdoll idle; the live count 1: that dead body), the death's time running from the death (the hips' rest isn't needed: not a dead stance) and the corpse a cadaver at 15.05 s (6.02 s), the only one, full; the renders `zombie_ragdoll_mid` (9.33 s: falling back headless) and `zombie_ragdoll_rest` (11.0 s: lying limp). `zombie_ragdoll_getup` (four 65 hits from 9.0 s): the knock-down at 10.667 s, 0x32 and 0x33(1.5), which fires at once (the crawler's thigh on the floor), at rest at 11.68 s; the get-up (behaviour 0x31, the lying pose front: `LYING_FRONT_TO_STANDUP` 421) sends 0x34 at 12.52 s: keyframed again, blending to the animation; upright at 15.28 s and chasing. Three kills from 9.0 s, 1.5 s apart (by hand): the third cadaver, the farthest, goes cheap at 18.05 s. **Cases that change**: every case with the subway's spawners (the Safe House's `SafeHouse_Common`, so the room's too): the dead bodies lie where their ragdolls settle (0.08 m lower, `zombie_spawn`, `zombie_dead_body`, `melee_zombie`, `physics_rays`' hits on one, `motion_zombie_bones`), their impact and slide sounds (`--sound`: every such case; SLib's random picks then shift the other sounds' levels and the breath's waves, `player_breath`), and, with their list 1007 ignored while fully ragdolled, the gamecode generator's draws shift (walk styles, lying children: `pistol_body`, `pistol_critical`, `pistol_headshots`, `zombie_domino`, `zombie_fight`, `zombie_cut_shin`); CUT's recorded hook is gone; the zombie's own ragdoll where the cap allows it: `zombie_combo` (the knock-down at 4.67 s, 4 awake, and its get-up's 0x34 at 6.52 s), `zombie_fight` (the death at 7.35 s), `melee_zombie` (the kill at 5.5 s), `zombie_finish` (behaviour 9's 0x35 at 10.83 s), `zombie_finish_lying` (the knock-down at 4.82 s), `zombie_wound_rows` (the fifth hit on the getting-up crawler is behaviour 9, no longer 8; render `zombie_wounds`: the zombie getting up again instead of standing); `--melee`'s `ragdoll` lines; renders with the dead bodies or the zombie in view. [I]s left: T59.
6. **Props** (engine). Box and hull contacts (box–mesh, hull–mesh by SAT and clipping, box–box, hull–hull), the repulsive zones (the player's and the zombies', with the skeleton-following capsule), the door zones, the props' contact sounds (impact and slide `.set`s with parameter 0x7D), the impulses the gamecode gives (body vt+0x30 / +0x34 / +0x3C with the shot flags: the bat's wall hit, the push, bullets once firearms' package 3 is in, the scripts' execs). Check: `prop_push`: the player walking into the Safe House's detergent drum and cart (their positions per frame, their sounds); `prop_shove`: the push into a subway package; renders of the cart pushed. [I]s left: the k-d tree's split heuristic (its pair order is by serials, so only speed depends on it); the floating zones' shot factor (+0x118, never set: 9); the shape flag 0x4's library bit. **Partly done** (2026-10-02, ahead of the rest for the user's report that the player wasn't pushing what he walks into): the repulsive zones, the library's overlap records and the sphere and capsule pairs' overlap tests, the impulse at a point (10, `player_corpse_push`). **Done** (2026-10-08, 10): the box and hull contacts, the hull's construction, the level's dynamic props in the tools (T51 (1)), the box and hull pairs' overlap tests (MPR `0x91ACF0`, T60), the door zones, the props' sounds and the bullets' impulse on the body hit; the checks `props_rest`, `prop_package_push`, `prop_cone_push`, `prop_drum_push` and the render `prop_cone_pushed`. Not reached: the bullets' and the bat's impulses on a prop, since the engine's queries don't see the props' bodies (T68: the library's queries, package 7).
7. **Queries on the library** (engine; retires T8, T16, T37 (1), and firearms' package-1 stand-in). Rays (front faces, sorted inserts, ties before), sphere and capsule sweeps (conservative advancement with the 1 mm skin, no hit from a start inside, a mesh's nearest triangle), overlaps (discovery order), maxHits 0 as "any hit", the filter (any / all masks, the materials'), the ignore list by entity, the hit record (+0x34 the distance), the asynchronous context 1. Check: every case that casts (footsteps, landings, the ground snap, the lines of sight, the torch, the interactions, the bat, the bullets) compared with the stand-ins' numbers: the differences explained in the commit (the render meshes now hit instead of the COBs for default masks, T8's prediction). **Partly done** (2026-10-08): the rays (T8 retired; the capsule ray `0x8EE890` decoded; 10 and [motion_library.md](motion_library.md) 9.2–9.4), the sphere and capsule sweeps (T16, T25 (3), T37 (1) retired), the consumers (the melee's wall impulses; the cases `pistol_prop_push`, `bat_prop_knock`, `prop_package_push`'s footsteps); left: the overlaps (no engine or gamecode caller yet: the explosions' `0x100407A0` and the scripts' sphere impulse aren't mirrored).
8. **Gore's bodies** (gamecode; gore.md package 7; T38 (2), T42 (9)). The hat's ejection (`0x1008CA20`: the impulse, the pair off), the pendulums' and stumps' snap (entity vt+0x40), CUT's body off, the explosions' impulses. Check: a headshot's hat flying and landing; a cut shin's pendulum swinging (`--gore` rows).
9. **Doors and commodes** (engine and gamecode; T26 (6), T29 (7), T24's placement). The doors' keyframed bodies and door zones following the leaf, the body switch of `0x101547F0`, the commode's shelf's bodies, placements moving MOTION bodies (entity vt+0x40). Check: the doors' cases with a prop in a door's swing.

### 11.1 Determinism and the regression cases

- **Inside our engine** a physics case must come out identical run to run: single-threaded, the islands in the island manager's order (its `qsort` reproduced, ties included), no fused multiply-adds, our own fixed implementations of `powf`, `sinf`, `cosf` and of the `rcpps` / `rsqrtps` refinements (the original's results with those differ between CPU vendors, so bit equality with a PC is out of reach; [motion_library.md](motion_library.md) 7). the headless mode's fixed 1/60 dt makes each frame two steps of 1/120.
- **Random draws**: MOTION draws only from the exe's random table (`DAT_00DB9360`, cursor `DAT_00DBB360`) for an effector's random deadline and from its own LCG for the spawn effector 14, neither of which the zombie's file uses; so the ragdoll moves no gamecode draw. The gamecode's draws (behaviour 9, the reactions) are unchanged.
- **Cases that will change**: every zombie death and knock-down (`zombie_kill`, `zombie_death_fall`, `zombie_death_down`, `zombie_combo`, `zombie_fight`, `zombie_finish`, `zombie_finish_lying`, `zombie_finish_blow`, `melee_zombie`, `subway_domino`), the props' (the subway's packages and cones fall to their rest at load: their first frames), and with package 7 every ray case. Each package's commit lists the changed rows with their numbers.
- **Sleep and the cap**: a case that knocks down more than five zombies depends on which ragdolls are asleep at each hit; keep such cases short and explicit.

## 12. To check in retail

1. A zombie killed by the bat: does it play its death animation for most of its length and then go limp (about 90 % in), or collapse at once when its back or head hits a wall or the floor first? **Seen in retail** (2026-10-01): it plays most of its death animation and goes limp only as it's about to fall back, as the traced 0x33 timer gives (0.9 × the animation, or the first contact of a thigh, the spine, the head or an upper arm).
2. A knocked-down zombie (the fourth quick bat hit): does it lie limp where it fell, and get up with its body blending from the pose it lies in over about 2 s?
3. Hits on a zombie that lies on the ground: does each hit jolt the body (behaviour 9's impulse) and the body settle again?
4. With six or more zombies knocked down at once: do the later ones fall with their animation only (no ragdoll)?
5. Dead bodies: still while you look, limp after some seconds; do they slide down slopes and stairs?
6. Do dead zombies' limbs pass through each other (the ragdoll's bodies don't collide with each other, nor with another ragdoll's)? Do bodies sink into small render detail (debris, furniture without its own collision) and rest on the coarser collision floor?
7. Props: the Safe House's detergent drum and cart pushed by walking into them, with impact and scrape sounds; the subway's packages and cones fall over when bumped. **Seen in retail** (2026-10-01): drums, carts and cones are pushed when the player walks into them, which the player's repulsive zone (2, Player) accounts for. The zone is implemented (4.8, 10) and pushes dead bodies and, since package 6, the props (`prop_cone_push`, `prop_drum_push`); to compare with retail: how far a walk pushes the drum and whether a cone tips over.
8. A hat knocked off by a headshot: does it bounce and come to rest on the floor?
9. A cut limb's dangling flesh swings with the zombie's motion.
10. The subway's dead bodies at the level's start (their spawners' `m_Ragdoll`): do they settle limp where they lie, and does the hung man hang by his neck from the cable and swing? Killed in the first seconds after the start (while those ragdolls are still awake), does the first roaming zombie play its death animation without going limp (5.4)?
11. Walk straight into the middle of a lying dead body at walking speed and keep walking (the Safe House subway's dead body just ahead of the hub's stairs, `LD_Spawner_Dead_01($DAD)_4` at (−0.57, 2.35)): is the body shoved ahead of the player for about 3 m, sliding at a bit under the walk's speed until the player has walked past its hips (4.8: the traced push), or does it barely move while the player passes over it? Stopping just past it, does it move about 1 m?
12. The Palace's scaffold sleeper (M06, the walkway 12 m up over the fire room; `SPW_Zombie_Echaffaud_Sleeper`, lying across the walkway's edge with its left arm out over the drop): reaching that room, is it lying on the walkway, or on the fire room's floor below (5.3: the engine's lands there 5 s after its spawn)? If it's on the walkway, does it twitch or jump when it spawns?
