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

- **Section 1** (0x808 bytes in the Safe House LA world): world settings. It starts with six 0x54-byte view/camera-like records, followed by lots of float parameters (fog, lighting, and so on), then the world's [sectors](#sectors). There are no key references in it.
- **Section 2**: the object list, using the generic reference-table entry `{u32 key, u32 flags, u32 role}` (see below). For Safe House LA it holds 789 `.obj` entries with flags and role both 0, plus one `.mdf` entry with flags `0x10000001` and role `0x5E6`.
- Three `.obj` files in the archive aren't in the list (two `SPOT($AF0)` lights and a VFX prefab). They're probably reached through other objects.

## Sectors

Each area splits into sectors: boxes, with portals between them and, per sector, a list of the sectors seen from it. A view draws only what's in the sectors it reaches from the one the camera is in. The runtime is `K3D_VisibilityManager` (`0x47BFF0`, `DAT_00D93DCC`); the engine's is `engine/src/engine/graphics/k3d/visibility.cpp`.

**Where they are.** In a world's section 1, right after the render settings: `zd_WOR_Load` (`0x6A35F0`) calls `0x6EA230` when the settings have a version (`0x6A39BA`), after the settings' tail (`0x48A170`, `0x48A720` and, above settings version `0x15`, `0x489B10`). Every world has the block (486, all version 12); only the areas' `*_SECTO` worlds fill it: 11 worlds, 344 sectors, 340 portals (`zd_dump <Data> --check-worlds`). The `SCT_*` objects in those worlds (`mu8_SpecialObject` 30) are the editor's boxes, not drawn.

**Layout** (version 12 and later; older blocks store a fixed table of `tmpMaxSecto` sectors): `u32 version`, `u32 u_NbrUsedSector`, then per sector `u16 u_SectorIndex` (1–255) and `pt_Sec` (0x2C4 bytes in memory): `char[0x40]` name, `u32 flags` (+0x40), `u8 u8_Level` (+0x2AC), `u8 u8_Hierarchy` (+0x2AD; 1 adds a grid description, 3 × u32, 2 a KD-tree width, 1 × f32), `u8 u8_VolumeType` (+0x2AE), `f32 f_SectoMeshHeight` (+0x2B0), `u32 n` + n × `u32 au32_Visible[j]` (+0x44), `u32 n` + n × `u32 au32_Actif[j]` (+0x144), then the volume: type 0 an `AABox` (`t_Min`, `t_Max`, `t_Center`, 4 skipped bytes, `0x548740`), type 1 eight `vec3` points, type 2 an `AABox` and a 4×4 matrix. Then `u32 mu32_NumPortals` and per portal (0x80 bytes in memory) `char[0x40]` name, `u32 u32_Secto1`, `u32 u32_Secto2`, `u32 u32_Flags`, 4 × `vec3 at_Vertex`. The loader adds the world's position offset to the box centres and the portal vertices. `au32_Visible` and `au32_Actif` are lists of sector indices (64 slots, 0 = empty), not bitmasks.

Shipped: every sector is a box (type 0), level 0, hierarchy 0, height 10; flags `0x1` (335), `0x1C1` (6: backgrounds and sky domes, e.g. `SCT_040_BackGround`, `SCT_041_SkyDome`, `Swamp_BackGround`), `0x101` (2), `0x11` (1). Portals are quads with flags 0. Nothing opens or closes them: the AI table has no portal native and a door leaves its doorway's portal as it is, so a closed door hides the room behind only by its depth ([../gpe/doors.md](../gpe/doors.md) 10).

