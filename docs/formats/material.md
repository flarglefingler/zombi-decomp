# Materials and textures: .mat, .mta, .tex, .tdt

```
.geo ──► .mat ─── element material ID picks one ──► .mta ──► class data ──► texture slots ──► .tex ──► .tdt
```

Parsers: [material.py](../../tools/zombi/material.py) and [texture.py](../../tools/zombi/texture.py).

## Reference table offsets

For these types (and `.geo`, `.vii`, `.wor`), a reference's third field is the **byte offset in section 1 where the referenced key is stored inline**. Examples: `.mat` 8, `.tex` 83 (`0x53`). `.obj` is the exception: there, the same field is a component class ID.

## .mat (tag `MAT_`, v4)

Loader: `zd_MAT_Load` (`0x54B2B0`).

`u16 flags, u16 0xFFFF, u16 version (4), u16 count, u32 .mta key[count]`

A mesh element uses entry `element.index` (the element's `u16` at +4). This is 3ds Max-style multi/sub-object: the index isn't the element's position, and lists often have more entries than the mesh uses.

## .mta (tag `MTA`, v3, inner version 6)

Loader: `zd_MTA_Load` (`0x54CAF0`). All 3,945 in the game are version 6.

`u32 version, u16, f32 (1.0), u32, u32, u32, u16 layer count`, then per layer:

- `char[0x40]` class name, instantiated as `K3D_material_<name>` from a class registry. `K3D_material_BasicTransparent` is hard-renamed to `PixelLitTransparency`.
- `u32 flags, u32, string (u32 length + bytes), u32 sub-material key (.mat), u32`. Flags bit 0 marks the layer **inactive**: `0x4D3DE0` sets the draw's `+0xF` bit 0 to its inverse and the draw loop `0x5A6580` skips it; scripts switch layers with `MAT_ActivateMaterialMask`. 62 materials have layer 0 inactive (a few skies, `Gl_Gl_LoU_Glass`, some ceilings, VFX overlays). The engine only uses the flag to pick a sky layer so far.
- class data, read by the class's virtual `Load` (vtable +100)

Classes in use (count of `.mta` files by base layer):

| Class | Count | Load | Shader |
|---|---|---|---|
| BasicRabbids | 2,734 | `0x500400` | `rabbids/basic.fx` |
| SplashRabbids | 861 | `0x5028F0` | `rabbids/SfxMat.fx` |
| CrackDirt | 219 | `0x4F0530` | `material/crackDirt.fx` |
| BasicOpaque | 55 | `0x49B100` | `material/basicOpaque.fx` |
| others (11 classes) | 76 | | |

### BasicRabbids class data (version 17-19 shipped)

`u32 version, u32 flags (+0x50)`, then 5 texture slots of 28 bytes: `{u32 texture key, 4 × u32, u32, u32}`, then `u32 transparency (+0x58)`, then version-gated fields (not parsed yet).

Each slot is `{u32 texture key, f32 colour[4], f32 intensity (v ≥ 6), u32 enabled}`; a slot is used only when both its key and its flag are non-zero.

After the transparency, versions 17-19 (all shipped) continue with, in order: `u32 RGBAO mode (+0x5C)`, 4 × f32 at `+0xF0`, a 20-byte block (`0x515A90`: vec4 + u32, at `+0x100`), 4 × f32 at `+0x104`, and from version 19 `f32 alpha threshold (+0x60)`. Defaults (constructor `0x4FFBB0`): `+0xF0` (1, 4, 0.5, 0), `+0x104` (1, 1, 1, 1), threshold 0.5. Every shipped BasicRabbids material ends exactly there, so multi-layer materials can be followed to their next layer (96 have 2 or 3 layers).

The shader-key builder (`0x4FFDC0`) turns these into defines and `PS_MatConst`:

- `f4_Diffuse1Multiplier` = slot 0's colour × its intensity.
- `f4_RimParams` = (`+0xF4` rim power, `+0xF0` rim mul, `+0xF8` normal tweening, `+0xFC` × 0.25 cubemap specular intensity).
- `f4_AlphaThreshold` = (`+0x60`, 0, 0, 0).
- Slot 3 (sampler 8, RGBAO) by mode `+0x5C`: 1 `USE_AO`, 2 `USE_SELFILLUM`, 3 both.
- Flags `+0x50`:

| Bit | Define |
|---|---|
| `0x1` | `USE_INSTANCECOLOR` |
| `0x8000` | `USE_INSTANCECOLOR2` (instead of the above) |
| `0x40` | `USE_ALPHATEST`, plus `DXT1_ALPHATEST` for DXT1 diffuse maps |
| `0x80`, `0x100` | `DO_DIFFUSE_LIGHTING`, `DO_SPECULAR_LIGHTING` (forward pass) |
| `0x800` | `USE_UV2DETAILS`: the RGBAO map uses the second UV set |
| `0x1000` | `USE_RIM` |
| `0x2000` | `USE_RIM_VERTEX_NORMAL` |

The normal map in slot 1 sets `USE_BUMP_TEXTURE`, plus `USE_NORMALMAP_BC5` for BC5 maps. Slot 2 sets `USE_UV1_PARAMS`.

Slot meaning = the shader's sampler registers (`rabbids/basic.fx`): **0 `samp_DiffuseMap`**, 1 `samp_NormalMap`, 2 `samp_UV1ParamsMap` (the `_ENC` textures: r specular intensity, g specular power / 100, b cubemap blur, a vertex colour blend). Slot 3 holds `_RGBAO` / `_AO` / `_SI` maps (sampler 8, `samp_RGBAO`); slot 4 is rarely used.

Checked: for every BasicRabbids and SplashRabbids material in the game, each non-empty slot key sits at an offset its reference table lists (7,322 of 7,322). Empty slots hold 0.

### SplashRabbids class data (version 18 shipped)

`u32 version, u32 flags (+0x58)`, then 5 slots of 24 bytes `{u32 texture key, 5 × u32}` (2 slots before v7, 3 before v13), then 4 × `{u32 key, u32}` (callback `0xB619F0`), `u32 (+0x60)`, ...

### CrackDirt class data (version 10 shipped, all 219)

Loader `0x4F0530`; the draw setup `0x4EFF50` turns the fields into `crackDirt.fx` defines and constants. Read order (members in parentheses), for version ≥ 7:

| Field | Use |
|---|---|
| u32 version, u32 flags (`+0x74`) | flags ≠ 0: `USE_UV2DETAILS` |
| diffuse slot: u32 key (`+0xF0`), u32 enable (`+0xF4`), f32 colour **w, z, y, x** (`+0x104`..`+0xF8`), f32 intensity (`+0x108`) | sampler 3; `USE_DIFFUSE`, plus `DXT1_DIFFUSE` for DXT1; `f4_Diffuse` = colour × intensity |
| mask slot: u32 key (`+0x10C`), u32 enable (`+0x110`) | sampler 5, `USE_MASK` (no shipped material has the texture) |
| specular slot: u32 key (`+0x128`), u32 enable (`+0x12C`), 4 × f32 colour, u32 (`+0x140`) | sampler 4 (an `_ENC` map), `USE_SPECULAR` |
| 4 × f32 (`+0x16C`..`+0x160`) | |
| bump slot: u32 key (`+0x144`), u32 enable (`+0x148`) | sampler 0 (an `_NM` map), `USE_BUMP`, plus `USE_NORMALMAP_BC5` for BC5 |
| version > 7: 5 × f32 (`+0x158`, `+0x154`, `+0x14C`, `+0x150`, `+0x15C`) | |
| f32 alpha (`+0x184`) | `f4_Alpha.w` |
| 2 × u32 (`+0x190`, `+0x194`) | |
| u32 blend mode (`+0x198`) | 0 alpha blend, 5 additive, 0xB multiply (+ `UNBIAS_ALBEDO`) |
| f32 fade near, far (`+0x170`, `+0x174`) | `f4_FadeNearFar_Env` = (−1 / (far² − near²), far² / (far² − near²)), on clip w; near is clamped to far − 0.001 |
| UV modifiers (`0x4ED1E0`): u32 version; if > 5: 3 × u8, u8 count, then per modifier a class name (u32 length + string) and its data | `K3D_UVModifier_Scale` (Load `0x549D00`): 8-byte base, u32 version, f32 scale u, v, [v > 1] 2 × f32, [v > 2] u32 |
| version > 8: 3 × f32 (`+0x178`..`+0x180`) | |
| version > 9: f32 hardness centre (`+0x188`), half-width (`+0x18C`), noise UV scale (`+0x11C`), noise slot (u32 key `+0x114`, u32 enable `+0x118`), f32 noise strength (`+0x120`), offset (`+0x124`) | `f4_Specular` = (−1, c − w, c + w, noise scale); `f4_Alpha.xy` = (offset, strength); sampler 6, `USE_NOISE` (no shipped texture) |

Every shipped CrackDirt material reads exactly to its end (3 have a Scale modifier), so later layers can be read too. A slot is on when its key and enable flag are both set.

`crackDirt.fx` (`tech_CrackDirt_GM`) is a **G-buffer decal**, drawn after the opaque geometry. Blend = `f4_Alpha.w` × vertex alpha × 255/128 × saturate(fade) × diffuse alpha, then `smoothstep(f4_Specular.y, f4_Specular.z, blend)`. It blends three things: the albedo (diffuse × `f4_Diffuse` × vertex colour × 255/128), the light params (blend × specular map) and the normal. It leaves the precomputed lighting alone, so a decal is lit like the surface under it, and it draws nothing where there's no surface.

Vertex alpha is the artists' paint mask: large dirt and debris planes are painted in with it. For example, `LT_Floor01Etage01_dirt02` (a 19 × 23 m `debris_base_DA` plane) has vertex alpha 0–0.36 and belongs on the floor of the room outside the Safe House, in `MSafeHouse_Topo_LA`.

Blend states (`0x4EF9A0`): SrcAlpha/InvSrcAlpha, SrcAlpha/One (mode 5), Zero/SrcColor (mode 0xB). Only the targets the decal has textures for are written, RGB only. The engine's exact write-mask bits (`0x700` is always on, `0x7000` with a diffuse) don't map cleanly onto the three outputs. The engine writes the albedo when there's a diffuse, the light params when there's a specular map and the normal when there's a bump map.

### SkyMat class data (version 9 shipped, all 10)

`K3D_material_SkyMat` ("Sky material for Deferred Shading"): Load `0x4D7A00`, params reader `0x4D6EB0` (shared with the render settings' unused "Dynamic Sky" block), defaults `0x4D5F90`, constants `0x4D6740`, shader key `0x4D6C20`, shader `material/skyMat.fx`. Top-level colours are stored reversed (w, z, y, x).

| Read when | Field | Offset | Default |
|---|---|---|---|
| | `u32` class version | | |
| v > 2, [v > 5] `u32` params version `pv` | colour up, colour down, sun colour, halo colour (4 floats each) | `+0x50`, `+0x60`, `+0x80`, `+0x90` | (0.51, 0.56, 1.0), (0.9, 0.9, 0.9), (1, 0.95, 0.44), (1, 0.93, 0.65) |
| | sun power, halo power, sun intensity, halo intensity | `+0xA0..+0xAC` | 200, 3, 1, 0.28 |
| | gradient slope low, high; sun hardness | `+0xB0`, `+0xB4`, `+0xB8` | −0.3, 0.45, 0 |
| | back colour, back power | `+0x70`, `+0xBC` | (1, 1, 1, 1), 1 |
| pv ≥ 7: 4 layers, pv = 6: 2 | per layer: scroll speed u, v; two scales (unused); colour rgba | `+0xC0 + 0x20i` | 0, 0; 1, 1; (1, 1, 1, 1) |
| pv > 7 | `u32` sun and halo enable, `u32` back colour enable | `+0x164`, `+0x160` | 0, 0 |
| v > 5 | 4 × {`u32` texture, `u32` enable} | `+0x190`, `+0x180` | |
| v < 9 | layer 0 colour alpha forced to 0 | | |

The dome is unlit: a gradient `lerp(down, up, 1 − (1 − s²)³)` with `s = saturate(d.z · 1/(hi − lo) − lo/(hi − lo))` on the direction `d` of the object-space position, optionally tinted away from the sun (back colour), with a halo and a sun disc; texture layer 0, when on, replaces it with `tex.rgb × colour.rgb × vertex colour × (1 + tex.a × colour.a)`, and layers 1–3 blend over by their alpha. Vertex colour 0 isn't doubled here. The shipped skies use only the gradient (`Mat_CloudSky`, Gas Station) or layer 0; none enable the sun, halo, back colour or other layers, the scroll never advances (only the unused Dynamic Sky moves it), and the sun direction would come from the view's type-9 light. The sky renderer (`view+0x2F18`, pass bit `0x20000`) draws them after the deferred lights and the fog, before the transparent draws: opaque, depth test less-equal, no depth writes, packed like the scene. Depth stays cleared under the sky, so the bloom depth fog reads 0 there.

Shipped: `Wa_Overcast` (Brick Lane; on RavensFlat and FrontMissions the SkyMat layer is inactive and a SplashRabbids layer with the same texture is drawn), `Mat_CloudSkyFoggy` (Thames, Nursery, Buckingham, where a BasicRabbids layer 0 is inactive), `Mat_SkyNightBrightCloud` (Church), `Mat_CloudSky` (Gas Station), and two level-design test ones. The engine draws the SplashRabbids-only domes with their SkyMat layer until SplashRabbids is implemented.

### Alpha, from the shader-key builders

| Class | Alpha test (`USE_ALPHATEST`) | Alpha blend (`USE_ALPHABLEND`) |
|---|---|---|
| BasicRabbids (`0x4FFDC0`) | flags & `0x40`; adds `DXT1_ALPHATEST` when the diffuse is DXT1 | transparency field (+0x58) ≠ 0: forward pass instead of the G-buffer |
| SplashRabbids (`0x503250`, `0x501F4E`) | flags & `0x40` | always |
| CrackDirt (`crackDirt.fx`) | no | always (decal) |

The alpha test threshold is `f4_AlphaThreshold` in the shader. Which material field feeds it isn't decoded yet, so the exporter uses 0.5.

## .tex (tag `TEX_`, v19)

Loader: `zd_TEX_Load` (`0x54E8E0`) + `zd_TEX_LoadImageDesc` (`0x54E730`).

`u32 flags, u8, u8, u16 width, u16 height, u8 format, u8, 2 skipped bytes, u8, u8, u32 optional key, u32, u16`, 20 skipped bytes, optional blocks by flag (bit `0x1`: 5 bytes, bit `0x8`: animated texture, bit `0x1000000`: 8 bytes), `m_colorScaleAndOffset[0..1]` (16 bytes each), then **`u32 .tdt key`** (+0x10). The pixels are streamed in later.

## .tdt (tag `TDT_`)

Layout worked out from all 25,306 files; it matches the `.tex` descriptions:

`u32 2, u8 format, u8 mip count, u16 0, u8 format, u8 kind (1 = 2D, 6 = cube), u16 width, u16 height`, level 0 pixels, then per smaller level `u16 width, u16 height, pixels`.

Formats (`zd_K3D_FormatToD3D`, `0x5BAA60`):

| Code | Direct3D 9 | Files |
|---|---|---|
| 0 | A8R8G8B8 | 4 |
| 9 | DXT1 | 22,634 |
| 10 | DXT3 | 2 |
| 11 | DXT5 | 2,043 |
| 18 | L8 | 3 |
| 19 | A8L8 | 2 |
| 31 | DXT1, or ATI1 (BC4) when supported | 25 |
| 32 | DXT5, or ATI2 (BC5) when supported; normal maps (`USE_NORMALMAP_BC5`) | 440 |

`0x5A09C8` picks the caps-dependent formats: it defaults to DXT1/DXT5, checks the GPU vendor (AMD `0x1002`, NVIDIA `0x10DE`, Intel `0x8086`) and calls `CheckDeviceFormat` for ATI1/ATI2.

25,153 textures parse exactly. The 151 cube maps (kind 6) aren't handled yet.
