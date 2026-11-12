# Particles: .par, .pam

```
.obj ── component role 10 ──► .par (PAR v53)            particle system: 1–16 emitter elements
                               └─► per element: .pam (PAM_, inner v19)  emitter parameters
                                    ├─► .mat            sprite materials (SplashRabbids, a few others)
                                    ├─► .crv            emitter and phase curves
                                    └─► .geo            mesh particles / emission meshes (rare)
```

Particles are simulated on the CPU, once per frame per emitter, into a pool of 0x130-byte particles (at most 1,000, 255 for mesh particles). The CPU builds one quad per particle and draws them with the sprite's material, a SplashRabbids layer almost always ([material.md](material.md#splashrabbids-class-data-version-18-shipped)), in the transparency list, or in the G-buffer for blend mode 0.

Parsers: `engine/src/engine/graphics/vfx/par.cpp` and `pam.cpp`. Every shipped file reads exactly to its end: 763 `.par` (2,147 elements) and 1,142 `.pam` (`zd_dump --check-vfx`).

Roles 18 and 22 on VFX objects aren't components: they're the editor links `mh_Prefab_Grp` / `mh_Prefab_OriginalObj`. Role 4 is a prefab group ([world.md](world.md)); role 69 an `.ai` gamecode instance; role 86 a `.ssg` shape sprite generator (the rain's surface splashes: [gpu_sprite.md](gpu_sprite.md)). Weapon trails (`.trl`) belong to animations.

## Which systems start on their own

A system starts when its world loads, and each element whose flags have `0x4` emits at once. Gamecode starts, stops and tunes the others (`PAR_SubFX_*` script functions, object activation), and it duplicates the one-shots of the `_kit_VFX*` library worlds (impacts, blood, explosions): effect objects whose AI, `rabbids::SFX_ParticuleAutoDestroy`, destroys them once their systems are dead ([../gameplay/gore.md](../gameplay/gore.md) 2.3). In the map `_VFX` worlds, 452 of the 480 particle objects are self-starting endless loops and 20 are driven by an `.ai` component.

The engine draws a system when its object has no `.ai` component and some element has flag `0x4`, and only runs those elements. Elements whose emitter has `PARFlags 0x8` never emit on their own: they spawn from their parents' transfers (below).

## .par (tag `PAR`, resource version 53)

Load callback `0x7EA4D0` (class-10 vtable `0xCA44C0`, slot `+0xBC`). It branches on the resource version: below 42 a legacy layout, 42–50 one element with its emitter stored inline (whose labels give the field names), 51 and up the layout below.

| Field | Notes |
|---|---|
| 18-byte modifier header (`0x6ECC80`) | `0xC0DEC0DE`, u16 version, u32 flags, u16 type (10), u16 ID, u32 reference slot |
| u32 sub-system count | at most 128 |
| per sub-system: u32 exists, then the element (`0x7EA170`) | |
| element: u32 version (6), u32 flags (`+0x550`) | below |
| [v > 1] u8 `mu8_ID` | |
| [v ≠ 0] 0x90-byte transform | `mo_PARticuleElem.getLocalMatrix()`, the same block as an object's; local to the object, in metres |
| [v > 3] f32 `mf32_FreqFactor` | emission rate multiplier |
| [v > 5] 6 × f32 | FreqFactorInit, EmitterLifeTimeFactor, DelayBeforeGenerationFactor, IntervalBetweenTwoPhasisFactor, RandomSeedFactor, AutoStopLoopFactor |
| u32 unused reference, u32 `.pam` key | |
| [res ≥ 52] u8 `u8_ZList`, u32 `u32_DrawMask` | its item's visual instance's z list (`+0x92`) and draw mask (vt+`0x18`; before, `0x014E4231`, `0x4DC540`): 753 of 763 systems have `0x014E4231`, whose bit `0x1000000` marks their G-buffer draws for the texture projectors ([../gameplay/gore.md](../gameplay/gore.md) 6.3) |
| [res ≥ 53] u32 global colour, f32 global size | `+0x1B0`, `+0x1AC`; their use isn't traced (1 file has a colour, 22 a size ≠ 1) |

**Element flags** (the generator's `+0x524`): `0x1` visible, `0x2` updated, `0x4` emitting (the spawn driver `0x4DF4A0` spawns only with it), `0x8` stop requested, `0x100` follows the object matrix, `0x200` particles kept in emitter space. Shipped: `0x107` ×2,028, `0x103` ×78, `0x307` ×16, `0x10F` ×14.

## .pam (tag `PAM_`, inner version 19)

Load `FUN_00545BD0` (allocated by `0x548330`, defaults `0x4DE3C0`); the phase curves are baked after loading (`0x545AD0`). Read order, with the members:

| Field | Member | Notes |
|---|---|---|
| u32 version, u32 `mu32_PARFlags` | `+0x274` | below |
| bounding box: 3 × vec3 + 4 bytes | `+0x24`, `+0x30`, `+0x18` | |
| u32 | | legacy burst count (below v12) |
| f32 `mf32_NbPerSecInit`, f32 `mf32_SimTimeInit`, u32 `mu32_GenOnceValue`, f32 `mf32_EmitterLifeTime` | `+0x1C8`, `+0x270`, `+0x1D8`, `+0x1C4` | rate, prewarm time, —, emitter life (0 = endless) |
| [v ≥ 12] u8 emission mode, u16 burst count, u16 per burst, f32 interval (≥ 1e-9), f32 | `+0x1BC`, `+0x1D2`, `+0x1D0`, `+0x1D4`, `+0x1DC` | mode 0 bursts, 1 continuous |
| [v > 2] f32 delay | `+0x114` | × the element's delay factor |
| [v > 3] f32 UV animation rate | `+0x2B4` | frames per second / 60 for UV mode 1 (30, 60, 40…) |
| f32 SpeedMin, SpeedMax, SpeedAngle1, SpeedAngle2 | `+0x11C`..`+0x128` | m/s; cone half-angles (radians) |
| f32 AngleMin, AngleMax, [v ≥ 4] 4 × f32, f32 AngleInitMin, AngleInitMax | `+0x12C`, `+0x130`, `+0x134`.., `+0x144`, `+0x148` | angular speed (rad/s), start angle |
| [v > 8] 6 × f32 | `+0x230`..`+0x244` | speed type 0xE: axial, radial, tangential speed (mean, spread) |
| [v > 8] vec3 `mt_AxialAcc`, `mt_DeltaAxialAcc`; 4 × f32; 2 × f32 | `+0x248`, `+0x254`, `+0x260`.. | 0xE: acceleration; radial acceleration and gravity (mean, spread) |
| f32 RadiusMin | | inner radius, or the box's inner scale |
| vec3 AccMin, AccMax; f32 MulSizeX, MulSizeY | `+0x14C`, `+0x158`, `+0x1E0`, `+0x1E4` | |
| u8 shape, u8 speed type, u8 orientation | `+0x45`, `+0x58`, `+0x60` | below |
| [v > 16] u32 curve | `+0x50` | spawn-position scale over emitter time |
| [v ≥ 5] u8 render type, u32, [v > 18] u32 | `+0x5C` | 0 quads (1,131), 2 meshes (11) |
| [v ≥ 2] u8; f32 RotateOffset; vec3 LocalPivot; f32 OBJTFactor | `+0x164`, `+0x1F0`, `+0x1F4`, `+0x290` | quad pivot in half-sizes; velocity inheritance |
| [v > 5] LOD min, max, percent; MetaDef, level, persp; trail block | | trails are for animation ribbons |
| u32 emission mesh, u32 type; u32 **material** (`.mat`) | `+0x1E8`, `+0x1EC`, `+0x00` | |
| [v ≥ 18] u8 n, n × u32 meshes | `+0x40` | mesh particles |
| 12 × u32 emitter curves | `+0x218, +0x21C, +0x220, +0x200, +0x204, +0x214, +0x20C, +0x210, +0x208, +0x224, +0x228, +0x22C` | spawn direction x, y, z; rate over time; speed boost; acceleration at spawn; cone; angular speed; rate vs speed; size X, Y; alpha |
| 4 × u32 TransfertMode, u32 InTransfert, 4 × u32 TransfertMdfID, u32 (four u8 target IDs); [v > 13] u32 receiver capacity, 4 × u32 rate curves, 4 × f32 rates, u32 (four u8 random flags); [v > 14] u32 (four u8 records per event) | `+0x70`, `+0x68`, `+0x80`, `+0x90`; `+0x6C`, `+0x94`, `+0xA4`, `+0xB4`; `+0xB8` | sub-emitters (transfers) |
| shape data | `+0xC4`.. | point: vec3; box: min, max, centre + 4; disc/sphere: radius, centre + 4; cylinder: radius, height, centre + 4 |
| 8 × {u32 type, 16 × f32} | `+0x304`, `+0x2C4` | constraints |
| [v > 9] 4 × u32 (no reader), u8 contact mode, vec3 ContactLimitSpeed, f32 angular limit, vec3 SpeedFrictionOnContact, f32 angular friction, f32 deflection; [v > 6] texture + 3 × u32; [v > 7] 14 bytes | `+0x280`, `+0x10C`, `+0x118`, `+0x110`; `+0x64`, `+0x198`, `+0x1A4`, `+0x1A8`, `+0x1B4`, `+0x1B8` | contact response |
| u32 phase count, phases | `+0x278`, `+0x27C` | 1 in every file |
| [v > 15] u8 n, n × {vec3 offset, f32 angle, f32 size × x, y, u32 flags (1 mirror U, 2 mirror V)} when n ≥ 2 | `+0x2BE`, `+0x2C0` | multi-point quads |

**Shape** (`FUN_00548600`, file value → shape and mode): 0 point; 1–3 box plane through the centre (x, y, z fixed), 4 box volume; 5–7 disc in the YZ, XZ, XY plane (radius between RadiusMin and the radius); 8 sphere; 9 cylinder (height centred); 10 mesh points; 11 upper hemisphere. `PARFlags 0x10000` emits on the surface or edge. Shipped: 7 ×343, 0 ×290, 8 ×184, 3 ×108.

**Speed types**: 0–5 along the emitter's X, Y, Z, −X, −Y, −Z within a cone (`FUN_004E6DC0` picks the two axes across it); 6 random direction; 7 / 0xD away from / towards the emitter centre; 8 mesh normals; 9–0xC inherited from a parent; 0xE "physical": `v = Z·axial + cross(Z, dir)·tangential + dir·radial` with `dir` from the centre, acceleration `AxialAcc ± Delta + dir·radial`, gravity `v.z −= g·dt` after each move; 0xF towards the camera. Shipped: 0xE ×353, Z ×330, radial ×122, Y ×114, X ×104.

**PARFlags**: `0x4` square (size Y = X); `0x8` spawns only from a transfer; `0x10` a contact transfer kills the sender; `0x20` sends transfers; `0x80` / `0x100` a transferred particle takes its parent's angular speed / acceleration; `0x200` / `0x400` / `0x800` mesh particles tumble about x / y / z; `0x4000` a transferred particle spawns around its parent's position; `0x100000` contact friction; `0x400000` no multi-point quads; `0x40` / `0x1000` move with / follow the emitter; `0x2000` sort back to front (1 file); `0x8000` angular speed sign by facing; `0x10000` surface emission; `0x20000` swap UVs when mirrored; `0x40000` inherit the emitter's velocity; `0x800000` random colours; bits 24–31 constraint slots 0–7.

### Phase (0x130 bytes)

`u16 SubMaterial` (index into the `.mat`), `u16 Flags` (0x40: time over TimeMax; bits 8–15 disable constraint slots), `f32 TimeMin, TimeMax`, 8 × (u32 ColorMin, ColorMax) — an 8-entry colour palette, bytes R, G, B, A —, the colour and alpha curves, sizes (min X, Y, max X, Y, [v ≥ 4] min Z, max Z), the other curve slots, [v < 14] 16 bytes, 10 × u16: UVMode (0 whole texture, 1 tile range over life, 2 random tile), DivX, DivY, FirstX, FirstY, LastX, LastY, UVFlags (1/2 random U/V mirror, 4/8 always), SpeedRotateAxis, SpeedUpRotateAxis.

**Curve slots** (over the normalised age): 0–2 progress toward the next phase; **3 colour** and **4 alpha**: an index 0..7 into the palette, lerped between entries; **5–7 size** multipliers; 8 speed multiplier; 9–11 velocity rotation; 12 acceleration multiplier; 13–15 acceleration rotation; 16, 17 angular speed × and +; 18–20 position offsets added every update; 21 lifetime distribution. They are baked to 8 samples (`0x4E4A40`: `{loop, 7, −minx/range, 1/range, s0..s7, s7}`) and read piecewise-linearly; emitter curves use the exact evaluator (`0xB61450`).

## .crv (tag `CRV_`)

See `k3d::Curve` (`engine/src/engine/graphics/k3d/curve.cpp`): `u32 version, f32 minx, miny, maxx, maxy, u32 count (÷5 below v5), [v ≥ 3] u32 type (1 loop, 2 colours, 8 no clamp), [v ≠ 0] 8 bytes, count × {f32 x, y, p0, p1, u32 segment type}`. The rate curve loops over its own x range (`fmod(age, maxx)`).

## Runtime

Per frame (`0x538480`): prewarm up to `SimTimeInit` in steps of at most 1/30 s, the spawn driver, then the update.

Each sub-system (element) steps in element order, so a record sent to a later element spawns in the same step, to an earlier one in the next.

**Emission** (`0x4DF860`). The emitter ages from its first spawn call; nothing spawns before `delay × factor`. Continuous: `rate = NbPerSec × FreqFactor` (× the rate curve), accumulated with the remainder kept, until the emitter's life (× factor) runs out; bursts: `perBurst` particles every `interval` (the first at once) until `perBurst × count` have been emitted (count 0: forever). Either way at most `capacity − live` (`0x490580`: `round(rate × TimeMax + 0.5) + 1`, or `perBurst × min(count, TimeMax / interval + 1)`; for a receiver (`0x8` with InTransfert ≠ 0) the u32 at `+0x6C`; at most 1,000, 255 for mesh particles). Emission over, the emitter dies with its last particle.

**Spawn** (`0x4E12A0`): lifetime random between TimeMin and TimeMax, the palette (random lerps with `0x800000`), the start colour (palette 0, alpha × the alpha curve), size (× the size curves), UV rect, position on the shape × the position curve, into the world by the emitter matrix (object × element), velocity by speed type (the direction curves, the cone curve), start angle and angular speed, acceleration (× the spawn curve).

**The emitter's state** (the generator's `+0xA0`, which `PAR_AreAllSubFXDead` reads as the sub-system's `+0xC8`): 0 idle, 1 emitting (set by every spawn), 4 its emission over (the bursts all out, or the continuous emitter's life), 5 dead. The spawn driver (`0x4DF4A0`) of an element flagged `0x4` calls the spawn (`0x4E12A0`), which with a state of 4 or more spawns nothing and makes it 5 once it has no particle left, before the step's update; an element without `0x4` waits, unless it's asked to stop (flag 8: its state at least 4, then 5 with no particle left). So an emitter is dead at the first step that finds it empty, one step after its last particle went.

**Update** (`0x4E6FD0`): a particle lives while its remaining time ≥ dt. Motion: `vel += acc × slot12 × dt; pos += vel × slot8 × dt` (or the physical mode); the offset slots; `angle += w × curve × slot16 (+ slot17) × dt`; appearance: palette colour and alpha by slots 3 and 4, size = start × slots 5–7; UV mode 1: `frame = round(frames × t)` from (FirstX, FirstY); constraints (`0x4E0500`, slot *i* on with PARFlags bit 24+*i* unless the phase flag bit 8+*i* is set, in slot order): planes 1–6 (push out by the size radius × the generator scale, reflect the speed with restitution p1, then the contact handler; the floor (5) and ceiling (6) are relative to the **object's** height when p2's bit 0 is set), 7 drag `v *= exp(−p·dt)` (and the angular speed when p3 is non-zero), 9 point attractor, 11 vortex about an axis. Types 8 (external fields and GZ colliders), 10 (flocking) and 13 (random contact) are used by no shipped emitter, and 12 does nothing: particles never collide with the world's geometry.

Several constraint parameters are flags stored in float slots and tested as **raw bits** (`test byte ptr [slot], 1`): 1.0f (`0x3F800000`) reads as off, the integer 1 (a denormal) or 1.0000001 (`0x3F800001`) as on. Most floors store 0.2f (bit 0 set, so relative); `VFX_Flies` stores keep-speed as `0x3F800001`, so its attractor only steers.

**Force fields** (per update, no `dt`; `E` = the object's position, offsets in world axes):
- 9 (`0x4E0E60`): `A = E + p0..2`; within radius p3: `v += normalize(A − pos) × (1 − d²/p3²) × p4`; with p5's bit 0 the speed is kept (`v = normalize(v) × |v_before|`).
- 11 (`0x4E0B42`): `A = E + p0..2`, axis `a = p3..5`; within p10 of A and p6 of the axis (closest point `C`): `w = 1 − d²/p6²`, `n = normalize(C − pos)`; `v += n·p7·w + normalize(n × a)·p8·w + â·p9·w`; p11's bit 0 keeps the speed.
The flies use them: `Cloud1_*` and `NeonLight1_2` hover within 0.1–0.5 m; `VFX_Flies` (FliesSpread) keeps its speed, so its attractor, pulling straight back against the radial motion, doesn't turn them and they spread 2–5 m.

**Contacts** (`0x4E6B40`, in order): phase flag `0x20` kills; `0x100000` applies the contact friction `v *= exp(−friction·dt)`; a deflection turns `v` about world Z by a random angle in ±deflection; the contact mode (`+0x64`: 2 kill, 3 kill when still, 4 stick (zero the velocity components under the limits), 5 stick then kill when still; 6 in almost every file); with `0x20`, the transfers of mode `slot + 1` or 10, then `0x10` kills the sender. A particle killed by a contact goes at once, without its death transfers.

**Transfers** (sub-emitters). Slot *k* targets the element with ID `+0x90` byte *k* in the same system (`0x7E9940`; all shipped ones name modifier 0). Modes: 1–8 contact with constraint slot mode − 1; 9 on death (`0x4E8060`); 10 any contact; 11 continuously while alive (`0x4E9030`, before the motion: `rate = curve(t) or +0xA4`, one record per whole unit accumulated, or randomised with `+0xB4`). Contact and death send `+0xB8` records each. A record (`0x4DF320`) is a copy of the particle and the contact normal ((0, 0, 1) otherwise); the sender's `+0x108` then grows by dt. The receiver's spawn driver (`0x4DF4A0`) takes all its records at the start of its step; with InTransfert 2 (every shipped receiver) it spawns one particle per record, oldest first, setting the emitter age to the record's `+0x108` and, with `0x4000`, the emitter position to the parent's. With a record, speed type 9 is the normal × the parent's speed and 10 the parent's velocity. Shipped chains: every drip (`VFX_LavaboDropSol*`, `ShowerDrop`, …) → a splash where it hits its floor; the Buckingham falling burning wood → ashes, dots and smoke along its fall, and on hitting the floor → breaking wood meshes, splinters, smoke and dots; burning paper → smoke and dots; facade dust → bigger dust.

**RNG**: the engine's LCG `seed = (seed·0xF25 + 0x7385) & 0x1FFFF` (`DAT_00D91CC0`, 42 at start), value `(seed >> 8) ^ seed` / 131072 (`0x4E1160`), and a 2048-entry table (`DAT_00DB9360`) filled from the same generator once at start and read at a shared cursor (lighting.md, Volumetric shafts; `core/random.h`). The engine's particles use neither yet.

**Mesh particles** (render type 2, 11 emitters; `0x4E6330`): each particle draws one of the emitter's meshes (`p+5 = rnd % n`) with the mesh's own `.mat`, the particle colour as the instance colour, and a 3×4 matrix: the position, the axes scaled by size X, Y, Z, turned by the three angles when `PARFlags 0xE00` has their bits (x: the usual angle; y, z: `+0xD0`, `+0xD4`, spinning at speeds from `+0x134..+0x140`). The Euler order of `0xB629A0` isn't traced. Only the Buckingham falling wood (`MBukPaBFP_Topo_VFX_Fire`) is ambient.

**Colour and size of the system**: every frame the `.par`'s global size and colour (`+0x1AC`, `+0x1B0`) reach the generators (`0x4E6D60`, after the update, so the first step runs at size 1): the size scales the motion, the constraint radii and the quads, and the colour multiplies each vertex colour byte (`round(c × g / 255)`). Only `PFB_VFX_Leak_Pipe_02` has a colour; sizes are only on a gamecode cinematic.

**Draw order**: the system's item is one entry of the transparent list (render flags `0x8`, or `0x20` for a blend-0 element, `0x4DC8F0`), sorted with the rest by the `.par`'s ZList and the view depth of its centre ([render_order.md](render_order.md) 3); the item draws its elements in element order (`0x5381E0` → `0x4985C0` per element).

**Fog**: the additive blend states (`0x27`, `0x28`) carry fog mode 1, which makes the forward fog colour black (`0x5AFA10`, table `0xD9B5E8`): additive particles and SplashRabbids fade out with distance instead of towards the fog colour.

**Quads** (`0x491010` / `0x492830`, axes from `0x494300`): right × sizeX, up × sizeY by the orientation: 0 camera-facing (×823); 1–3 an emitter plane; 4 cylindrical about Z; 7–9 an emitter axis turned to the camera; **10 stretched along the velocity** (×168: sparks, drips, flies); 0xB–0xD the velocity within an emitter plane; 0xE facing the motion; **0xF world XY (×65)**; 0x10 random fixed axes. The quad rotates about its normal by the particle's angle (RotateOffset moves it off-centre); corners are at `pivot`-shifted half-sizes, `x ∈ {−(1 + px), 1 − px}`, `y ∈ {−(1 + py), 1 − py}` (flames use pivot (0, −1) and grow up from the particle). With at least two multi-point entries (148 emitters: ashes, glints, dots) a particle draws one quad per entry, offset in world axes, turned by the entry's angle, sized by its multipliers and mirrored by its flags. The corner (−right, +up) gets (u0, v1) and (−right, −up) (u0, v0): v runs up the quad, and texture rows count from the bottom, the same way the SfxMat sheets do (line 0 is the bottom row). The vertex's `NORMAL.w` is the normalised age one frame back (`(age − dt) / life`), which `USE_PARTICLE_TIME` feeds to the material's curves and sheet.

## Systems on run-time objects

The gamecode duplicates the one-shots of the kits' template worlds (`_kit_VFX_characters`, `_kit_VFX_weapons`: footstep puffs, blood, impacts; [../gameplay/gore.md](../gameplay/gore.md) 2). A copy's PAR modifier (class 10, vtable `0xCA44C0`) does nothing in the object pass (its apply, vt+`0x38`, is `0x608520`, empty); its sub-systems run in the K3D render:

- **Registration** (vt+`0x40`, `0x7E9C00`): with change flag 1 the modifier's K3D item is registered in its object's sectors (`0x4DCC80`) while the object shows its visuals (`+0x18 & 0x800`; or the modifier's own `+0xC & 0x40`) and the modifier has its render flag (`+0xC & 8`), else taken out; with flag 2 each sub-system takes the object's matrix (`0x849990`; the emitters' matrices object × element) and the item its transform (`0x4C2B90`). A template is neither applied nor rendered (control `0x00C20C43`: no `0x4`, no `0x10`), so its systems never run; the gamecode applies and renders the copy (`OBJ_ControlApplySet`, `OBJ_ControlRenderSet`), and its elements flagged `0x4` start emitting as the scene's self-starting ones do.
- **The modifier's own flags** (its init, vt+`0x1C` `0x759960`, from the object's init `0x632250`, starts with `0x63EBC0`): the apply flag (`+0xC & 2`) is the header's bit 0 and the render flag (`+0xC & 8`) its bit 2; then the item goes into a list (`0x48D6C0`) while the object applies and the modifier has its apply flag, else out (`0x48D720`). 741 of the 763 `.par` have both bits (`0x5`, `0x25`); four render without applying (`0x4`: `VFX_DustFallin1`, both `VFX_Loading`; `0x24`: `VFX_Zombies_Nurse_Exploding`); 18 have neither (`0x0`, `0x20`): the 17 explosive barrels' own systems (`PFB_GPE_BarrelExplosive*.par`, a BarrelOnFire set: Smoke1, Fire1, Fire2, Ashes on `VFX_Fire_Generic_BarrelOnFire.mat`) and `VFX_Camera_Water_OnLens`. Nothing renders those barrels' systems (`rabbids::GPE_Destructible_Gen` never asks for its PAR; its fire is the kit's `VFX_Fire_Generic_BarrelOnFire.obj`, its `m_VFX_Idle`), so they never show; their own emitters animate 8 × 8 and 8 × 4 tiles of textures the kit's take whole or as 1 × 2 random tiles (the phase's UV fields), so drawn they'd be blocky squares of flame. [I] What the apply flag's list gates isn't modelled: a registered system steps.
- **The step** (the item's update `0x538420`, vtable entry `0xC6CCBC`, → `0x538480`, the frame function above): once a frame for the items the render reaches, with the prewarm. vt+`0x3C` (`0x7E9B60`) only refreshes the item's bounding box (`0x538730`, `0x538C70`).
- **The sub-systems** (`+0x2C`, `+0x198` of them: one per slot of the `.par`, the empty slots null): `MDF_Geti` (657, `0x7531D0` → vt+`0x88`, `0x7ECAB0`, the key `param | index << 16`) answers 0x32 their count, 0x34 the first subsystem with ID `index` (`0x75A0A0`), and 0x33 the slot's sub-system, the handle `PAR_SubFX_Seti` / `Geti` take (1213 / 1210, `0x7EE810` / `0x7EE3F0` → `0x84A950` / `0x84A030`); 0x35..0x37 the selected one (`+0x30`, never set here). `MDF_Seti` (vt+`0x7C`, `0x7ECF40`) hands any other parameter to every sub-system's setter. The setter's 0x3A turns emission (element flag 4) on, restarting the generator (render command `0x100C01` type 0, `0x490420`) when it was off, or off; 0x3D stops it (flag 4 cleared, the stop request 8 set: its emission ends and it dies with its last particle); 0x38 the visible bit 1; 0x3E flag `0x400`, whose clear tests the flag clear first and so never clears it (known-bugs.md #63). The flags go through the render command queue (`0x490C60` → `0x477AF0`), which runs at the next render's start, before the steps. The getter's 0xE answers the emission over without particles, or dead. `PAR_AreAllSubFXDead` (2645, `0x7ED360`): every non-null sub-system's state is 5 (true without any).
- **The natives the effects use**: `OBJ_DuplicatePosSet` (2411, `0x6CE340`: `OBJ_Duplicate` with the model's transform block at a position), `OBJ_BankingSet` (1062, `0x6CD210` → `0xB63390`: Z the banking, Y the sight, both normalised, X = Y × Z (Y.x + 1 when that's within 1e-7 of zero) normalised, then Y = Z × X; the position kept, `0x62FA40`).

The engine (`engine/src/engine/graphics/vfx/modifier.cpp`, `natives.cpp`): the copy's sub-systems are made from its `.par` when it enters the world, every element with a `.pam` (those without flag `0x4` wait), and step once a frame after the flush of the objects' changes (`wor::Objects::renderUpdate`) with the frame's dt, after their prewarm the first time; the tools hand the registered ones to the renderer (`Renderer::setRuntimeParticles`), which draws them after the scene's systems. [I] (deviations.md T42): the step's frame and the prewarm of a new system, the steps of items the render doesn't reach (here every registered, applied one whose owner applies steps, as the headless mode has no render), the random seeds (a counter per system), the modifier's flag `0x40`, the generator's restart and the setter's other parameters.

**Apply-gated level effects [V].** `0x759960` admits a PAR to the update list only with its
modifier apply bit and its owner's effective apply bit; `0x759680` updates that membership.
The embedded render item (`+0x40`) owns the list entry (`+0x70`, `0x4DC540`); `0x48D630` calls
its update at vt+0x5C (`0x538420` → `0x538480`). An unapplied PAR must not simulate just because
it renders. Scene-only PARs without apply/render header bits are likewise not self-starting;
a later script reference resolves their world object (T22) and activates its runtime modifier.

In `M15_BunkerHUBtoBunkerRQ`, `SEQSAV_M15` applies the nurse disappearance PAR `E6D0866D`
on object `E6D08670` when the disappearance zone is entered. Previously it had already
expired at load. The keyboard's trigger applies `VFX_Loading($E6D)` (`E6D0812C`) and
`VFX_Loading` (`AF002036`), whose PAR headers are render-only. Their authored `Barredeloading`,
`Loading` and transfer-only `Complet` emitters change display state after ten seconds.
Previously permanent scene copies were running beside the script-driven effects.
`bunker_final_presentation` delays both activations and checks the burst and monitor states.


### Electrical sparks

Both Safe House wire objects (`AF001C28` by the newsstand and `AF001CEA` outside it) have a `rabbids::GFX_LightAnim` that targets their own PAR in `m_FXs`. Each lists emitter IDs 0 and 1 with a shared frequency curve, `AF001C2A` or its instance variant `AF002412`. Their light multipliers use separate curves. The DLL reflects the lists at `0x1013D520` / `0x1013D440` / `0x1013D360`. Start (`0x1013CCE0`) finds the first PAR modifier on each live target and samples with dt zero. Update (`0x1013BDA0` → `0x1013C760`) advances each emitter's clock, samples the frequency, and rewinds looping curves without sampling on the rewind frame. The light trigger gate does not gate this emitter loop.

`MDF_Geti(0x34, m_EmitterId + 1)` finds the subsystem by authored ID. AI slot 1212 (`0x7EE6B0` → `0x84A7E0` → `0x48FAF0`) queues command `0x200C01/3`. Its consumer (`0x490B50` → `0x4E9A30`, parameter `0x1E`) writes the generator's live frequency factor at `+0x38`. The spawn step multiplies the authored rate by that factor (`0x4DF7C0`). The host applies the write before its particle step [I, T42]. In `safehouse_wire_sparks`, both wires' two emitters alternate between a burst and zero emission. Particles already in flight live out their authored lifetimes.

Compared with main `15912b00`, the headless case changes only particle rows. All 89 other rows, including the light-driven sound calls, are identical. The burst (frame 12) and quiet (frame 118) renders change by 30,131 and 17,512 pixels at tolerance 2, with the spark stream gone in the quiet view. The four `zombie_type_explosive*` checks and `molotov_held` are identical.

### The burner's ring (2026-11-12)

The Nursery kitchen's gas burner is `VFX_Gazprom.obj` (`69000715`, Nursery world `69000615`, at 37.446 195.306 -15.086; z is up): a `rabbids::SynchronizedBlink` (the light's flicker), a blue point light, the halo visual and `VFX_Gazprom.par` (`69000714`), 12 elements of one emitter `VFX_GazProm.pam` (point shape, speed type 2, orientation 10 stretched along the velocity with the pivot at its base, quad half-sizes about 0.037 x 0.03 m, flame texture `VFX_Fire_GazFlame_01_DA`, life 5 s, 0.3 per second). Each element sits on a 6 cm ring at 30 degrees from the next and its matrix leans the jet 30 degrees outward: `Z` (row 2) is radial in 11 of the 12 (element 10 repeats element 11's matrix: the data's own slip, which retail shows too). The exe takes the speed type's main axis from the rows of the emitter's rotation block (`0x4E6DC0`: type 2 is row 2, `0x4E4B10`), the position from the transform block times the shape sample (`0x4E12A0`), and builds that block as local x object (`0x4E41F0`, row vectors), as `vfx::systemMake` does (`transform * local` in column-major): the 12 jets are placed and aimed as the exe's.