**Registration** (`0x6EB110` when a world loads, `0x6028F0` once the set changes): a sector index with flag `0x1` belongs to the last loaded world that has it (`+0x8750[i]`; index 0 never). The visibility manager gets per sector (`vt+0x10`, class `0x4A1B40`, vtable `0xC6B0F8`): its visible list (`vt+0x1C` → `0x4A3810`: not itself, not a missing sector), its box (`vt+0x34` → `0x50DE20`, centre and half-size), the level mask `1 << u8_Level` (`vt+0x20`, a byte, +0xA), `+0xC` = no flag `0x20` (gathers occluders), `+0xD` = flag `0x40` (not in the spatial tree: nothing is found in it by position), `+0xE` = flags `0x180` (a visible list takes it whole). Sector 0 (`0x4A35A0`) holds the objects in no sector. `0x4A30D0` builds a tree of the other sectors with a box and without `0x40` (`0x50CD70`: of five split planes, normals x, y, x + y, y − x and z (in that order, `0x50CD70`'s table), each through the middle of the sectors' spans along it (`0x50C730`), the best makes a node when it separates 8 or more; a sector goes in front when part of it is above the plane, behind when part is below). Then every loaded world's portals (`0x601F70`, `vt+0x8C` → `0x4A2E00`): `0x50BA70` drops vertices within 1e-4 of an earlier one, takes the convex hull (`0xB72F10`), the plane through the first three, the centre and radius; `0x4A2C80` makes `a` the sector on the plane's positive side (by the higher-level sector's box centre, `Secto1`'s when the levels are equal) and puts the portal in both sectors' portal lists (`+0x38`). `0x63C700` then places every object again.

**Placing objects** (`0x63E1E0`, for every object added to a world, `0x610030` sets runtime flag `0x400000`): the file's `mau16_Secto` are always 0; `0x632250` starts every object in sector 0. With a nonzero `mu8_SectoMask` (0xFF in 39,268 objects, 0 in 2,058), the object's volume (`obj+0x64`, built by `0x63DB30` flag 4 from its components' `vt+0x4C`: one component's as it is, several as the box around their boxes) is looked up in the sectors whose level mask shares a bit with it: no volume, the sectors holding its position (`vt+0x9C` → `0x4A3000`); control flag `0x800000` (1,075 objects), those holding the volume's centre; an infinite volume (type 4), none; otherwise the sectors it overlaps (`vt+0x98` → `0x4A2EC0`, the matrix `0xB65140` being the scaled axes and position). The queries walk the tree front first (`0x4A2B90`, `0x4A2AB0`; at a split a volume goes to each side it reaches: a sphere by its radius, `0xB66750`, a box by `|n·a0| + |n·a1| + |n·a2|` over its axes times its half-size, `0xB70060`), test strictly (a point: `max(|c − p| − h) < 0`, `0x50D8D0`; a volume through its world box: `max(|C − c| − h − H) < 0`, `0xB655D0` for a sphere, whose radius the matrix doesn't scale, `0xB6F050` for a box), gather up to twice the cap and keep the highest level (`0x4A28D0`), at most 8. Then `mpi16_SectoExceptionTab` (566 objects): a negative entry removes that sector, a positive one adds it when a world registered it; nothing left: sector 0. So a mask of 0 with an exception places an object in exactly the listed sector: the Tower of London's skyline (`ToL_Background*`) in `SCT_040_BackGround`, its sky in `SCT_041_SkyDome`. Buckingham's `CloudSkyFoggy` lists 41 too, which no Buckingham sector world has: it stays in sector 0. A visual's volume is its visual's (`0x7DDE10` returns the visual instance's `+0x60`, which `0x7DCB00` / `0x7566D0` set to the visual's `+0x10` through `0x4D0760`): the bounding volume stored in the `.geo` (visual.md), a box for nearly every mesh (a handful store a sphere), or a `.lod`'s first level's; so an object's box is its mesh's box through its matrix, not a sphere around it. A light's is its range (`0x506800`), a particle system's is `+0xD0` (not traced). The control flags `0x1`, `0x2000`, `0x400000`, `0x2000000` and `0x10000000` in a file don't matter here: `0x610030` recomputes them from the components (`0x633C40`, each component's `vt+0x28`). Runtime flag `0x200` (never placed by `0x63E1E0`) marks the objects `0x6A0760` makes for an animated shape's attachments (`TBL_SetShape` → `0x69EC70`), which copy their owner's sectors (`0x63D960`) and keep them: nothing else writes an object's sectors (`+0x3C` / `+0x4C`) but its construction (`0x630215`), its initialisation (`0x6323DD`: sector 0) and `0x63E1E0`, so a character's outfit, set before its body's first placement, stays in sector 0 ([visual.md](visual.md#skinned-meshes), The parts' sectors); no object from a file has it. An object `TBL_LinkCreate` links (`+0x18 | 0x100` only: a zombie's head and accessory, a weapon's puppet) is placed like any other. A run-time object's volume comes from its components' `vt+0x4C`: a visual's instance volume (`0x7DDE10`), a light's (`0x7671E0`), a table's box around its shape objects' volumes in the owner's space (`0x69EAA0`, made by `0x69EF20` with flag 4 at the end of each shape's set), none for the skeleton, the action kit, the DYN, the zones, the AI, MOTION and the sound kit (`0x567E10`); the engine's `obj::GameObject::volumeUpdate` (deviations.md T34 for the classes not matched). The object's lights, visuals and particles are items of these sectors (`0x63F550` / `0x4DCC80` → `vt+0x48` = `0x4A3310`).

