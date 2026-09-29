# Render settings and post-processing

Status: render settings are read through the post-process object, and every world and `.rdp` in the game checks out against its reference table. Render-parameter volumes, the colour remap (with `.crv` curves), desaturation and noise are implemented. Still to do: bloom, stars, lens flares (and their dirt texture), the vignette's runtime texture, DOF and the other effects.

## Where the settings come from

- Every world has a render-settings block in section 1, after its four editor views (read by `0x48A200`; see [lighting.md](lighting.md) for the lighting and HDR parts).
- **Render-parameter volumes** (`.rdp`, tag `RDP`, 479 in the game) override them. An object carries one as component class 40 (constructor `0x746EE0`, load callback `0x7ABCA0`). The file is the 18-byte modifier header, the same render-settings block (`0x48A200` again), then, for modifier version > 1, `po_New->m_boxNear` and `po_New->m_boxFar` (3 floats each, the last 24 bytes). The boxes are in the object's local space, so its transform scales them.
- The Safe House room's volume is `rdp_MSafeHouseRo.obj` in the `_LGT` world. Its boxes span about 74 × 77 × 21 m (object scale 13.2 × 1.65 × 5.3). Its settings: ambient black, light factor 0.5, colour remap with the `New_MSafeHouse_R/G/B/RGB.crv` curves, saturation 0.55, noise 0.5.
- The engine blends the strongest volume at the camera into the world's settings, by how far inside the inner/outer boxes the camera is. The original's blending (two remap curve sets and a factor, `+0x12C`) isn't traced yet.
- `WOR_RenderParamWorldChange` (a script function) switches which world's settings are active; `0x480D30` returns them.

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

When each effect is on (the effects' own tests):
- colour remap: any of the eight curves set (`0x51FA10`);
- desaturation: `|1 − saturation| > 1/255`;
- noise: `+0x174 > 1/255` (`0x5201C0`); the worlds default to 0.5, so grain is on everywhere;
- vignette: a texture set (`0x521F10`). A volume without a texture keeps the previous one (`+0x2D0`), so the world-wide vignette survives inside grading volumes.

A world can also carry a **world-wide `.rdp`** in its `.mdf` (reference role `0x10028`: class 40 plus flag `0x10000`; the loader then allocates its own settings object). It replaces the world's settings. The Safe House `_LGT` world's is `MSafeHouseRo_Topo_LGT.rdp`: ambient (38, 38, 38), noise 0.5, vignette `LGT_vignette.tex` with strength 1.3, centre 0.48, width 0.52.

**The PC build's `LGT_vignette.PC.tdt` is blank** (all DXT5 blocks zero, every copy in every archive), so on PC the vignette is a flat ~5% darkening. See deviations.md #1 for what the engine does about it. `vignette_DA.tex` (used by `RDP_FrontGates`) is a real one: black, alpha 0 in the centre up to ~145/255 in the corners.

## Post pass order (`postprocess/postprocess_main.fx`, after tone mapping)

refraction → TAA → DOF → remanence → box blur → zoom blur → **bloom** (screen blend, plus `bloom.a / 2`) → lens flare (screen blend) → **noise** → **desaturation** (`lerp(dot(c, LUM_VECTOR), c, sat)`, `LUM_VECTOR` = 0.299, 0.587, 0.114) → **colour remap** → shake → fullscreen colour → **vignette** (`lerp(c, tex.rgb, saturate((tex.a·y + z)·w))`). Bold = decoded; the engine does noise, desaturation, colour remap and vignette. The pass is the frame's last (`0x4B9120`, which also letterboxes to 16:9); it reads the scene with `UnpackColor`.

## Colour remap

`0x51F2C0` builds 16 samples per channel: `lut[c][i] = clamp(|master(curve_c(i/15))|, 0, 1)` (x accumulated in steps of 0.06666667), stored as 8-bit texels in an L8 (red) and an A8L8 (green, blue) texture. The shader reads them at `(c + 0.5/16) · 15/16` with bilinear filtering (see known-bugs.md).

## Curves (`.crv`, tag `CRV_`, version 5)

Loader `0xB61080`: `u32 version, f32 minx, miny, maxx, maxy, u32 sample count (÷5 before version 5), [v ≥ 3] u32 type, [v ≥ 1] f32 gridx, gridy`, then per sample `{f32 posX, posY, param0, param1, u32 segment type}`, then (type & 2, v > 3) colours. Evaluation (`0xB61450`): x is normalised to the range (wrapping when type & 1), the segment is found by posX, and y is interpolated by segment type (1 linear, 2 quadratic, 3 sine, 4 steps, 5 Bézier via `0xB618F0`, 6 zero), clamped to 0..1 unless type & 8, then scaled to miny..maxy. The engine implements all but Bézier (linear instead); the Safe House curves are all linear.

## Noise

`0x51FD50` fills a 32×32 A8R8G8B8 texture from the engine's LCG (`u = (u·0xF25 + 0x7385) & 0x1FFFF`, byte `((u >> 8) ^ u) % 255`, seed 42): per texel A = a, R = d & a, G = a & c, B = a & b. It's sampled with the point/wrap sampler state (`view+0x1428`, filter 1, made by `0x4823C0`). Every frame `0x51FFE0` picks a new UV scale (1.1–1.2 texels per 32 pixels of the back buffer, × `+0x178`/`+0x17C`) and offset from a random table.

The grain goes in before the desaturation and the colour remap. Steep remap curves multiply it: the Safe House curves are steep between about 0.25 and 0.35, and turn ±6 levels of grain into ±15–22 in the mid-tones of our frames. The engine adds it after the remap by default (deviations.md #3). The strength, texture, tiling, sampler and shader order were all checked against the exe; no option or runtime scale was found.

## Lens flares (not done)

Component class 83 on light objects references `.lns` files (493 in the game; the Safe House `_LGT` world has `Neon_lensflare_*` and `Lensflare_*`). `lighting/lensFlare.fx` draws each flare as a screen-space sprite and, with `USE_DIRT_TEXTURE`, multiplies it by a dirt texture sampled in screen space; that's where the lens dirt comes from.
