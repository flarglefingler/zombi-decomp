# Baked lighting (lightmaps)

Status: most of the chain is decoded; the per-vertex lightmap UVs aren't reliably reachable yet (see "Open problem").

## The chain

```
world _LGT layer ──► .lml (tag LML, "lightmap list")
                       entry per visual instance: {u32 .vii key, u16 type (1), u16 width, u16 height, u16 0, u32 .tex key}
                                                                                              │
                                     .tex (TEX_ v19): m_colorScaleAndOffset[0] = RGB scale ◄──┘  offset = [1] (0 in shipped data)
                                       └─► .tdt pixels (usually DXT1)
```

- Lightmap textures are named `k<vii key>_<name>_LM.tex`: one lightmap per visual instance.
- Safe House room: `MSafeHouse_Topo_LGT.lml` (key `ADD0D6CF`) in the LGT world archive, 2,073 entries. Header: `u32 0xC0DEC0DE, u16 4, u16 5, ...`, entries start at offset 22 and are 16 bytes each. Each entry's `.vii` and `.tex` keys are also in the reference table.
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

Each `.geo` ends with GPU data (parser: [tools/zombi/geo_gpu.py](../../tools/zombi/geo_gpu.py)), stored **big-endian** (Wii U layout; the PC loader byte-swaps it for mesh version > 46):

- Vertex buffer: marker `0xC0DE0002`, 4 × u32 0, raw vertices. 99% of meshes use declaration `0xC83F` with 32-byte vertices:
  - bytes 0-7: 4 × s16: component 2 is always ±32767, so this is an encoded normal/tangent frame, **not positions**
  - bytes 8-11: 2 × half: diffuse UV (matches the CPU UV set exactly)
  - bytes 12-15: 2 × half: **lightmap UV** (range 0-1, matches the CPU second UV set)
  - bytes 16-23: constant `0x80` bytes in the samples checked
  - bytes 24-31: biased bytes, looks like normal + tangent
  - other declarations: `0x811` (16 bytes, 40 meshes), `0xC83D` (28 bytes, 17), `0x801` (12 bytes, 11)
- Index block (marker version 6): per group `{index count, first, triangle count, material, u32}`, then two parallel u16 buffers (big-endian), each with a header `{marker, count, size, restart 0xFFFFFFFF, vertex count}`. Buffer 0 indexes GPU vertices. Buffer 1's meaning is unclear (its values fit the point count in 85% of meshes).
- Then `u32` declaration ID, and a `u16` per GPU vertex table with values over the CPU points (`+0xD0`, `+0xD4`), whose meaning is also unclear.
- Then a 36-byte bounding box object (center, half extents), render flags, the `.mat` key (the `.geo` reference-table offset points here), and a size-prefixed blob (probably collision).

Checked: in 10,022 of 10,505 meshes with 32-byte vertices, the GPU triangles have exactly the same UV triples as the CPU triangles, so they're the same triangles, reordered. That's not enough to transfer lightmap UVs, though. 59% of triangles share their UV triple with another triangle (tiling textures), and 53% of triangles would be ambiguous.

## Open problem

The GPU vertex buffer has no positions, and neither candidate index/table reproduces the geometry. Next step: decode the vertex declaration objects (`DAT_00D93CA0` +0xC, virtual +4 by ID; conversion via `FUN_004A0FE0` → declaration virtual 0). The ID looks like a component bitmask, and the declaration should say where each element, including position, comes from.
