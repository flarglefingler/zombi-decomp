# World (.wor) and what it pulls in

Found by scanning every file in the Safe House level-art archive (`Wor_ADD0ED19`) for 32-bit values that match a known key. See [bfz.py](../../tools/zombi/bfz.py) for how keys work.

## Reference chain

```
.wor ──► .obj ──┬─► .vii ──► .geo            visual instance → mesh (+ .lod levels of detail)
                ├─► .mtn ──┬─► .geo          probably mesh + material binding
                │          └─► .mat ──► .mta ──► .tex ──► .tdt   material → layers → texture header → pixel data
                ├─► .lig                     lights
                ├─► .coi ──► .geo            collision
                ├─► .obj                     child objects
                └─► .ai ──► .reflx ──► .obj  AI instance → reflected properties (the link to gamecode)
```

The names in parentheses and the meanings of `.vii`, `.mtn`, `.mta` and `.igr` are educated guesses. They need confirming against the exe loaders.

Nearly every reference stays inside the world's own archive. Some textures (`.tex` → `.tdt`) and a few objects point into other world archives, probably `_Common` layers, so loading a level means loading several archives.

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
- **Section 2**: the object list, 12 bytes per entry `{u32 key, u32 flags, u32 extra}`. For Safe House LA it holds 789 `.obj` entries with flags and extra both 0, plus one `.mdf` entry with flags `0x10000001` and extra `0x5E6`.
- Three `.obj` files in the archive aren't in the list (two `SPOT($AF0)` lights and a VFX prefab). They're probably reached through other objects.

## Next

To draw static level geometry: `.obj` (transform) → `.vii` → `.geo` (mesh), plus `.mtn` → `.mat` → `.mta` → `.tex` → `.tdt` for textures.
