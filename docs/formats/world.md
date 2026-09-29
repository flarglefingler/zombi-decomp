# World (.wor) and what it pulls in

Found by scanning every file in the Safe House level-art archive (`Wor_ADD0ED19`) for 32-bit values that match a known key. See [bfz.py](../../tools/zombi/bfz.py) for how keys work.

## Reference chain

```
.wor ──► .obj ──┬─► .vii ──► .geo            visual instance → mesh (+ .lod levels of detail)
                ├─► .mtn ──┬─► .geo          tag MOTI (motion?), not a mesh binding as first guessed
                │          └─► .mat ──► .mta ──► .tex ──► .tdt   material → layers → texture header → pixel data
                ├─► .lig                     lights
                ├─► .coi ──► .geo            collision
                ├─► .obj                     child objects
                └─► .ai ──► .reflx ──► .obj  AI instance → reflected properties (the link to gamecode)
```

Each extension's internal tag and current version come from the engine's resource type table (see [resource types](#resource-types)): `.vii` = `VIS` v40, `.geo`/`.lod` = `VISU`, `.mtn` = `MOTI` v56, `.mta` = `MTA` v3, `.mat` = `MAT_` v4, `.tex` = `TEX_` v19, `.tdt` = `TDT_`, `.coi` = `COB` v27, `.igr` = `GRP` v2. What each one *means* is still partly a guess.

Nearly every reference stays inside the world's own archive. Some textures (`.tex` → `.tdt`) and a few objects point into other world archives, probably `_Common` layers, so loading a level means loading several archives.

## Resource types

The exe has a table of all 162 resource types at `0xC65B80`: `{char tag[8], u32 version, char ext[12]}`. It's extracted to [data/resource_types.json](../../data/resource_types.json) by `tools/exe_tables.py`. A file's header must carry the type's tag and a version no newer than the table's (`zd_RES_CheckHeader`).

## Common resource header

The `.wor` and `.mdf` files seen so far start with a 0x20-byte header:

| Offset | Type | Value |
|---|---|---|
| 0x00 | u32 | size of section 1 |
| 0x04 | u32 | size of section 1 (again) |
| 0x08 | u32 | size of section 2 |
| 0x0C | u32 | 2 |
| 0x10 | u32 | 0 |
| 0x14 | char[4] | type tag: `WOR_`, `MDF_` |
| 0x18 | u32 | version (`WOR_` = 3, `MDF_` = 1) |
| 0x1C | u32 | 0 |

Header + section 1 + section 2 = file size.

## .wor

- **Section 1** (0x808 bytes in the Safe House LA world): world settings. It starts with six 0x54-byte view/camera-like records, followed by lots of float parameters (fog, lighting, and so on). There are no key references in it.
- **Section 2**: the object list, using the generic reference-table entry `{u32 key, u32 flags, u32 role}` (see below). For Safe House LA it holds 789 `.obj` entries with flags and role both 0, plus one `.mdf` entry with flags `0x10000001` and role `0x5E6`.
- Three `.obj` files in the archive aren't in the list (two `SPOT($AF0)` lights and a VFX prefab). They're probably reached through other objects.

## Reference table (section 2 of any resource)

12 bytes per entry: `{u32 key, u32 flags, u32 role}`. Findings from the 792 `.obj` files in Safe House LA:
- **role** depends on what's referenced, the same for every file of that type: `.vii` 3, `.mtn` 68, `.lig` 9, `.coi` 20, `.igr` 4, `.ai` 69, child `.obj` 273. In the `.wor` it's 0 for objects and `0x5E6` for the `.mdf`.
- **flags**: 0, `0x10000000` or `0x10000001`. Entries with `0x10000000` point at keys that don't exist in any archive, except two that land in the Safe House Subway world. Probably "cross-world link, resolve only if that world is loaded". Unconfirmed.

## .obj (tag `OBJ_`, version 12)

**Fully decoded.** The parser in [tools/zombi/obj.py](../../tools/zombi/obj.py) follows the engine's loader `zd_OBJ_Load` (`0x6E9850`) field by field and uses its labels as field names. It parses all 41,326 unique objects in the game with no bytes left over.

Section 1, in order: `mu32_ControlFlags`, `mu32_CustomBitsInit`, `mu32_SpecialFlags`, `mu8_SpecialObject`, `mu8_DynamicState`, `mu8_SectoMask`, `mu8_SectoExceptionNbr` + that many `i16`, `m_ListFlagInit` (u16), `mh_Prefab_Grp`, `mh_Prefab_OriginalObj`, `mu32_LayerID`, `mu8_ApplyPrio`, `mu8_ApplyAlwaysPrio`, `mu32_ColorTrace`, `mu32_NumTrace`, `mf32_SizeTrace`, `mu8_generateNavmeshLayerMask`, `mau16_Secto[8]`, 0x40 legacy bytes (read and discarded), then:

- **Transform**, 0x90 bytes, identical to the in-memory block at `obj+0x74`: `_data.getTransform()` (4x4), `_data.getRotation()` (4x4), `_data.getTranslation()` (vec3), u32. When the world was loaded with a position offset, the loader adds it to the translation.
- **Hierarchy**: u32 `c`. If it's nonzero, `m_ref.m_key` (parent object key) and `mpt_Hierarchy->u32_Flags` follow.
- `u32_Nb`: number of components. It always equals the number of references without flag `0x10000000`.

Each resolved reference becomes a component. `role` is looked up in the engine's class registry (`FUN_00B7E870`, falling back to class `0x11`), and that class creates the component from the referenced key.

Coordinates are Z-up.

## Runtime object (partial)

| Offset | Field |
|---|---|
| `+0x0C` | hierarchy (0x18 bytes, allocated when the object has a parent) |
| `+0x14` | `mu32_ControlFlags` (bit `0x80` = keeps an initial transform copy at transform + 0x90) |
| `+0x18` | runtime flags |
| `+0x1C`, `+0x20` | `mu32_CustomBitsInit` (and its working copy) |
| `+0x24`, `+0x25` | `mu8_ApplyPrio`, `mu8_ApplyAlwaysPrio` |
| `+0x28` | component array (`+0x28` data, `+0x2C` count, `+0x30` capacity) |
| `+0x38` | key (set by `zd_OBJ_LoadCallback`) |
| `+0x3C` | `mau16_Secto[8]` |
| `+0x4D`..`+0x50` | dynamic state, secto mask, secto exception count, `m_ListFlagInit` |
| `+0x54` | owning world |
| `+0x70` | secto exception table |
| `+0x74` | transform block (0x90 bytes, or 0x120 with the initial copy) |

The object is allocated as 0x98 bytes.

## Next

Object transforms are done (`tools/map_view.py` draws a top-down map of a map's objects). Next: the visual component (`.vii`, role 3) → `.geo` (mesh), then materials and textures.