The ring you see under them is the halo's: `VFX_Halo.PC.geo` is three horizontal squares (z -0.087, -0.079, -0.074 of the object) with UVs 0..2 in U and -1..1 in V, and `VFX_Fire_GazFlameHalo_01_DA.tex` (256 x 256) is one quarter-circle arc of glow centred on its top right corner. The texture's address bytes are 2 and 2 (mirror, `0x54D430` -> `0x54D970`), so the four tiles of each square mirror into a full ring; sampled with repeat they were four copies of the same arc (an X). Fixed by taking the texture's own address modes ([../deviations.md](../deviations.md) T310); `tools/check_burner_halo.py` (regress `burner_halo`) measures the glow's pixels from above, the halo alone and with the flames: the spread of their radii about their centre is 0.08 and 0.10 (0.31 with the repeat sampler) and the eight sectors of the circle hold alike (0.84, 0.82; 0.23 before).

## The engine

- `vfx::ParticleWorld` (`engine/src/engine/graphics/vfx/particles.cpp`) builds the self-starting systems from the scene, runs **fixed 1/30 s steps** (the prewarm's step) so screenshots are deterministic, and builds the quads each frame. The simulation (`systemMake`, `systemStep`, `quadsBuild`) is shared with the run-time objects' systems (above), which step with the frame's dt. `ZOMBI --screenshot` runs 10 s of game time first (`--time` changes it). `ZD_LIST_PARTICLES=1` lists every running emitter after that; `ZD_NO_PARTICLES=1` hides them.
- The renderer draws each batch (emitter × SplashRabbids layer) with `rabbids/SfxMat.metal`'s particle vertex stage (`FW_vs_Main_Particle`) feeding the SplashRabbids pixel stages: forward blend modes and refraction like meshes, blend 0 in the G-buffer. Batches sort with the rest of the transparent list by the **system's** position, so a system's elements keep their order (the game's list is sorted, [render_order.md](render_order.md) 3). Lit sprites get SH from the probe cloud at the emitter and its nearest forward lights. Mesh particles become draws like scene objects each frame (G-buffer, alpha-tested or forward by their materials).
- Modelled: transfers, contacts, force fields 9 and 11, the raw-bit flags, mesh particles, multi-point quads, the global colour and size, fog to black for additive blending.
- **Camera-attached particles:** `VFX_Zombies_Generic_BloodOnCam.par` has element flag `0x307`. With `+0x524 & 0x200`, `0x4E12A0` inverts the emitter matrix for the particle's position, velocity and direction on spawn; the quad builders `0x491010` / `0x492830` use the current matrix to draw its local position. `VFX_Zombies_Spitter_SpitOnCam.par` has element flag `0x107`, while `Spit_OnCam.pam` has flags `0x1044`. With both `+0x274` bits `0x40` and `0x1000`, `0x4E6FD0` carries an existing particle through the emitter's rotation and translation, skipping one born this step. On a matrix change (`0xB64930`, tolerance 1e-6), velocity and acceleration turn before motion; position moves after motion and phase offsets. Moving-camera renders `bat_blood_on_cam_move` and `spit_on_cam_move`, plus turns, exercise both paths. **No frame of lag:** the DLL makes the effect object a child of the camera's object (`OBJ_HieSetFather`), and the camera (rank 50) sets its matrix through vt+`0x40` (`0x710F00` → `0x62F880(block, 1, 1)` → `0x62F250(1)`), which marks the child's transform out of date and queues its matrix change. The flush before the render (`0x610AE0`) hands it to the PAR modifier (`0x7E9C00` flag 2 → `0x849990` per sub-system), which brings the child's block up to date from the camera's matrix of this frame (`0x62F340` → `0x62EB80`) before setting the emitter matrix (`0x4E8170`); the particle step and the quads then use it. So the effect stays at its 0.15 m in front of the view, whatever the effect object's own apply rank. Before 2026-10-08 the engine placed a child only before its own apply: the copies apply before the camera, so the effect drew at last frame's view (0.188 m ahead while backing away at 2.3 m/s, then back to 0.150 m at rest). All 12 shipped `.pam` files referenced by a `0x200` element render quads.
- Not modelled yet: `0x40` without `0x1000` (`0x1000` without `0x40` is the translation-following flame below), velocity inheritance (`0x40000`), speed types 0xB, 0xC and 0xF (gamecode one-shots), orientations 5, 6 and 0x10, adopting a parent (InTransfert 1, unused), sprite materials of other classes (8 BasicRabbids emitters), the emitter's Euler angles added to mesh particles' start angles, the camera rain (started by the weather script; the `.ssg` rain splashes are drawn, [gpu_sprite.md](gpu_sprite.md)). Unused by the data: trails, LOD, rotation slots 9–15, speed types 8–0xC, constraint types 8, 10, 13. The random numbers don't match the game's sequence.

