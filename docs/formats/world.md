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

Section 1 is a fixed 277-byte record in 99% of objects (285 bytes in 11 of them). It starts with a u32 flags word (9 distinct values in Safe House LA, e.g. `0x12000C57`). It holds two rotation matrices at the unaligned offsets `0x9D` and `0xDD`, followed by a separate position vector. The loader hasn't been found yet; it doesn't go through the labeled serializer.

## Next

To draw static level geometry: `.obj` (transform) → `.vii` → `.geo` (mesh), plus `.mtn` → `.mat` → `.mta` → `.tex` → `.tdt` for textures.
