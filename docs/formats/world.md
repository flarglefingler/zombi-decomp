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

Each resolved reference becomes a component. `role` is looked up in the engine's class registry (`FUN_00B7E870`, falling back to class `0x11`), and that class creates the component from the referenced key. Classes the engine reads: 3 visual (`.vii`), 4 prefab group (`.igr`), 9 light (`.lig`), 10 particle system (`.par`, [vfx.md](vfx.md)), 40 render parameters (`.rdp`), 83 lens flare (`.lns`); it also notes 69, a gamecode instance (`.ai`), which means scripts drive the object.

Coordinates are Z-up.

References with flag `0x10000000` aren't components: their role is the byte offset of a key inside section 1, like the references of other resources. On objects these are the editor links `mh_Prefab_Grp` (role 18), `mh_Prefab_OriginalObj` (22) and the hierarchy's father (273); the keys don't exist in the data.

**Hierarchy.** An object with a father stores its transform relative to it (`zd_OBJ_SerializeHierarchy` `0x62F040`, `zd_OBJ_CreateHierarchy` `0x62ED80`). The engine composes world = father × local; the exact rule isn't traced, and every file seen has hierarchy flags 0. They're small things: keypad lights, door tags, digicodes, often children of prefab members.

**Several visuals.** An object can carry more than one visual component (617 in the game, water surfaces with their foam and depth layers among them); each one is drawn.

**Visual instance material.** A `.vii` can name its own material list (`.mat`, section offset `0x1A`; 536 in the game), which replaces the mesh's (`zd_VIS_LoadCallback` `0x7DCEB0`).

**Rendered from load.** Control flag `0x10` (`mu32_ControlFlags`) makes an object render when it loads (`0x6322AC` sets the runtime render bit `0x20` from it; scripts toggle it with `OBJ_ControlRenderSet`, `0x6CD6A0`); a child renders only if its father does (`0x632D10`). 1,440 objects with visuals lack it: templates, `COL_*`, `SCT_*`, CCTV monitors, door variants, level-design overlays (`LD_FakeWater_*`, the `LD_AI_MiniMap*` minimaps), cinematic props and lights, scripted fires. The engine skips such objects' visuals, particles, lens flares and lights (`ZD_SHOW_HIDDEN=1` draws them).

**Visual instance flags.** The `.vii`'s `fileDrawMask` bit `0x400000` makes it cast shadows (`0x4D0AB0`; the shadow collector `0x4A9850` takes only those; forced on below version `0x1E`); `u8_ZList` sorts the transparent list (see engine.md); `mu8_LightMask` selects its forward lights.

**Helper geometry.** Sector volumes (`SCT_*`, exactly the objects with `mu8_SpecialObject` 30) and 130 meshes with no material at all (collision proxies `LD_Col*`/`COL_*`, rain spawner shapes) never show in retail. The engine skips both; how the game skips a material-less mesh isn't traced.

## Event tracks (`.eve` and `.tre`)

An object's event component (reference role 13) is an `.eve` whose references include a track list, a `.tre` (tag `TRE_`, loaded by `0x70C200`, which marks lists from version `0x25` on invalid). Layout: `u32 u32_NumTracks`, `u32 m_Flags`, `f32 m_FrameDelay` (seconds per event frame), then per track `u32 u32_ObjIdx` (0: the owner), `u16 u16_NumEvents`, `u8 u8_Type`, `u8 u8_SpecFlags`, `u16 u16_Flags` (`0x200` loops), `m_channel` (u8 at version `0x1E`, else u32), a u8, `u32 u32_Modifier`, `u32 u32_Param1`, `u32 u32_Param2`, and the events. A type-1 track's event (`0x790E40`, `0x839340`, `0x839230`) is `u16` flags, `u16` delay in frames, `u32` word count and all but the first of those words: a compiled AI script that runs when the track reaches it (playback `0x791060`, from the per-object update `0x770770`). The last event only ends the track. The editor fields after a track's events aren't decoded.

