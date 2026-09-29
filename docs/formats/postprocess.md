# Render settings and post-processing

Status: render settings are read through the post-process object, and every world and `.rdp` in the game checks out against its reference table. Settings sources resolve by priority per parameter group like the original. The effect mask, bloom, lens flares (with the lens dirt restored, deviations.md #3), the colour remap (with `.crv` curves), desaturation, noise, the vignette and chromatic aberration are implemented, and the Safe House matches retail PC screenshots closely. Still to do: stars, bloom feedback, DOF, fullscreen colour and the other effects, and timed cross-fades between sources.

## Where the settings come from

- Every world has a render-settings block in section 1, after its four editor views (read by `0x48A200`; see [lighting.md](lighting.md) for the lighting and HDR parts).
- **Render-parameter volumes** (`.rdp`, tag `RDP`, 479 in the game) override them. An object carries one as component class 40 (constructor `0x746EE0`, load callback `0x7ABCA0`). The file is the 18-byte modifier header, the same render-settings block (`0x48A200` again), then, for modifier version > 1, `po_New->m_boxNear` and `po_New->m_boxFar` (3 floats each, the last 24 bytes). The boxes are in the object's local space, so its transform scales them.
- The Safe House room's volume is `rdp_MSafeHouseRo.obj` in the `_LGT` world. Its boxes span about 74 × 77 × 21 m (object scale 13.2 × 1.65 × 5.3). Its settings: ambient black, light factor 0.5, colour remap with the `New_MSafeHouse_R/G/B/RGB.crv` curves, saturation 0.55, noise 0.5.
- `WOR_RenderParamWorldChange` (a script function) switches which world's settings are active; `0x480D30` returns them.

### How sources combine: priorities and parameter groups (`0x6A6940`)

Every settings block starts with `u32 version, u8, u8 priority, [v > 0x11] u8, u8 viewport mask, u8` and, after the post block, has `u32 groups (+0x10)` (default `0x3FFFFFFF`; bit 13, HDR, is always cleared for version > 0x13) and two floats, fade in (`+8`) and fade out (`+0xC`). The groups say which parameters the block overrides. For each of the 30 groups the view takes the highest-priority active source that has the group's bit; a group nobody claims keeps the defaults (`+0x4310`). When a group's source changes, it cross-fades over the fade time, and an effect that's on in either the old or the new source stays on while its parameters fade from a neutral default.

| Group | Parameters | Effect bit |
|---|---|---|
| `0x1` | viewport mask | |
| `0x2` | colours: `+0x9C`, ambient, `+0xA4`, light factor, environment intensity, rim colour (`0x6AA330`) | |
| `0x4` | fog (`0x6AB320`) | |
| `0x8`, `0x10`, `0x20`, `0x40` | `+0xC8..+0xD0`, `+0xD4..+0xFC`, `+0x200..+0x20C`, `+0x1DC..` (the last sets AA) | |
| `0x80` | bloom | `0x1` |
| `0x100` | DOF | `0x4` |
| `0x200` | refraction | `0x8` |
| `0x400` | colour remap + saturation | `0x10` |
| `0x800` | noise | `0x20` |
| `0x1000` | remanence | `0x40` |
| `0x2000` | HDR (never overridden) | |
| `0x4000` | zoom blur | `0x100` |
| `0x8000`, `0x100000` | slots 9, 10 | `0x200`, `0x400` |
| `0x400000` | shake | `0x800` |
| `0x1000000` | zoom blur extended | `0x1000` |
| `0x2000000` | TAA | `0x2000` |
| `0x4000000` | vignette | `0x4000` |
| `0x8000000` | fullscreen colour | `0x8000` |
| `0x10000000` | chromatic aberration | `0x10000` |

The worlds' own blocks have priority 0 and no groups, so they don't contribute. In the Safe House the world-wide `.rdp` has priority 42 and groups `0x14000041` (vignette, chromatic aberration), and the room volume priority 64 and `0x100487` (colours, fog, bloom, grade). Inside the room you get the room's bloom and grade and the world-wide vignette and chromatic aberration, as in retail screenshots. The engine activates a volume while the camera is inside its outer box and switches groups instantly (the Safe House's fade times are 0).