**Per view** (`0x47FD00` → `0x47DDD0` → `0x47D990`, with the view's flags from `0x4B5FB0`: sectors are on unless the command line says `nosectorender`; an environment light's capture (`0x4B2ED0`) and a spot shadow map's caster collection (`0x4B4150`, from the light) push them on too):
1. The sectors holding the camera (view `+0x150`), up to 10, the highest level. None: those within 0.1 of it; still none, `0x47E0A0` visits every registered sector with the whole frustum, so **a camera outside every sector can see items in any sector, but still clips their bounds to its frustum**. The engine previously treated this as no culling at all; that kept off-frustum casters in shadow maps. Otherwise sectors of a higher level within 0.05 take over.
2. Each is traversed (`vt+0x3C` = `0x4A1FE0`) with the camera frustum (five planes: near, then the sides; the near plane doesn't clip portals) and its visible list followed: the sector is recorded with the volume it's seen through (`0x47C540`, up to 1000), then each portal (`0x50B800`): from the side the camera is on (the portal's `a` needs the camera behind the plane, `b` in front), inside the volume (`0x50BE40`, by its sphere and vertices, and the far distance) unless the camera is within the near-plane distance of it, clipped to the volume (`0xB72650`; not within 0.001 of it, or from behind within 0.1 of the quad), it narrows the view to planes through the camera and the clipped outline's edges (`0x50C0C0`) and traverses the sector beyond with its visible list followed; a portal isn't re-entered while it's being looked through. Then the visible list (`0x50D2F0`): a sector without flags `0x180` is tested by its box, skipped when outside a plane, handed the volume without the planes it's wholly inside; one with them is handed the volume as it is; either is traversed without its own visible list.
3. Sector 0 is traversed last with the frustum.
4. Each recorded sector's items (`0x47D820`) are kept when their volume is inside the volume the sector was reached through (the volume's `vt+0x24`: a sphere's `0xB65A20`, outside when past a plane by more than the radius, or beyond the far distance, 1.05 × the clip range or the view's object distance; a box's `0xB70D30`: the `.geo`'s stored box through the item's matrix, scale included (the centre and the scaled axes), against four planes at a time in SSE; its comparisons aren't fully decoded, so the engine tests the sphere around the item's world bounds, which contains the same geometry and so culls the same visible pixels. The engine first used the mesh's unscaled farthest-vertex sphere, which culled scaled objects at the view's edges: the Palace library's bookshelf `PFB_Pr_Buc_Sta_Fur_BibliothequeA($A0)_0`, scaled 2.92, vanished at the right edge from feet (−298.26, 41.97, 6.00)) and not occluded; an item is kept once.

Occluders (`.occ`: nine in `MThaTower_SECTO`, `PloHelicoCrashed`, `PGOpenContainer_0` in `BrkLnGS_Topo_A_LA`) are a sector's items too (`vt+0x20`), gathered when it's traversed and tested against portals and items; the engine doesn't do them.

**What it hides.** At the gas station, from inside `SCT_Parc` looking north-east (`--camera -148.1,95.2,2.5,76,5`) the park sees only itself (none of its portals is in view): the facades behind the roofs (`Pr_BrL_Sta_Arc_C02Bo3FloorsLarg12`, `PFB_Pr_BrL_Sta_Arc_C01Bo3FloorsLarge12`, in `SCT_GazStation_Left`) aren't drawn, nor the roof over the first (`PFB_Pr_BrL_Sta_Arc_RoofB01oLarg12B($120)_1`: its mesh's box, z 15.8 to 22.6, stays above the park's box, which ends at 11.08, though a sphere around it would reach in), which retail doesn't show from the park either. The tall `BRICK_BackgroundNido` behind the park's tree is drawn: its box (half-size 22.7 × 18.4 × 54.2 at (−183.2, 188.8, 9.1)) meets no sector, so it's in sector 0. From above the park's box (z 14.4) the camera is in no sector and they are. The Nursery exterior (`SCT_Box_WasteGround`) doesn't reach the building's rooms, so their environment lights drop out of the view's list. The Front Swamp crypt (`SwampTunnelRoom02`) sees only itself, but `VFX_Swamp_Water` (mask 0) is in sector 0, so its dark depth layer still draws there (known-bugs.md #16).

**Objects outside every sector.** When the query finds nothing, the object is in sector 0 (drawn from everywhere) unless its exceptions add sectors; then it's only in those, however far from them it stands. Nothing else places it: it doesn't fall back to the nearest sector or to the ones its box overlaps, and neither the load order nor a script's mask changes this (after the sectors are registered, `0x6028F0` is followed by `0x63C700`, which places again every object in the list `+0x4180` that `0x610030` appends each added object to; `OBJ_SectoSetMask` only changes the mask). The gas station's Topo group has 125 such objects, 4 of them placed by exceptions alone. Two are the facades on the south side of the street in front of the gas station (`Pr_BrL_Sta_Arc_A03o3FloorsLarge1201`, `Pr_BrL_Sta_Arc_C02Bo3FloorsLarg12`, +11: `SCT_GazStation_Left`). One is the small house at the street's west end (`BrkLnGS_SquareBuild01_5`, control flag `0x800000`, +3: `SCT_Parc`). Its centre (−168.1, 110.0) is in the stretch of street between `SCT_Parc` (y ≤ 107.8) and `SCT_GazStation_Left` (y ≥ 117.1, x ≥ −141.5) that no sector covers, so from the street it isn't drawn (known-bugs.md #20); `backstreet_HOUSE_block_1` (+3) is the fourth. Elsewhere the same pattern places Buckingham's palace facades (`PalaceGatesAllparts`) and backgrounds, the Tower of London's bunker treasure (24 objects, `SCT_020_Tower_Bunker`) and a few lights. The Nursery, church, Ravens Flat and Safe House groups have none. `ZD_SECTORS=1` (zd_scene) lists them.

**The update side.** `au32_Actif` is for updating, not drawing: `ViD_SectoUpdateApply` (script native 1788, `0x602340`) takes a position, finds the sectors around it (spheres of 0.1, 1 and 10) and raises their and their `au32_Actif` sectors' counters (`+0x244`, `0x600E50`), lowering the previous ones'; `0x602FE0` keeps an object active when it's in sector 0 or one of its sectors has a counter (`nosectoapply` makes everything active). Deactivating an object doesn't hide its visuals (the visual component's `vt+0xA4` does nothing). The gamecode calls it (with the player's position, presumably); the engine doesn't yet. `ViD_SectoIsRender` (1787) returns 0 in the shipped exe; `ViD_SectoByPosGet` (1785), `ViD_SectoAddApply` (1784), `OBJ_SectoGet` (1147), `OBJ_SectoSetMask` (1150, re-places the object), `OBJ_SectoGetMask` (1148) are the other script natives.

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

Each resolved reference becomes a component. `role` is looked up in the engine's class registry (`FUN_00B7E870`, falling back to class `0x11`), and that class creates the component from the referenced key. Classes the engine reads: 3 visual (`.vii`), 4 prefab group (`.igr`), 9 light (`.lig`), 10 particle system (`.par`, [vfx.md](vfx.md)), 14 animation (`.ani`, [animation.md](animation.md) 3.8), 40 render parameters (`.rdp`), 83 lens flare (`.lns`); it also notes 69, a gamecode instance (`.ai`), which means scripts drive the object.

Coordinates are Z-up.

References with flag `0x10000000` aren't components: their role is the byte offset of a key inside section 1, like the references of other resources. On objects these are the editor links `mh_Prefab_Grp` (role 18), `mh_Prefab_OriginalObj` (22) and the hierarchy's father (273); the keys don't exist in the data.

**Hierarchy.** An object with a father stores its transform relative to it (`zd_OBJ_SerializeHierarchy` `0x62F040`, `zd_OBJ_CreateHierarchy` `0x62ED80`). On a father's matrix set (`0x62FA40`), `0x62F250(1)` walks its children and marks their transform blocks dirty; a child's read (`0x62F340`) calls `0x62EB80`, which composes its local transform with the current father through `0x4E41F0`. In the host's matrix convention the multiplication is `local × father`, physically father × local. The result agrees with the shipped `DAD01E4E` card light and `E42021C0` Safe House tag while their doors rotate. Every file seen has hierarchy flags 0. The scene keeps non-AI children as draws rather than full world objects [I, T104]; their visuals, Omni light positions and self-starting particle emitters take the composed placement each frame, while a loaded AI child is linked to its live father (`0x62ED80` → `0x62F1D0`).

**Several visuals.** An object can carry more than one visual component (617 in the game, water surfaces with their foam and depth layers among them); each one is drawn.

**Visual instance material.** A `.vii` can name its own material list (`.mat`, section offset `0x1A`; 536 in the game), which replaces the mesh's (`zd_VIS_LoadCallback` `0x7DCEB0`).

**Rendered from load.** Control flag `0x10` (`mu32_ControlFlags`) makes an object render when it loads (`0x6322AC` sets the runtime render bit `0x20` from it; scripts toggle it with `OBJ_ControlRenderSet`, `0x6CD6A0`); a child renders only if its father does (`0x632D10`, at the end of the init: the runtime rendered bit `0x40`, which `OBJ_IsRender` reads, set from `0x20` and the fathers' whatever the file's `0x40` said; the engine does so for `OBJ_Duplicate`'s copies, not yet for the loaded objects, deviations.md T22 (6)). 1,440 objects with visuals lack it: templates, `COL_*`, `SCT_*`, CCTV monitors, door variants, level-design overlays (`LD_FakeWater_*`, the `LD_AI_MiniMap*` minimaps), cinematic props and lights, scripted fires. The engine skips such objects' visuals, particles, lens flares and lights (`ZD_SHOW_HIDDEN=1` draws them). An object's lights follow its render state: `0x63DB30` sets its lights bit (`+0x18` `0x1000`) and visuals bit (`0x800`) when it renders (runtime `0x20`) and nothing hides it (its father's bits, `+0x18` `0xC000` set by the hide-all `0x6B3310`, control flag `0x1000`, its world's flag 1), then hands every component the change (`vt+0x40`); a light component (`0x759340`) marks itself inactive unless its `.lig` is enabled and live, and registers its item in the object's sectors when active and the object's lights bit is set (`0x63F550`). The apply bit (control flag `0x4`, runtime `0x8`, `0x632250`) doesn't enter into it. **Every** light component registers, and some objects carry two (the Safe House's M01 objective placeholders, [../levels.md](../levels.md), Playing); the engine takes them all.

**Applied from load.** The object's init (`0x632250`) sets the runtime apply bit `0x8` from control flag `0x4`, `0x40000` (active whatever its sectors) from `0x20000`, then (`0x632BA0`) the applied bit `0x400` from `0x8` and its fathers'; the object pass (`0x601010`) applies only the active objects (`0x602FE0`: `0x400` without `0x20000000`, and one of its sectors active, or `0x40000`, or no sectors). An object without `0x4` waits for a script (`OBJ_ControlApplySet`) or the gamecode to apply it: 1,008 of the 1,304 zombie spawners ([../gameplay/zombies.md](../gameplay/zombies.md) 3.3), the player's actor, puppet and camera (deviations.md T10), the Safe House's second metal shutter (`PFB_GPE_MetalShutterDoor($ADD)_0`, control `0x2000CD3`: the doors' list leaves it out). The engine takes every sector as active (deviations.md #5).

**Visual instance flags.** The `.vii`'s `fileDrawMask` bit `0x400000` makes it cast shadows (`0x4D0AB0`; the shadow collector `0x4A9850` takes only those; forced on below version `0x1E`); `u8_ZList` sorts the transparent list (see engine.md); `mu8_LightMask` selects its forward lights.

**Helper geometry.** Sector volumes (`SCT_*`, exactly the objects with `mu8_SpecialObject` 30; the sectors themselves are in the world, see [Sectors](#sectors)) and 130 meshes with no material at all (collision proxies `LD_Col*`/`COL_*`, rain spawner shapes) never show in retail. The engine skips both; how the game skips a material-less mesh isn't traced.

## Event tracks (`.eve` and `.tre`)

An object's event component (reference role 13) is an `.eve` whose references include a track list, a `.tre` (tag `TRE_`, loaded by `0x70C200`, which marks lists from version `0x25` on invalid). Layout: `u32 u32_NumTracks`, `u32 m_Flags`, `f32 m_FrameDelay` (seconds per event frame), then per track `u32 u32_ObjIdx` (0: the owner), `u16 u16_NumEvents`, `u8 u8_Type`, `u8 u8_SpecFlags`, `u16 u16_Flags` (`0x200` loops), `m_channel` (u8 at version `0x1E`, else u32), a u8, `u32 u32_Modifier`, `u32 u32_Param1`, `u32 u32_Param2`, and the events. A type-1 track's event (`0x790E40`, `0x839340`, `0x839230`) is `u16` flags, `u16` delay in frames, `u32` word count and all but the first of those words: a compiled AI script that runs when the track reaches it (playback `0x791060`, from the per-object update `0x770770`). The last event only ends the track. The editor fields after a track's events aren't decoded.

The engine (`engine/src/engine/graphics/k3d/events.cpp`) reads only the one shape the lights use: a single looping type-1 track whose events each call `OBJ_RotateLocal` on the owner with a constant vector (push the owner `0x00190000`, build a vector `0x080C0000` from three float constants `0x00150000` + value, call token `0x1BBCFFFF`). See [lighting.md](lighting.md#spinning-lights).

## Prefab groups (`.igr`, tag `GRP`, version 2)

An object carries one as component class 4. Loader `0x7E0D40` (not a function in Ghidra; from the disassembly): the 18-byte modifier header, `big::RefSerializer` for the group itself (0 in the files), `u32 objCount`, then per member a reference and a `u32 flag`, a `char[0x40]` name and, from version 2, `po_New->mu32_Prefab_Revision`. Members are loaded with `zd_OBJ_LoadCallback` (`0x6E9740`) into the group's `+0x30` array, with the owner's world (and its position offset). "[GRP]ERR5029: GRP modifier $k%08X contains a hole." flags a null member.

804 groups list 4,862 members. **No world lists them**, so a viewer that only walks the worlds misses them: vehicles (the Brick Lane ambulance, the Safe House subway car), trees, facades, the Buckingham Palace skyline and barricades. Member transforms are in world space. 21 members are groups themselves. Some members are lights.

## World groups (`.wog`, tag `WOG_`, version 2)

A level state is one `.wog` (669 in `Gen_Common_0`), picked by scripts (`WOR_LoadGroup` `0x6B2F10`, `WOR_LoadDynamicGroup`, `WOR_PreloadGroup`) or at boot (`0x45B830`, "Loading wog/wol %#x..."). Section 1: `u32 count`, then count × `{u32 key, vec3 offset}` (only `MAP_kit.wog` places anything: `ELLIPSE_RTC_CINE.wog` at (600, 800, −1200)). The references are the entries: `role & 3` is 1 for a world, 3 for a nested group; `role >> 2` is a streaming slot, 0 to load now, 1–7 queued for prefetch in that order. `0x613670` flattens a group, `0x612850`/`0x610CB0` queue the prefetch slots, `0x611920` keeps the slot-0 entries and `0x60E940` loads each world with its offset.
- **The keep list** (`0x613670`, every slot, nested groups included) is what a streaming switch keeps: the commit (`0x610FD0`) unloads only the worlds the new state's tree doesn't name in any slot. A synchronous `WOR_LoadGroup` drops everything first (`0x6137F0` → `0x611880(0)`).
- **The prefetch** of slots 1–7 reads files only and creates no worlds: when the loader is idle the frame (`0x603290` → `0x613C00`) cache-fetches the next queued group (`0x613930`, `WOR_CacheFetch`'s body).
- The rooms of the later slots come in when the gamecode asks for another state ([../levels.md](../levels.md), Streaming: rooms behind doors). The loading natives, which the DLL doesn't call (it goes through `loading::Interface`): `WOR_LoadGroup` 1808 (`0x6B2F10`), `WOR_LoadDynamicGroup` 2512 (`0x6B2DE0`, keeping the current worlds), `WOR_PreloadGroup` 1818, `WOR_PreloadGroupAndKeepCurrentWorldUntilLoaded` 1819, `WOR_CancelPreload` 1797, `WOR_ForceCancelPreload` 1802, `WOR_IsLoading` 1807 (`0x60F340`'s status), `WOR_CacheFetch` / `WOR_CacheFlush` 2716 / 2717, `WOR_Reinit` 1822 (`0x6B3650`, 12 DLL call sites).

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
| `+0x3C` | `mau16_Secto[8]`: the sectors it's in, computed at load ([Sectors](#sectors)); the count is at `+0x4C` |
| `+0x4D`..`+0x50` | dynamic state, secto mask, secto exception count, `m_ListFlagInit`. `0x63F550` copies the dynamic state (1–4, else 0) into the visual instance's `+0x70`: 3 or more makes the object take SH from the probe cloud ([lighting.md](lighting.md)). The secto mask picks which sector levels an object is looked up in (`0x63E1E0`); 0 leaves it in sector 0 unless an exception adds a sector (`VFX_Swamp_Water`: drawn from everywhere, and always active on the update side, `0x602FE0`) |
| `+0x64` | bounding volume (its components', [Sectors](#sectors)) |
| `+0x54` | owning world |
| `+0x70` | secto exception table |
| `+0x74` | transform block (0x90 bytes, or 0x120 with the initial copy) |

The object is allocated as 0x98 bytes.

## Next

Object transforms, meshes, materials and textures are done: see [visual.md](visual.md) and [material.md](material.md).