The engine (`engine/src/k3d/events.cpp`) reads only the one shape the lights use: a single looping type-1 track whose events each call `OBJ_RotateLocal` on the owner with a constant vector (push the owner `0x00190000`, build a vector `0x080C0000` from three float constants `0x00150000` + value, call token `0x1BBCFFFF`). See [lighting.md](lighting.md#spinning-lights).

## Prefab groups (`.igr`, tag `GRP`, version 2)

An object carries one as component class 4. Loader `0x7E0D40` (not a function in Ghidra; from the disassembly): the 18-byte modifier header, `big::RefSerializer` for the group itself (0 in the files), `u32 objCount`, then per member a reference and a `u32 flag`, a `char[0x40]` name and, from version 2, `po_New->mu32_Prefab_Revision`. Members are loaded with `zd_OBJ_LoadCallback` (`0x6E9740`) into the group's `+0x30` array, with the owner's world (and its position offset). "[GRP]ERR5029: GRP modifier $k%08X contains a hole." flags a null member.

804 groups list 4,862 members. **No world lists them**, so a viewer that only walks the worlds misses them: vehicles (the Brick Lane ambulance, the Safe House subway car), trees, facades, the Buckingham Palace skyline and barricades. Member transforms are in world space. 21 members are groups themselves. Some members are lights.

## World groups (`.wog`, tag `WOG_`, version 2)

A level state is one `.wog` (669 in `Gen_Common_0`), picked by scripts (`WOR_LoadGroup` `0x6B2F10`, `WOR_LoadDynamicGroup`, `WOR_PreloadGroup`) or at boot (`0x45B830`, "Loading wog/wol %#x..."). Section 1: `u32 count`, then count × `{u32 key, vec3 offset}` (only `MAP_kit.wog` places anything: `ELLIPSE_RTC_CINE.wog` at (600, 800, −1200)). The references are the entries: `role & 3` is 1 for a world, 3 for a nested group; `role >> 2` is a streaming slot, 0 to load now, 1–7 queued for prefetch in that order. `0x613670` flattens a group, `0x612850`/`0x610CB0` queue the prefetch slots, `0x611920` keeps the slot-0 entries and `0x60E940` loads each world with its offset.

A level state nests the region's Common group (its shared props and `_GEN` world, often with the sky), the mission's group (LD and SND worlds), the area's Topo group (one lighting and one VFX world: day and night are separate states) and the next area's airlock (`SAS`). Names read `<Mission>_<A>to<B>.wog`: in A, heading to B. Every state also pulls in `MAP_kit.wog` (through the area's Common group), about 30 `_kit_*` template worlds (player, weapons, effects, zombies) placed near the origin, which the game clones; a viewer skips their objects, but not their world modifiers, which apply like any world's (`_kit_RDP`'s `Culling.rdp` sets the camera's clip planes; postprocess.md, lighting.md). `WOG_To_Bin_<Area>.wog` just lists an area's states for packaging.

Loading an area's `MAP_Topo` folder instead misses the Common and mission worlds (the Buckingham FrontGates container is in `MBukPaBF_Topo_GEN`) and, for the Palace, mixes the day and night lighting. `zd_viewer --wog <state>` loads a state's slot-0 worlds; for example `M02_SupermarketEXTtoSupermarketSAS1` (Brick Lane Supermarket), `M06_PalacetoPalaceSAS1` (Buckingham Palace, day), `M04M05_FrontGatestoFrontGatesSASshelter` (FrontGates), `M01M02_SafeHouseSUBtoSafeHouseSAS1` (Safe House subway).

The Common worlds' AI minimap meshes (`LD_AI_MiniMap*`, up to 256 × 108 m) cover the ground; no data flag hides them, so their AI presumably does. The engine skips them by name (deviations.md #4).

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
| `+0x4D`..`+0x50` | dynamic state, secto mask, secto exception count, `m_ListFlagInit`. `0x63F550` copies the dynamic state (1–4, else 0) into the visual instance's `+0x70`: 3 or more makes the object take SH from the probe cloud ([lighting.md](lighting.md)). The secto mask picks which sectors an object is looked up in (`0x63E1E0`); 0 leaves it in sector 0 (`VFX_Swamp_Water`), which the update side treats as always active (`0x602FE0`) |
| `+0x54` | owning world |
| `+0x70` | secto exception table |
| `+0x74` | transform block (0x90 bytes, or 0x120 with the initial copy) |

The object is allocated as 0x98 bytes.

## Next

Object transforms, meshes, materials and textures are done: see [visual.md](visual.md) and [material.md](material.md).