## The post-process object (`0x4D4180`)

Version 35 in all shipped data. The same object is the global post-process manager (`DAT_00d95050`); the effects read their parameters from it:

| Offset | Meaning | Used by |
|---|---|---|
| `+0x2F8` | flags (bit `0x10` set from the colour remap switch) | |
| `+0x30` | luminance weights (0.2125, 0.7154, 0.0721) | |
| `+0x138..+0x144` | colour remap curves: red, green, blue, master | colour remap (`0x51F590`) |
| `+0x148..+0x154` | a second set, blended by `+0x12C` when `+0x130 & 4` | colour remap |
| `+0x124` | saturation | `f4_SaturationParams.a` (`0x51F900`) |
| `+0x174` | noise strength | `f4_NoiseParams = (n/4, −n/8)` (`0x51FFE0`) |
| `+0x178`, `+0x17C` | noise UV scale multipliers (not in the file; 1.0 from the constructor `0x4D6B90`) | noise |
| `+0x2CC`, `+0x2D0` | vignette texture, previous texture (blend) | vignette (`0x521DF0`) |
| `+0x2D4` | vignette blend (runtime) | `f4_VignettingParams.x` |
| `+0x2D8` | vignette strength | `.w` |
| `+0x2DC`, `+0x2E0` | vignette alpha window centre, half-width | `.y = 1 / 2w`, `.z = −(c − w) / 2w` |
| `+0x70`, `+0x74`, `+0x78` | god rays | `0x4BC1A0` |
| `+0xA0..+0xAC`, `+0x310..+0x31C` | bloom | `0x4BA7E0`, `0x4BAC30` |

Read order (version-gated) is in `readPost()` in `engine/src/wor/world.cpp` and in [tools/zombi/rendersettings.py](../../tools/zombi/rendersettings.py). The world version stops there; the settings continue (`+0x10` flags, `0x48A170` → `0x4D6EB0`, `0x48A720`, `0x489B10`) and aren't read yet.

### Which effects run: the effect mask (`+0x2F8`)

`+0x2F8` is a mask over the post chain's 17 effect objects, created in this order by `0x4B8170` (slot i at `+0x340 + 4i`, switched on by bit i). An effect runs when its bit is set **and** it passes its own test (`0x4B99D0` clears the bits whose test fails). The loader overwrites two bits from their switches: bit 2 from the DOF switch, bit 4 from the colour remap switch.

| Bit | Effect (key builder) | Settings with it on (of 479 `.rdp`) |
|---|---|---|
| 0 | bloom + lens flares (`0x4BAA70`: `ENABLE_BLOOM`, `ENABLE_BLOOM_DEPTH_FOG`, `ENABLE_LENSFLARE`) | 279 |
| 1 | AA | 0 |
| 2 | depth of field | 32 |
| 3 | refraction | 10 |
| 4 | colour remap + desaturation | 245 |
| 5 | noise | **5** |
| 6 | remanence | 3 |
| 7 | box blur | 0 |
| 8 | zoom blur | 3 |
| 11 | shake | 1 |
| 12 | zoom blur extended | 0 |
| 13 | TAA | 0 |
| 14 | vignette | 66 |
| 15 | fullscreen colour | 29 |
| 16 | chromatic aberration | 58 |

The effects' own tests:
- colour remap: any of the eight curves set (`0x51FA10`); desaturation: `|1 − saturation| > 1/255`;
- noise: `+0x174 > 1/255` (`0x5201C0`). Every settings block has a noise value (0.5 by default), but only 5 switch noise on (`SEWER_RDP_Viv`, `05_LABO_SEWER_Gabarit`, `BPalace_exterior`, `RDP_Scanner`, `09_Test_Menu`), so film grain is almost never visible;
- vignette: a texture set (`0x521F10`). A volume without a texture keeps the previous one (`+0x2D0`).

In the Safe House, the room volume's mask is `0x11` (bloom, colour grade) and the world-wide one's is `0x14000` (vignette, chromatic aberration). Inside the room: bloom and the grade, no grain, no vignette.

