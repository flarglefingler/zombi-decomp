# GPU sprites: shape sprite generators (.ssg), sprite packs and the GPUSprite material

The rain's surface splashes ([../gameplay/weather.md](../gameplay/weather.md) 4). A **shape sprite generator** (`.ssg`, component class `0x56`) spawns sprites every render update on a shape's triangles near the cameras; it hands them to the device's **sprite packs**, rings of sprites that the GPU moves and fades from their birth with the **GPUSprite** material (`material/GPUSprite.fx`). The CPU never touches a sprite after its birth except to drop it once its material's lifetime is over. `[V]` means traced from `ZOMBI.exe` or settled by the data; `[I]` marks an inference ([../deviations.md](../deviations.md) T230–T232). Engine: `engine/src/engine/graphics/k3d/gpu_sprite/`; renderer: `render/metal/gpu_sprites.mm`, `shaders/material/GPUSprite.metal`.

## 2. The .ssg file (tag `SSG`, resource version 1) [V]

The data starts with the modifier header (`0x6ECC80`: `0xC0DEC0DE`, `mu16_MDF_Version` 4, `mu32_Flags`, `u16Type` `0x56`, `mu16_ID`, the prefab reference: 18 bytes; flags 5 (apply, render) in six files, `0x25` in `VFX_Rain_Buck_SurfaceSpawner.ssg`), then a 14-byte block of the visual item (`u32 0x014E4235`, the level `.vii`'s draw mask; `u32 0xFFFF`; `u16 0x0103`; `u32 0`) whose reader isn't traced `[I]` (T231), then the class data, read by `0xC15DF0`:

```
u32 version                      (7 in the shipped files)
u32 .mat key                     (0xC16600, zd_MAT_LoadCallback -> +0x14)
u32 count                        (version >= 4; else 1)
count × subsystem                (0xC15F50, over 0xC150B0's defaults, below)
if version != 0:
  u32 .geo key                   (flag 0x10000000: never loaded; the shape it was made from)
  u32 part count                 (0xC15830)
  per part (0x34 bytes, 0xC15A50):
    u32 n, n × {vec3 a, b, c, f32 area, f32 start}   (start: the part's area before the triangle)
    f32 area                     (+0xC)
    vec3 min, vec3 max           (+0x1C, +0x28)
  vec3 min, vec3 max             (the shape's, +0x18, +0x24)
```

A subsystem (`0x74` bytes; defaults `0xC150B0`):

| Read | Field | Default | Version | Meaning |
|---|---|---|---|---|
| `u8` | `+4` | 0 | all | the `.mat` entry it draws (its first layer, when it's `GPUSprite`: `0xC15740`) |
| `f32` | `+8` (and `+0xC`) | 1 | ≥ 1 | sprites per square metre per second; `+0xC` the current rate |
| `f32` | `+0x10` | 10 | ≥ 1 | the radius around the point ahead of each camera |
| `f32`, `f32` | `+0x18`, `+0x1C` | 0, 0.1 | ≥ 3 | how far ahead of each camera that point is; the far fade's share |
| `u32` | `+0` | `0x18` | ≥ 2 | flags: 1 a random X flip, 2 a random Y flip (either: a random rotation), 4 a random animation phase, 8 on at the reset, `0x10` on (run time). Below version 6 the loader adds 8 |
| 4 × `vec3` | `+0x20`, `+0x2C`, `+0x38`, `+0x44` | 0 | ≥ 2 | `m_positionOffsetMin`, `m_positionOffsetMax`, `m_initSpeedMin`, `m_initSpeedMax` (world space) |
| `f32`, `f32` | `+0x60`, `+0x64` | 1, 1 | ≥ 2 | the life's range, times the material's lifetime |
| `vec2`, `vec2` | `+0x50`, `+0x58` | 1 | ≥ 2 | `m_scaleMin`, `m_scaleMax` |
| `u32` | `+0x6C` | `0xFFFFFFFF` | ≥ 2 | the colour (D3DCOLOR) |
| `f32` | `+0x14` | 0 | ≥ 5 | the inner radius: none within it of a camera |
| `u32` | `+0x70` | 0 | ≥ 7 | the ID (`MDF_Geti` 4) |
| | `+0x68` | 0 | | (run time) the last update's spawns per second |

**Shipped:** seven files, each read to its last byte. `VFX_Rain_SurfaceSplashes_001.ssg` (`06D0FCFA`, the Gas Station's `BrkLnGS_Topo_A_VFX_DayRain.wor`): one subsystem, ID 0, 63 parts / 205 triangles. `VFX_Rain_Buck_SurfaceSpawner.ssg` and `01`–`05` (`06D0FDE0`, `06D11739`, `06D1173A`, `06D117CB`, `06D117D0`, `06D117D5`; Front Gates' `MBukPaOut_A_Topo_VFX.wor`): 128, 71, 24, 75, 88 and 56 parts, the same four subsystems each:

| ID | `.mat` entry (`VFX_Rain_SplashSurface.mat`, `06D0FBDA`) | rate | radius / ahead / fade | inner | spawn |
|---|---|---|---|---|---|
| 1 (light) | 0 `VFX_Rain_SplashSurface_Light_Close` | 25 | 3 / 4 / 0.35 | 0 | flip X, colour `0xCCFFFFFF`, life 0.5–1, scale (0.001–0.0013, 0.05–0.07) |
| 2 (heavy) | 2 `…_Heavy_Far` | 9 | 8 / 10 / 0.5 | 3.5 | z −0.2–0, speed z 0–0.3, life 0.8–1, scale (1.2–1.8, 0.35–0.5) |
| 2 | 1 `…_Heavy_Close` | 150 | 3 / 4.8 / 0.5 | 0 | life 0.7–1, scale (0.001–0.002, 0.04–0.08) |
| 2 | 3 `…_Heavy_Details` | 350 | 1.8 / 3.7 / 0.75 | 0 | z +0.1, speed z 0.7–1.2, life 0.7–1, scale (0.25–0.5, 0.1–0.2) |

No subsystem has flag 8, so every one starts off and only the weather turns them on (`0x102BAF10`: IDs 1 and 2). The Gas Station's never is: its object isn't in list 5 and its subsystem's ID is 0 ([../known-bugs.md](../known-bugs.md) #186).

## 4. The sprite packs [V]

**The manager** (the device's `DAT_00D941D0`, vtable `0xC6AB54`, made by `0x498DC0`): a group of packs per GPUSprite material (`+8`, count `+0xC`) and the clock (`+0x18`, a double). `0x498F30` hands a batch on: into the material's packs whose viewport mask (`+0x1C`) is the generator item's (`0xFFFF`) that aren't full (`0x4EBDB0`) and whose centre is within 25 m of the next sprite (as many as fit), then into packs taken from the free ones of any group (`0x4991A0`: the first holding no sprite once its expired ones are dropped, out of its group, the group's last pack taking its place) or made (`0x4EB580`, room for 1,000), each set up for the material (`0x4EBC10`) and centred on its first sprite. A material's packs go with it (`0x4FB450` → `0x499320`; not mirrored, T232).

**A pack** (`K3D_SpritePack`: the item `0x4EB580`, vtable `0xC6CFC0`; its visual `0x4EBCF0`, vtable `0xC6CF18`, "Sprite pack visual"): a ring of 1,000 records (the visual's vertex buffer `+0x34`, four vertices per record), their birth times (`+0x4C`), the oldest (`+0x50`) and the count (`+0x54`); its material's lifetime (`+0x38`, the layer's `+0xA0`) and time base (`+0x40`, the manager's clock at `0x4EBC10`). `0x4EBE20` drops the oldest while their age exceeds the lifetime; `0x4EBDB0` says it's full when older than 256 s or full once retired; `0x4EB7E0` adds sprites at `(head + count) % 1000`, each record written four times with its life inverted and the pack's time as its birth (`0x4EBA80`), and grows its box (`+0x110`, `+0x11C`) by a tenth of its size past each sprite plus the margin (`+0x134`, the material's `+0xCC`; the X test includes the margin, the Y and Z tests don't, [../known-bugs.md](../known-bugs.md) #187), after which the item's volume becomes the box and it's placed in the sectors the box overlaps (`0x4EBE80`). Its zList is 3 (the item's `+0x92`), its matrix the identity (`0x4791A0`).

**The draw** (the visual's vt+`0x60`, `0x548A90`): the pack's age (`0x4EBD50`), the expired sprites dropped at it (`0x4EBE20`), the material's per-frame update (vt+`0x1C`, `0x4FC9B0`), then the ring drawn from the oldest in up to two ranges (`0x548960`: stream 0 the records, stride `0x54`; stream 1 the device's `Internal/globalGeomSpriteExtrusion`, `0x481F00`: per sprite the SHORT2 corners (−1,−1), (1,−1), (1,1), (−1,1); the device's quad index buffer, 0 1 2 0 2 3), with the age as `VS_Object_param.f3_ExtraParam.x`. A pack out of view keeps its expired sprites until it's drawn or tested, and takes fewer new ones meanwhile; the engine drops them when the renderer draws the pack, as the original's draw does.

**The vertex format** `0x20489` (`0x4C51F0`): stream 0 `POSITION` FLOAT3, `COLOR0` D3DCOLOR, `TEXCOORD0` FLOAT4 (speed, 1/life), `TEXCOORD1` FLOAT4 (scale, rotation, phase), `TEXCOORD2` SHORT4 (flips, tile), `TEXCOORD3` FLOAT4 (direction 1, birth), `TEXCOORD6` FLOAT3 (direction 2); stream 1 `TEXCOORD4` SHORT2.

## 5. The GPUSprite material (`K3D_material_GPUSprite`, "GPU Sprite Material") [V]

Vtable `0xC6DF78`, 400 bytes; load `0x4FC000` (vt+`0x64`), defaults `0x4FB760`, draw setup `0x4FB890` (vt+`0x20`), per-frame update `0x4FC9B0` (vt+`0x1C`), parameter sets `0x4FB670` / `0x4FB6F0` (`0x10006` its colour's alpha, 1 or `0x10000` the colour). The class data, every field whatever the version (the four shipped layers are version 0):

```
u32 version, u32 flags (+0x54), u32 texture key (+0x60), f32 colour[4] (+0x68),
u32 texture on (+0x64), u32 blend (+0x5C), f32 depth transparency (+0x80), f32 self-illumination (+0x7C),
f32 near fade (+0x84), u32 extrusion (+0x88), u32 sub-sprite columns, rows (+0x8C, +0x90),
u32 animation columns, rows (+0x94, +0x98), f32 animation speed (+0x9C), f32 lifetime (+0xA0),
vec2 sprite scale (+0xA4), vec2 scale speed (+0xAC), f32 fade out (+0xB4), f32 fade in (+0xB8),
f32 rotation speed (+0xBC), vec3 acceleration (+0xC0), f32 extent (+0xCC)
```

**The draw setup** (`0x4FB890`): `material/GPUSprite.fx` `tech_Forward` (PC cache file 21), blend state `0x25`–`0x28` for blend 0–3 (else 0); defines: always `USE_ALPHABLEND`; flag 1 keeps `USE_SMOG` in the pixel shader's mask, 2 `USE_FOG` (the vertex shader's never); 4 `DO_DIFFUSE_LIGHTING`; 8 `USE_DEPTH_TRANSPARENCY`; `0x200` `USE_ROTATION`, `0x400` `USE_ROTATION_MOD`; `0x800` `USE_TEX_ANIM` (with `0x1000` `TEX_ANIM_IS_CLAMP`); `0x100` `USE_SUB_SPRITE`; the extrusion: 1 `USE_EXTRUSION_BIT1` (planar Z), 2 both bits (planar), 7 neither (the mesh path), the others `BIT0` (constant axes), 3 and 5 with `f4_ExtCoefOp = (1, 1, 0, 1)` (the sprite stands on its point), 4 and 6 with `(1, 1, 0, −1)` (it hangs). VS constants (c17, 12 registers from `+0xD0`): `f4_Fades` (1/near fade, the material clock, the animation speed), `f4_ExtrusionDir1Anim` (the axis, 1/(animation columns × rows)), `f4_ExtrusionDir2`, `f4_AccelPosRot` (acceleration, rotation speed), `f4_SubSprScale` (the sub-sprite constants, the sprite scale), `f4_ExtCoefOp`, `f4_GlobalColor` (0), `f4_CosSeries` / `f4_SinSeries` (fixed polynomials of 2πa), `f4_AnimConst` (columns and rows × 0.9999, their reciprocals: with sub-sprites over the sub-sprites' too), `f4_ScaleSpeed`, `f4_FadeInOut` ((1/fade in, −1/fade out, 0, 1/fade out); 0 and 1 for a zero fade). PS constants (c5): `f4_Params[1] = (1, 1, self-illumination, depth transparency)`, `f4_Color`.

**The per-frame update** (`0x4FC9B0`, once a frame): the clock (`+0x50`) advances by the render's dt; the axes from the device's inverse view (`+0x120`): extrusion 0 its first two rows (the camera's right and up: the view `0x4772B0` pushes is the render camera's with its second row negated), 3 and 4 the right and (0, 0, 1), 5 and 6 the right and the normalised up + (0, 0, 1); the others keep theirs.

**The shader** (`FW_vs_Main`, `FW_ps_Main`): age = the pack's time − the birth, its normalised time `saturate(age / life)`; alpha × the fades in and out of it; the position + (speed + acceleration·age)·age; the corner × `f4_ExtCoefOp`, × max(scale × sprite scale + scale speed·age, 0), rotated, zero when the alpha is; along the axes; UVs `corner·0.5·flip + 0.5` (the tile's, and the animation's frames); near fade on clip w. Pixel: colour × 2 × texture × `f4_Color`, × the self-illumination (unlit), the fog, the soft edge against the opaque depth, `PackColor`. The PC cache compiled the extrusion variants only as the four shipped layers use them (`BIT0`, with `USE_SUB_SPRITE` or `USE_DEPTH_TRANSPARENCY`; [shader-audit.md](shader-audit.md)), plus a no-extrusion variant; neither the mesh path nor `DO_DIFFUSE_LIGHTING` is reached by a pack's draw with the shipped data, and they aren't ported (T232).

The four shipped layers (`VFX_Rain_SplashSurface_*`): Light_Close and Heavy_Close (flags `0x100`, `VFX_Liquid_Splash_05_4x1_DA.tex`'s four crowns, extrusion 5, lifetime 0.5 / 0.35), Heavy_Far (flags 0, `VFX_Liquid_Splash_03_DA.tex`, extrusion 5, lifetime 0.4), Heavy_Details (flags 8, depth transparency 4, extrusion 0: camera-facing, lifetime 0.3, acceleration z −6). Blend 0 (alpha) for all.
