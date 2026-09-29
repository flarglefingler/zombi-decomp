# Visuals: .vii, .geo, .lod

How an object gets its mesh:

```
.obj ── component role 3 ──► .vii (VIS v40)          visual instance: draw settings for one placement
                              └─► .geo (VISU, type 1)  mesh, shared by every instance that uses it
                                   └─► .mat            material
                              or  ► .lod (VISU, type 2) list of detail levels, lod0 first, each a .geo
```

Class names in parentheses come from the Just Dance 4 Wii ELF (see [recon](../recon.md#just-dance-4-wii-elf)).

## .vii (tag `VIS`, version 40)

Loader: `zd_VIS_LoadCallback` (`0x7DCEB0`), JD4's `VIS::p_Callback_LoadVIS`. Fields by label, in read order:

`fileDrawMask` → mesh ref (loaded with `zd_VISU_LoadCallback`) → material ref (loaded with `0x54B4B0`) → `u8_ZList` → `po_New->getVisualInstance().mu8_LightMask` → `po_New->mu8_PostRenderMask` → `lightmapGroup` → `po_New->mu32_ColorObject` → 2-3 × `f32_Value` → `viewportVisibilityFlags` → `u32_LightmapVersion` → `f32_Value` → `po_New->mf32_LMMul` → `po_New->mu32_SpecFlags` → `useSortingPlane` (+ `sortingPlane.t_RelativePos`, `t_Normal`, `u8_Priority`) → `sdw` (+ shadow block) → `instanceFlags` → `mu32_EditorDrawFlags` → `extra` (vec3) → `instanceColor` → 2 × `color` → lightmap/probe data...

Not parsed yet. For drawing, only the mesh reference is needed so far, and it's also the first entry in the `.vii`'s reference table.

## .geo (tag `VISU`)

Loader: `zd_VISU_LoadCallback` (`0x54ABC0`), JD4's `K3D_visual::p_Callback_LoadVisual`.

| Section 1 offset | Field |
|---|---|
| 0x00 | u32 visual type: 1 = mesh (`K3D_geometric`), 2 = LOD set (`.lod`) |
| 0x04 | u16 `visual->mu16_VISFlags` |
| 0x06 | 0x28 bytes, bounding volume |
| 0x2E | mesh data, read by the type's virtual `Load` |

### Mesh (`zd_K3D_geometric_Load`, `0x528190`)

Parser: [tools/zombi/geo.py](../../tools/zombi/geo.py). It parses all 10,843 unique meshes in the game (4.6 million triangles), and every index stays in range.

- `u32 0xC0DEC0DE`, `u32 version` (47 in shipped data)
- 7 counts: points, normals, tangents, binormals, colors, UV set 1, UV set 2
- `u32` elements, `u32` extra streams, `u32` flags
- Pools in that order: points / normals / tangents / binormals as `f32×3`, colors as `u32`, UVs as `f32×2`
- Per element: `u16` index, `u16`, `u16` flags, `u32` triangle count, `elementName` (u32 length + bytes), then triangles as **15 × u16**: five index triplets into points, UV1, normals, tangents and binormals. Each attribute has its own index, like Wavefront OBJ. Then 18 bytes per triangle that the engine skips on PC, plus optional per-triangle blocks controlled by the element flags (`0x80`: 1 byte, `0x20`: 6 bytes) and mesh flag `0x4000` (12 bytes).
- Extra streams: `{u32 has_type, [u32 type], 0x20 bytes, u32 per point, u32, u32}`. These are probably baked per-vertex lighting (JD4 has `VIS_RLIFactorSet`). Types seen: 0 (2,187), 255 (807), 1 (108).
- After that come the GPU buffers and more (normal blend params, per-element tables, a `loadFromBuffer` block), then a sub-object with its own virtual `Load` (`+100`). Not parsed yet. The engine keeps the CPU pools in memory only when the mesh flags have bit `0x08` or `0x10` set, and skips over them otherwise. They're always in the file, though, and they're what the exporter uses.

The points, normals, tangents and binormals checked so far are consistent: the three direction pools are all unit length.

## Transforms, for placing meshes

Use the object's `_data.getTransform()`. Its first three rows are the local X/Y/Z axes including scale, so world = x·row0 + y·row1 + z·row2 + translation. `_data.getRotation()` is the same without scale. The `u32` at +0x8C is 1 exactly when the object is scaled.

## Tools

- `tools/export_glb.py <depot> out/x.glb <world key>...` exports a world's meshes as glTF (opens in Blender).
- `tools/glb_viewer.py out/x.glb out/x.html` wraps that file in a browser viewer.
