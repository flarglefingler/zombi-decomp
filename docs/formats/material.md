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
- `u32, u32, string (u32 length + bytes), u32 sub-material key (.mat), u32`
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

Loader `0x4F0530`. `u32 version, u32 flags (+0x74)`, then texture keys interleaved with parameters at class-data offsets **8** (member `+0xF0`), **36** (`+0x10C`), **44** (`+0x128`) and **88** (`+0x144`), plus a fifth one (`+0x114`) after a variable-size block (`0x4ED1E0`).

- Offset 8 is the diffuse (with alpha). The evidence is names only: `_DA`/`_D`/`_DAT` on 206 of 210 non-empty keys. The sampler binding code (`0x49AB40`, shared with BasicOpaque) isn't traced yet.
- Offset 44 is always an `_ENC` texture, offset 88 is always a normal map (`_NM`), and offset 36 is always empty.
- Every key sits at an offset its reference table lists.
- `crackDirt.fx` is a blended decal written after the G-buffer: blend = texture alpha × vertex alpha × `f4_Alpha.w` × distance fade (plus optional noise).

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
