# Baked lighting (lightmaps)

Status: lightmaps are fully decoded (including per-vertex lightmap UVs, from the GPU mesh data). In the Safe House they only cover about 17% of surfaces (mostly props); the rest is lit by real-time lights and an ambient probe cloud. See "How a level is lit".

## How a level is lit (Safe House room)

- **Lightmaps**: 210 of 704 level-art instances. Every lightmap list in the game (52) was checked: the rest have none.
- **Real-time lights**: the `_LGT` world holds about 100 light objects: 42 `SPOT`, 29 `AreaLight`, 8 `OMNI`, 14 `Spec`, 6 `Neon`, plus `selfIllum` objects. Each has a `.lig` component (role 9). The big architecture (walls, floors, ceilings) has no baked lighting at all (no RLI streams, neutral vertex colours), so it's lit by these, through `lighting/deferredLight.fx` with shadow maps (`shadowMap.fx`, `shadowFiltering.fx`).
- **Ambient**: a `PointCloud` light (430 KB) and `Envlight` lights, most likely probes feeding the spherical-harmonics path (`USE_SH`).

`.lig` files start with the same `0xC0DEC0DE` header as `.vii`, then packed fields (colour bytes, floats at unaligned offsets). Sizes: 136-196 bytes, by light type. Not decoded yet.

## The lightmap chain

```
world _LGT layer ──► .lml (tag LML, "lightmap list")
                       entry per visual instance: {u32 .vii key, u16 type (1), u16 width, u16 height, u16 0, u32 .tex key}
                                                                                              │
                                     .tex (TEX_ v19): m_colorScaleAndOffset[0] = RGB scale ◄──┘  offset = [1] (0 in shipped data)
                                       └─► .tdt pixels (usually DXT1)
```

- Lightmap textures are named `k<vii key>_<name>_LM.tex`: one lightmap per visual instance.
- A world's `.mdf` (modifier list, referenced by the world with flags `0x10000001`) references its `.lml`. Safe House room: world `ADD0D640` (`_LGT`) → `MSafeHouseRo_Topo_LGT.mdf` → `MSafeHouse_Topo_LGT.lml` (key `ADD0D6CF`), 2,073 entries. Header: `u32 0xC0DEC0DE, u16 4, u16 5, ...`, entries start at offset 22 and are 16 bytes each. Each entry's `.vii` and `.tex` keys are also in the reference table.
- Per-texture scale examples: wet floor sign (0.033, 0.026, 0.017), plywood wall (0.37, 0.29, 0.16).

## How the shader uses it

`Shaders/lighting/precompLighting.fxh`, `USE_LIGHTMAP` path:

```hlsl
half4 Lightmap1 = tex2D(OPQ_samp_LightMap, uv2);          // sampler 9
precomp.rgb = Lightmap1.rgb * PS_LMScale.rgb + PS_LMOffset.rgb;
precomp.a   = Lightmap1.a;                                  // mask for dynamic shadows
```

`PS_LMScale` / `PS_LMOffset` are the `.tex` file's `m_colorScaleAndOffset`. Lightmaps "already contain the ambient term". The precomputed light goes into the G-buffer packed by `MAX_RGB10A2_RANGE` (= 4, `postprocess/hdr.fxh`), is multiplied with albedo in the deferred lighting, and the HDR result is exposed with eye adaptation (`color *= MIDDLE_GRAY (0.72) / adaptedLum`) and tone-mapped (`LUM_WHITE` = 1.5) in `postprocess/hdr_Rendering.fx`.

Objects without a lightmap use spherical harmonics (`USE_SH`, `PS_SHData`) or per-vertex RLI streams; not decoded yet.

## Lightmap UVs: the GPU vertex data

Decoded. Each `.geo` ends with GPU data (parser: [tools/zombi/geo_gpu.py](../../tools/zombi/geo_gpu.py); engine: `k3d/visual.cpp`), stored **big-endian** (Wii U layout; the PC loader byte-swaps it for mesh version > 46):

- Vertex buffer (`0x4A1950`): marker `0xC0DE0002`, 4 × u32, raw vertices.
- Index block (`0x4A1280`, marker version 6): groups `{index count, first index, triangle count, material (0xFFFFFFFF = element's), u32}` and two parallel u16 buffers (`0x4A1070`: marker, count, size, restart, vertex count, data). Buffer 0 indexes the GPU vertices; buffer 1 is unknown.
- `u32` vertex format ID, a `u16`-per-vertex table (unknown), `u32`, then a type-1 bounding volume (`0xB72400`: version, flags, version, `getCenterPriv()`, `getHalfVectPriv()`).

The vertex format ID is a component bitmask. The layout comes from the engine's vertex format builder (`0x4C51F0`) and its type table (`0x5BA940`, engine type → `D3DDECLTYPE`); engine usage = D3D usage + 1:

| Bit | Element | Type |
|---|---|---|
| `0x1` | position | `SHORT4` when `(id & 0x4800) == 0x4800`, else `FLOAT3` |
| `0x2` | texcoord 0 | `FLOAT16_2` when `id & 0x800`, else `FLOAT2` |
| `0x4` | texcoord 1 (**lightmap**) | same |
| `0x8`, `0x8000` | colour 0, colour 1 | `UBYTE4N` |
| `0x10` | normal | `UBYTE4N`: bytes 0,1,2 → (b − 127.5) / 127.5 |
| `0x20` | tangent | `UBYTE4N` |
| `0x40` | blend weights/indices | not handled yet |

`0xC83F` (99% of meshes) is 32 bytes: position, uv0, uv1, colour 0, colour 1, normal, tangent.

`SHORT4` positions are compressed; `Shaders/system/system.fxh` (`uncompressPos`):

```hlsl
float scale = p.w * VS_CompressedPosParam.w;
p.xyz = p.xyz * scale + VS_CompressedPosParam.xyz;
```

`VS_CompressedPosParam` is (bounding volume centre, max(half extents) / 32767²). Checked across the game: decoded positions match the CPU points within 0.1% of the mesh size in 10,415 meshes (the ~150 exceptions are gore/VFX pieces), and the wet floor sign's surface area matches exactly.