## Open questions

- Where the generator's camera vectors (`+0xA4`, `+0xB0`, `+0xBC`, `+0xE0`) come from; the engine uses camera right, up and the direction to the camera.
- Whether finite one-shots that start on their own (e.g. `VFX_Dust_SafeHouse`, 3 s) are ever restarted without script (the interval and auto-stop-loop factors).
- The `+0x21C` curve read twice for the spawn direction (`+0x220` is never read).
- The draw order across systems is the transparency list's sort: ZList, then back to front by the centre's view depth ([render_order.md](render_order.md)). Not traced: the item's volume (a system's centre is taken as its object's position). A particle system, mesh particles included, is one item ([render_order.md](render_order.md), T312).

### Translation-following flame (2026-10-20)

[V] `0x4E6FD0` also has a separate `!(PAMFlags & 0x40) && (PAMFlags & 0x1000)` branch: after motion and phase offsets, add the generator's translation delta (`+0x498..+0x4A0`) to each particle that existed before this step. Velocity and acceleration keep their directions. The held Molotov's `Fire1.pam` (`580097EA`, flags `0x11004`) reaches this branch. Previously the host required both bits and left these particles in world space, separating the flame from the moving bottle. `particle_follow` checks translation without velocity rotation and the unchanged world-space path; `throwable_molotov_hand_move` renders the shipped emitter during movement. Emission rate and size are unchanged.
