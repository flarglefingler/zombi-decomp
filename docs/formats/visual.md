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

Parser: `parseVisualInstance` in `engine/src/k3d/visual.cpp`. All 27,446 `.vii` files in the game are version 40 and read exactly to their end. Layout for version 40 (section 1 offsets):

| Offset | Field |
|---|---|
| 0x00 | 18-byte file header (`C0DEC0DE`, the same as a modifier's) |
| 0x12 | u32 `fileDrawMask` |
| 0x16 | u32 visual key (`.geo`/`.lod`) |
| 0x1A | u32 material list key (`.mat`); 0 in the files looked at |
| 0x1E | u8 `u8_ZList`, u8 `mu8_LightMask` (`+0x90`), u8 `mu8_PostRenderMask`, u8 `lightmapGroup` (`+0x10D`) |
| 0x22 | u32 `mu32_ColorObject`, 3 × f32 (`+0xA4`, `+0xA8`, `+0xAC`), u32 `viewportVisibilityFlags` (`+0x88`) |
| 0x36 | u32 `u32_LightmapVersion` (+ f32 if non-zero), f32, u32 `mf32_LMMul`, u32 `mu32_SpecFlags` |
| | u32 `useSortingPlane` (+ vec3 position, vec3 normal, u8 priority), u32 `sdw` (+ a versioned shadow block); both 0 in every file |
| | u32 `instanceFlags` (`+0xC`; `& 0xFF142FF7` when any of `0xEBD008` is set), u32 `mu32_EditorDrawFlags` |
| | vec3 `extra` (`+0xD8`), u32 **`instanceColor`** (`+0xE4`), 2 × u32 `color` (`+0xE8`, `+0xEC`) |
| | u32 `extensionCount` + extensions; 0 in every file |

**Instance colour.** `instanceColor` is RGBA bytes (low byte red, like light colours). It reaches the shader as `VS_Object_param.f4_ExtraColor`, and `extra` as `f3_ExtraParam`. A BasicRabbids material with flag `0x1` (`USE_INSTANCECOLOR`) multiplies its vertex colour by the instance colour; with flag `0x8000` (`USE_INSTANCECOLOR2`) it multiplies the vertex colour's RGB by `extra` instead (`VS_ComputeVertexColor`). The vertex colour then scales the albedo by `lerp(1, colour, UV1ParamsMap.a)`. This is how one greyscale texture takes many colours: 9,049 placements (a third) have a non-white instance colour. For example, the Safe House office carpet (`CarpetFloor.mta`, flag `0x1`) is a light grey texture that `LT_Floor01Travel.vii` tints (0.30, 0.46, 0.50). The float conversion (÷ 255, byte order) is inferred from the data and the retail look; the constant upload isn't traced yet.

**Vertex colour.** Meshes whose vertex format has colour 0 (bit `0x8`, nearly all of them) get `USE_RLI1` (`0x4D4070`). BasicRabbids uses colour 0 × 2; CrackDirt uses colour 0 × 255/128. Colour 0 is (128, 128, 128, 128) on most meshes, which makes both neutral.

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
- After that come the GPU buffers and more (normal blend params, per-element tables, a `loadFromBuffer` block), then the **bounding volume** (`+0x10`): a `u32` type, then for 1 a box (`0xB6EF90`, loaded by `0xB72400`: `u32_Version`, `mu32_Flags`, `version`, `getCenterPriv()`, `getHalfVectPriv()`), for 0 a sphere (`0xB654A0`, `0xB66F70`: the three `u32`s, `mt_Center`, `mf32_Radius`), for anything else nothing (the constructor's box, `0x4CB4F0`, fitted to the points, `0xB6FCF0`). Nearly every mesh stores a box; a handful store a sphere. The visual instance shares it (`+0x60`, `0x4D0760`), and it is what objects are placed in sectors by (world.md, Sectors). Its bounding sphere (`vt+0x40`: a sphere's own, `0xB669F0`; a box's centre and the length of its half-size, unscaled, `0xB70AF0`) isn't the farthest vertex for a box.
- After the bounding volume (version > `0x1F`): a u16 count and, when it isn't 0, a block (`0x52AF40`: `m_Min`, `m_Max`, then per entry 3 + 3 bytes and a u16 whose low two bits 0 give `flags >> 2` lists of `{u16, u16 n, n × u16}`). Then (version > `0x24`) four bytes, `+0x90`..`+0x93`: the **depth batch**. `+0x90` says the mesh has one, `+0x91 + +0x92` is how many leading groups it covers, and `+0x93` is its own group, always the last. With `+0x90` set, that last group isn't a part (`0x529D70` drops it), and with `+0x92` too it becomes the element's merged range (`0x4D3A80` → `elem+0x48`), which spot shadow maps draw in one call without a material (lighting.md). Of the 10,843 meshes, 2,500 have a batch; the 7,211 single-group meshes and 860 others don't (272 aren't read by the Python GPU parser). The batches hold single-sided groups only: none of their 5,592 groups is double-sided. The engine used to draw the batch group as an extra part with the last group's material (which sometimes was a decal or a transparent layer drawn over the whole batch); it now drops it.
- The rest isn't parsed yet. The engine keeps the CPU pools in memory only when the mesh flags have bit `0x08` or `0x10` set, and skips over them otherwise. They're always in the file, though, and they're what the exporter uses.

The points, normals, tangents and binormals checked so far are consistent: the three direction pools are all unit length.

### LOD set (`.lod`, type 2)

Class vtable `0xC6CB00` (constructor `0x4DB920`), load `0x5379E0`: after the VISU header (whose bounding volume is zero in every file, `.geo` ones too), a `u8` and, when it isn't 0, six `{f32 distance, visual reference}` (`+0x2C + 4i`, `+0x44 + 4i`); a null reference is a missing level. All 289 `.lod` files read to their end: 250 have one level, 14 two, 19 three and 6 four; the distances are metres-like (the garbage cans switch at 5-8 and 10-14; `Pr_Gen_Sta_Drt_GroundDirt` at 60000, so never). The set's bounding volume is its first level's (`0x4DBA70`).

**The pick** (`0x537810`, the visual's per-frame update, called by the view's collection): the measure is `max(0, |camera − box centre| − |box diagonal| / 2) × fov` (`0x4A0980`: the box of the set's bounding volume through the instance's matrix, the camera at camera `+0xBC`, the fov the camera's vertical field of view in radians, `+0x84`, 0.735 by default, `0x4B5930`), and the level is the first i whose next level is missing or whose next distance (`distances[i + 1]`) isn't exceeded. No hysteresis: it's recomputed every frame. Then one level lower when the view has flag `+0x278 & 8` and that level exists, and a script-set offset (`K3D_LodOffsetSet`, `DAT_00d9717c`) pushes it towards the least detailed level that exists. A visual instance with draw flag `0x100000` (cleared by the loader, `0x7DCEB0`, so only a runtime switch) keeps level 0. There's no per-object bias: the pick reads only the instance's matrix (`+0x20`), that flag (`+0xA0`), the camera and the two globals; the `.vii` floats at `+0xA4` (mostly 1), `+0xA8` (1 to 13) and `+0xAC` (mostly 0) go elsewhere (`+0xA4` into the render instances' comparison `0x529750`, `+0xAC` as the flag-`0x100` factor that otherwise comes from camera `+0x120`). The chosen level's own update (`0x529FF0`) makes the render instances, which the spot shadow maps also draw (`0x4A9850` collects the frame's render instances).

The engine: `k3d::LodSet`, the instances' `lodLevels` (each level's mesh and material list) and `Renderer::updateLods`, per view and every frame; the shadow maps draw the main view's levels and are redrawn when a caster's level changes. `ZD_LIST_LODS=1` lists the sets' instances and (with `--screenshot`) the levels drawn. Not modelled: the view flag and the script offset (neither is set without gamecode). Unverified: whether the spot shadow maps really use the camera's levels (the frame's render instances) and whether an environment capture moves the camera position the measure reads (the engine measures from the capture's position, with the view's field of view, since `0x4B2C90` doesn't touch `+0x84`).

## Transforms, for placing meshes

Use the object's `_data.getTransform()`. Its first three rows are the local X/Y/Z axes including scale, so world = x·row0 + y·row1 + z·row2 + translation. `_data.getRotation()` is the same without scale. The `u32` at +0x8C is 1 exactly when the object is scaled.

## Tools

- `tools/export_glb.py <depot> out/x.glb <world key>...` exports a world's meshes as glTF (opens in Blender).
- `tools/glb_viewer.py out/x.glb out/x.html` wraps that file in a browser viewer.
