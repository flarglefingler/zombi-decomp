# Particles: .par, .pam

```
.obj ── component role 10 ──► .par (PAR v53)            particle system: 1–16 emitter elements
                               └─► per element: .pam (PAM_, inner v19)  emitter parameters
                                    ├─► .mat            sprite materials (SplashRabbids, a few others)
                                    ├─► .crv            emitter and phase curves
                                    └─► .geo            mesh particles / emission meshes (rare)
```

Particles are simulated on the CPU, once per frame per emitter, into a pool of 0x130-byte particles (at most 1,000, 255 for mesh particles). The CPU builds one quad per particle and draws them with the sprite's material, a SplashRabbids layer almost always ([material.md](material.md#splashrabbids-class-data-version-18-shipped)), in the transparency list, or in the G-buffer for blend mode 0.

Parsers: `engine/src/vfx/par.cpp` and `pam.cpp`. Every shipped file reads exactly to its end: 763 `.par` (2,147 elements) and 1,142 `.pam` (`zd_dump --check-vfx`).

Roles 18 and 22 on VFX objects aren't components: they're the editor links `mh_Prefab_Grp` / `mh_Prefab_OriginalObj`. Role 4 is a prefab group ([world.md](world.md)); role 69 an `.ai` gamecode instance; role 86 a `.ssg` surface splash generator (`K3D_material_GPUSprite`, rain splashes; not done). Weapon trails (`.trl`) belong to animations.

## Which systems start on their own

A system starts when its world loads, and each element whose flags have `0x4` emits at once. Gamecode starts, stops and tunes the others (`PAR_SubFX_*` script functions, object activation), and it duplicates the one-shots of the `_kit_VFX*` library worlds (impacts, blood, explosions). In the map `_VFX` worlds, 452 of the 480 particle objects are self-starting endless loops and 20 are driven by an `.ai` component.

The engine draws a system when its object has no `.ai` component and some element has flag `0x4`, and only runs those elements. Elements whose emitter has `PARFlags 0x8` wait for a parent's transfer and never emit.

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
| [res ≥ 52] u8 `u8_ZList`, u32 `u32_DrawMask` | |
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
| transfer block, [v > 13] 4 curves and more | | sub-emitters |
| shape data | `+0xC4`.. | point: vec3; box: min, max, centre + 4; disc/sphere: radius, centre + 4; cylinder: radius, height, centre + 4 |
| 8 × {u32 type, 16 × f32} | `+0x304`, `+0x2C4` | constraints |
| [v > 9] collision response; [v > 6] texture + 3 × u32; [v > 7] 14 bytes | | |
| u32 phase count, phases | `+0x278`, `+0x27C` | 1 in every file |
| [v > 15] u8 n, n × 28 bytes when n ≥ 2 | `+0x2BE` | multi-point quads |

**Shape** (`FUN_00548600`, file value → shape and mode): 0 point; 1–3 box plane through the centre (x, y, z fixed), 4 box volume; 5–7 disc in the YZ, XZ, XY plane (radius between RadiusMin and the radius); 8 sphere; 9 cylinder (height centred); 10 mesh points; 11 upper hemisphere. `PARFlags 0x10000` emits on the surface or edge. Shipped: 7 ×343, 0 ×290, 8 ×184, 3 ×108.

**Speed types**: 0–5 along the emitter's X, Y, Z, −X, −Y, −Z within a cone (`FUN_004E6DC0` picks the two axes across it); 6 random direction; 7 / 0xD away from / towards the emitter centre; 8 mesh normals; 9–0xC inherited from a parent; 0xE "physical": `v = Z·axial + cross(Z, dir)·tangential + dir·radial` with `dir` from the centre, acceleration `AxialAcc ± Delta + dir·radial`, gravity `v.z −= g·dt` after each move; 0xF towards the camera. Shipped: 0xE ×353, Z ×330, radial ×122, Y ×114, X ×104.

**PARFlags**: `0x4` square (size Y = X); `0x8` spawns only from a transfer; `0x20` transfer on death; `0x40` / `0x1000` move with / follow the emitter; `0x2000` sort back to front (1 file); `0x8000` angular speed sign by facing; `0x10000` surface emission; `0x20000` swap UVs when mirrored; `0x40000` inherit the emitter's velocity; `0x800000` random colours; bits 24–31 constraint slots 0–7.

### Phase (0x130 bytes)

`u16 SubMaterial` (index into the `.mat`), `u16 Flags` (0x40: time over TimeMax; bits 8–15 disable constraint slots), `f32 TimeMin, TimeMax`, 8 × (u32 ColorMin, ColorMax) — an 8-entry colour palette, bytes R, G, B, A —, the colour and alpha curves, sizes (min X, Y, max X, Y, [v ≥ 4] min Z, max Z), the other curve slots, [v < 14] 16 bytes, 10 × u16: UVMode (0 whole texture, 1 tile range over life, 2 random tile), DivX, DivY, FirstX, FirstY, LastX, LastY, UVFlags (1/2 random U/V mirror, 4/8 always), SpeedRotateAxis, SpeedUpRotateAxis.

**Curve slots** (over the normalised age): 0–2 progress toward the next phase; **3 colour** and **4 alpha**: an index 0..7 into the palette, lerped between entries; **5–7 size** multipliers; 8 speed multiplier; 9–11 velocity rotation; 12 acceleration multiplier; 13–15 acceleration rotation; 16, 17 angular speed × and +; 18–20 position offsets added every update; 21 lifetime distribution. They are baked to 8 samples (`0x4E4A40`: `{loop, 7, −minx/range, 1/range, s0..s7, s7}`) and read piecewise-linearly; emitter curves use the exact evaluator (`0xB61450`).