The live post object (`view+0xA5A0`, constructed by `0x4B8170` on the post-parameter base `0x487390`) gets the active settings by a full member copy every frame (`0x51BB00`, from `0x480D30`'s settings), so everything, the mask included, comes from one settings block at a time. How the original blends a volume's settings with the world's isn't traced; the engine takes the stronger side's mask.

A world can also carry a **world-wide `.rdp`** in its `.mdf` (reference role `0x10028`: class 40 plus flag `0x10000`; the loader then allocates its own settings object). It replaces the world's settings. The Safe House `_LGT` world's is `MSafeHouseRo_Topo_LGT.rdp`: ambient (38, 38, 38), noise 0.5, vignette `LGT_vignette.tex` with strength 1.3, centre 0.48, width 0.52.

**The PC build's `LGT_vignette.PC.tdt` is blank** (all DXT5 blocks zero, every copy in every archive), so on PC the vignette is a flat ~5% darkening. See deviations.md #1 for what the engine does about it. `vignette_DA.tex` (used by `RDP_FrontGates`) is a real one: black, alpha 0 in the centre up to ~145/255 in the corners.

## Tone mapping: not used in gameplay

`postprocess/hdr_Rendering.fx` ("Trailer HDR" in the engine's feature list) is loaded by `0x485310`, but nothing ever draws its techniques: the handles it stores (`+0xA57C..`) are only referenced by that init function. The deferred lighting has a per-light alternative (`TONEMAP_ON_THE_FLY`, `view+0x264`, exposure `0.72 / adapted luminance` in `PS_HDRI`), off by default. So the PC build runs the post chain on the lit scene as it is, and so does the engine (`ZD_TONEMAP=1` brings back the old Reinhard stand-in for comparison).

What made the scene look too bright without it was gamma: see "Gamma" in lighting.md.

## Post pass order (`postprocess/postprocess_main.fx`)

**chromatic aberration** (how the scene is read) → refraction → TAA → DOF → remanence → box blur → zoom blur → **bloom** (screen blend, plus `bloom.a / 2`) → **lens flare** (screen blend) → **noise** → **desaturation** (`lerp(dot(c, LUM_VECTOR), c, sat)`, `LUM_VECTOR` = 0.299, 0.587, 0.114) → **colour remap** → shake → fullscreen colour → **vignette** (`lerp(c, tex.rgb, saturate((tex.a·y + z)·w))`). Bold = decoded and done by the engine. The pass is the frame's last (`0x4B9120`, which also letterboxes to 16:9); it reads the scene with `UnpackColor`.

## Colour remap

`0x51F2C0` builds 16 samples per channel: `lut[c][i] = clamp(|master(curve_c(i/15))|, 0, 1)` (x accumulated in steps of 0.06666667), stored as 8-bit texels in an L8 (red) and an A8L8 (green, blue) texture. The shader reads them at `(c + 0.5/16) · 15/16` with bilinear filtering (see known-bugs.md).

## Curves (`.crv`, tag `CRV_`, version 5)

Loader `0xB61080`: `u32 version, f32 minx, miny, maxx, maxy, u32 sample count (÷5 before version 5), [v ≥ 3] u32 type, [v ≥ 1] f32 gridx, gridy`, then per sample `{f32 posX, posY, param0, param1, u32 segment type}`, then (type & 2, v > 3) colours. Evaluation (`0xB61450`): x is normalised to the range (wrapping when type & 1), the segment is found by posX, and y is interpolated by segment type (1 linear, 2 quadratic, 3 sine, 4 steps, 5 Bézier via `0xB618F0`, 6 zero), clamped to 0..1 unless type & 8, then scaled to miny..maxy. The engine implements all but Bézier (linear instead); the Safe House curves are all linear.

## Noise

`0x51FD50` fills a 32×32 A8R8G8B8 texture from the engine's LCG (`u = (u·0xF25 + 0x7385) & 0x1FFFF`, byte `((u >> 8) ^ u) % 255`, seed 42): per texel A = a, R = d & a, G = a & c, B = a & b. It's sampled with the point/wrap sampler state (`view+0x1428`, filter 1, made by `0x4823C0`). Every frame `0x51FFE0` picks a new UV scale (1.1–1.2 texels per 32 pixels of the back buffer, × `+0x178`/`+0x17C`) and offset from a random table.

The grain goes in before the desaturation and the colour remap. Steep remap curves multiply it: the Safe House curves are steep between about 0.25 and 0.35, and turn ±6 levels of grain into ±15–22 in the mid-tones of our frames. The engine adds it after the remap by default (deviations.md #3). The strength, texture, tiling, sampler and shader order were all checked against the exe; no option or runtime scale was found.

## Bloom (`0x4BAC30`)

On whenever the effect mask's bit 0 is set (the loader forces the old `+0x4` switch on). The PC build renders it with `USE_RGB10A2` (`0x4B87B0` adds the key when `view+0x268` is set, which the view's constructor `0x475BE0` does), so the buffers hold colour / 4.

1. The scene downscaled by 4 (`PS_Downscale4x4`: four bilinear taps, a 4×4 box), kept by `0x51C570`.
2. Brightpass (`PS_BloomBrightpass`) into a quarter-size target: the max of the centre and its four diagonal neighbours, `a = dot(rgb, LUM_VECTOR)`, then per component `c > f4_Threshold / 4 ? c : 0`. `f4_Threshold` = `+0x40` (plus `lum × 0.25 − 0.25` when `+0x18` auto luminance is on; no shipped settings use it). The non-RGB10A2 variant, `f4_BloomBooster.xxxy × (c − T)`, isn't used on PC.
3. Eight `PS_LogBlur` passes, ping-ponging two quarter-size targets. Each keeps `saturate(1 − w)` of the centre and adds `w / 3` of three taps at `+offset` and `±offset / 2`, with separate weights for rgb (`w`) and alpha (`wa`). With `R` = `+0x90` (6 texels, from the defaults `0x488110`; not in the files), `W` = `+0x50`, `A` = `+0x54`, and the aspect `+0x58` scaling x (or y by its inverse when above 1), passes 0–3 use offsets (−1, −1.5), (−1.5, 1), (1.5, −1), (1, 1.5) × `R` texels and `w` = `W` × (0.5, 2/3, 0.75, 0.8), `wa` = `w × A / 2`. Passes 4–7 repeat them at −0.33 × the offset with `wa` = `w × A`. When `W` > 1 the passes gain (`w` > 1 drops the centre and adds `w` in total).
4. `PS_Main` merges it: `c + b − c·b + b.a / 2`, on the unpacked scene with the packed bloom.

Also in `0x4BAC30`: star glare (`+0xC`, never on in shipped settings; `+0x60`, `+0x64`), feedback into the previous frame's bloom (`+0x14`, 26 settings; not done), and the lens flare pass (below).

The Safe House room volume sets threshold (0, 0, 0, 0.4), `W` 1.6, `A` 1.0, aspect 0.65. With a zero rgb threshold the whole scene is bloomed, and the passes gain about 2.7×, which gives a strong haze. The world-wide settings (bloom off there) have the defaults (0.75, 0.75, 0.75, 0.65), `W` 1.

## Chromatic aberration (effect slot 16)

Strength `s` = `+0x2F4`, the last float of the post block (version > 0x21, read by `0x488A00` on the sub-object at `+0x2F0`). On when `s > 0` (`0x5221D0`). `0x522150` sets `chromaticAberrationParams` = (1 − 0.01s, 1 − 0.02s), and `PS_Main` reads red at the pixel, green at `(uv − 0.5) × x + 0.5` and blue at `(uv − 0.5) × y + 0.5` (bilinear), before anything else. The Safe House's world-wide settings use 0.5 (58 settings have it on).

## Lens flares (`.lns`, component class 83)

An object carries a flare as component class 83 (493 `.lns` files; the Safe House `_LGT` world has `Neon_lensflare_*` and `Lensflare*`). The flares draw inside the bloom pass (`0x4BAC30`), so they need the effect mask's bit 0.

### File (tag `LNS`, version 6 everywhere; loader `0x8342A0`)

After the modifier header:

| Field | Read when | Notes |
|---|---|---|
| `u32` viewport mask | version > 5 | |
| `u32` flags (`+0x28`) | | 2 fade in with distance, 4 fade out with distance, 0x40 take the first visibility at once (cleared after use) |
| `f32` fade in near, far (`+0x2C`, `+0x30`); fade out near, far (`+0x34`, `+0x38`) | version > 1 | metres from the camera |
| `f32` smoothing (`+0x3C`) | version > 2 | how fast the visibility follows the occlusion result, per frame |
| `f32` intensity (`+0x44`, copied to `+0x4C`), then a `.crv` reference | version > 3 | clamped to 0..1 |
| box min, box max (3 floats each) | version > 4 | the occlusion query's box, in object space |
| `u32` element count, then the elements | | |

Each element (0x44 bytes in memory): texture reference (`+0x00`), [version > 3] dirt texture reference (`+0x04`), `u32` flags (`+0x08`), `u32` blend state (`+0x0C`), `f32` size (`+0x10`), [version ≠ 0] second size (`+0x14`), position (`+0x18`), intensity (`+0x20`), [version ≠ 0] `u32` colour (`+0x24`), alpha (`+0x28`), [version ≠ 0] second alpha (`+0x2C`), edge fade (`+0x1C`), [version ≠ 0] aspect, second aspect, `+0x38`, `+0x3C`, [version > 1] rotation in degrees (`+0x40`). Every shipped element uses blend state 14 (SrcAlpha / One).

### Drawing (`0xC13C60`, per flare, per frame)

1. Distance fades: flag 2 multiplies by `saturate((d − in near) / (in far − in near))`, flag 4 by `1 − saturate((d − out near) / (out far − out near))`.
2. Visibility: the occlusion query on the box (`tech_LensFlare_OcclQuery`) gives 1 if any pixel passed. The stored visibility moves toward `query × fades` by the smoothing factor each frame, times the intensity.
3. The light's screen position `l` (0..1, y up); `c = 0.5 − l`, `dist = |c|`.
4. Per element:
   - Its centre is `position × c + 0.5`: −1 sits on the light, 1 is mirrored through the screen centre.
   - Flags 2, 4 and 8 blend size, aspect and alpha toward their second values by `dist`.
   - Flag 0x20 makes the size world-sized: it is divided by `clip w × tan(fovY / 2)`.
   - Flag 1 turns the sprite toward the screen centre.
   - The quad is `size` screen heights tall and `size × aspect` wide.
5. Edge fade: `saturate(edge × (1 − √2 × dist))`, 0 when the light is behind the camera. Alpha = visibility × alpha × edge fade; elements under 1/255 are skipped.
6. Colour: the colour's bytes (the first byte is red) / 255 × intensity. When the view packs its buffers as RGB10A2 (view `+0x268`, with `+0x3E0` clear), which the PC build does, it is also × 0.25.
7. `PS_LensFlare_Render`: sprite × dirt × colour. With `USE_DIRT_TEXTURE`, the dirt texture is sampled at the pixel's screen position (y up, so the image is flipped). Both textures go through the usual sRGB decode for gamma-flagged textures (`0x5A9630`).

`PS_Main` merges the flare buffer after bloom with a screen blend, `c + l − c·l`, on the unpacked scene.

The engine draws into a half-size buffer. It replaces the occlusion query by sampling the depth buffer on a 5×5 grid over the box's screen rectangle: the flare counts as visible if any sample isn't in front of the box's nearest point. A small compute pass updates each flare's visibility on the GPU every frame, eased like the original (known-bugs.md #4).

### Lens dirt

Flares use one dirt texture, `lens_dirt2_D.tex`: 1280×720 DXT1 with the gamma flag. `lens_dirttest_D.tex` exists but nothing references it. `lens_dirt2_D` peaks at 20/255 (99% of texels are at most 4/255), so after the sRGB decode it contributes at most 0.7%, and the PC build shows almost no dirt.

The flares are built for a visible dirt image. Their plain glow and streak elements use intensities of 0.2 to 0.75, while the dirt elements use 1.25 to 16 and are sized up to 10 m. The engine brings it back (deviations.md #3).