## .crv (tag `CRV_`)

See `k3d::Curve` (`engine/src/k3d/curve.cpp`): `u32 version, f32 minx, miny, maxx, maxy, u32 count (÷5 below v5), [v ≥ 3] u32 type (1 loop, 2 colours, 8 no clamp), [v ≠ 0] 8 bytes, count × {f32 x, y, p0, p1, u32 segment type}`. The rate curve loops over its own x range (`fmod(age, maxx)`).

## Runtime

Per frame (`0x538480`): prewarm up to `SimTimeInit` in steps of at most 1/30 s, the spawn driver, then the update.

**Emission** (`0x4DF860`). The emitter ages from its first spawn call; nothing spawns before `delay × factor`. Continuous: `rate = NbPerSec × FreqFactor` (× the rate curve), accumulated with the remainder kept, until the emitter's life (× factor) runs out; bursts: `perBurst` particles every `interval` (the first at once) until `perBurst × count` have been emitted (count 0: forever). Either way at most `capacity − live` (`0x490580`: `round(rate × TimeMax + 0.5) + 1`, or `perBurst × min(count, TimeMax / interval + 1)`, at most 1,000). Emission over, the emitter dies with its last particle.

**Spawn** (`0x4E12A0`): lifetime random between TimeMin and TimeMax, the palette (random lerps with `0x800000`), the start colour (palette 0, alpha × the alpha curve), size (× the size curves), UV rect, position on the shape × the position curve, into the world by the emitter matrix (object × element), velocity by speed type (the direction curves, the cone curve), start angle and angular speed, acceleration (× the spawn curve).

**Update** (`0x4E6FD0`): a particle lives while its remaining time ≥ dt. Motion: `vel += acc × slot12 × dt; pos += vel × slot8 × dt` (or the physical mode); the offset slots; `angle += w × curve × slot16 (+ slot17) × dt`; appearance: palette colour and alpha by slots 3 and 4, size = start × slots 5–7; UV mode 1: `frame = round(frames × t)` from (FirstX, FirstY); constraints: planes 1–6 (push out by the size radius, reflect the speed with restitution p1; slot 5 is a floor, relative to the emitter with p2 & 1), 7 drag `v *= exp(−p·dt)` (and the angular speed with p3), 8 world collision, 9–13 force fields.

**RNG**: the engine's LCG `seed = (seed·0xF25 + 0x7385) & 0x1FFFF`, value `(seed >> 8) ^ seed` / 131072, and a 2048-entry table.

**Quads** (`0x491010` / `0x492830`, axes from `0x494300`): right × sizeX, up × sizeY by the orientation: 0 camera-facing (×823); 1–3 an emitter plane; 4 cylindrical about Z; 7–9 an emitter axis turned to the camera; **10 stretched along the velocity** (×168: sparks, drips, flies); 0xB–0xD the velocity within an emitter plane; 0xE facing the motion; **0xF world XY (×65)**; 0x10 random fixed axes. The quad rotates about its normal by the particle's angle (RotateOffset moves it off-centre); corners are at `pivot`-shifted half-sizes, `x ∈ {−(1 + px), 1 − px}`, `y ∈ {−(1 + py), 1 − py}` (flames use pivot (0, −1) and grow up from the particle). The corner (−right, +up) gets (u0, v1) and (−right, −up) (u0, v0): v runs up the quad, and texture rows count from the bottom, the same way the SfxMat sheets do (line 0 is the bottom row). The vertex's `NORMAL.w` is the normalised age one frame back (`(age − dt) / life`), which `USE_PARTICLE_TIME` feeds to the material's curves and sheet.

## The engine

- `vfx::ParticleWorld` (`engine/src/vfx/particles.cpp`) builds the self-starting systems from the scene, runs **fixed 1/30 s steps** (the prewarm's step) so screenshots are deterministic, and builds the quads each frame. `zd_viewer --screenshot` runs 10 s of game time first (`--time` changes it). `ZD_LIST_PARTICLES=1` lists every running emitter after that; `ZD_NO_PARTICLES=1` hides them.
- The renderer draws each batch (emitter × SplashRabbids layer) with `material/particles.metal` feeding the SplashRabbids pixel stages (`rabbids/sfxMat.metal`): forward blend modes and refraction like meshes, blend 0 in the G-buffer, sorted with the rest of the transparent list by the emitter's position. Lit sprites get SH from the probe cloud at the emitter and its nearest forward lights.
- Not modelled yet: sub-emitters (transfers), mesh particles, trails, force fields (constraints 9–13: the flies' attractors), world collision (8) and the contact response, LOD, the rotation slots 9–11 and 13–15, speed types 8–0xC and 0xF, orientations 5, 6 and 0x10, multi-point quads, emitter movement (`0x40`, `0x1000`, velocity inheritance), per-particle sorting beyond `0x2000`, the `.par` global colour and size, sprite materials of other classes (8 BasicRabbids emitters), `.ssg` rain splashes. The random numbers don't match the game's sequence.

## Open questions

- Where the generator's camera vectors (`+0xA4`, `+0xB0`, `+0xBC`, `+0xE0`) come from; the engine uses camera right, up and the direction to the camera.
- The use of the `.par` global colour and size, the generator's `+0x94` scale (1 unless script function `0xD9` sets it), and `+0x98` (a colour the quad builder multiplies in).
- Whether finite one-shots that start on their own (e.g. `VFX_Dust_SafeHouse`, 3 s) are ever restarted without script (the interval and auto-stop-loop factors).
- The `+0x21C` curve read twice for the spawn direction (`+0x220` is never read).
- The draw order across systems (`u8_ZList` 3–7).
