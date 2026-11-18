# Render order

The order the exe draws a frame in: which passes run, which lists feed them, how the lists are sorted, and which draw states apply. Traced from `ZOMBI.exe` on 2026-11-10 (the user's report: particles under translucent surfaces, fire under the sky). [V] is read in the decompile, [I] is inferred. The shaders and states of each draw are in [material.md](material.md), [lighting.md](lighting.md), [vfx.md](vfx.md) and [postprocess.md](postprocess.md); this file is only the order.

**Summary.**

- The engine's order already followed the exe's rule for the transparency list: a draw's **ZList first, then back to front by the view depth of its bounding centre** (`0x4D10D0`, `0x4A9F40`). An item whose centre is behind the camera sorts as the nearest of its ZList. The two reported symptoms come out of that rule applied to the data (section 6), so the engine reproduces them and the original should too; they need a retail check, not a code change.
- One real order difference was found and fixed: the exe draws the **smog after the sky** (the sky is fogged by the smog), the engine drew it before.
- A second, minor one: a `.par` older than resource version 52 has the item's default ZList 3, not 0. None exists (all 763 shipped `.par` are version 53), so nothing changes.
- Neither change alters any of the 236 regress renders: no case has a SkyMat sky and smog in view together (the 41 cases with a smog volume render the same in both orders, pixel for pixel, bar 2 pixels of the burning-barrel case's usual noise).
- Since 2026-11-11 the engine mirrors the sort itself: the G-buffer and transparency lists are lists of render items (an item's draws drawn together), keyed by `0x4D10D0` and sorted by `0x4A6BA0` (exchange sort below 60 items, radix from 60), checked against the exe's own routines under an emulator (section 3); the draw mask's bit `0x4000` selects the pass's depth state; a particle system is one item and each mesh of a mesh emitter a child item of it, keyed by the item's volume (section 7 (2)). What isn't (the collection order the ties depend on, the `0x800` and `0x1000` lists) is in section 7 and [deviations.md](../deviations.md) T312.

## 1. The frame

`0x47FD00(view)` renders one view's scene: the main view, each face of an environment light's capture (`0x4B2ED0`) and the minimap's picture in picture (`0x480830`) all go through it. After it the post chain (`0x4B8F70` → `0x4B9120`) and the HUD ([fire.md](fire.md)) run. In order [V]:

| Step | Exe | What | Engine (`Render/Metal`) |
|---|---|---|---|
| 1 | `0x47DDD0` → `0x47D990` / `0x47D820` | The view's visibility: sectors, portals, frustum; each visible item goes through the view's add (vt+8, `0x4A93C0`) into the lists of section 2 | `Scene.mm` (`updateSectors`, `visible`) |
| 2 | view vt+`0xC` (`0x4A9C40`) | Sorts the lists (section 3) | `Forward.mm` sorts the transparency entries; the other lists aren't sorted (section 7) |
| 3 | `0x4B3F30` | Spot shadow maps | `Shadows.mm` |
| 4 | `0x4BA7E0` (settings `+0x264`) | Reads the last frame's luminance for the exposure | `PostProcessing.mm` |
| 5 | `0x47F960` → pass `+0x2EFC` (`0x4CA310`, mask `0x20`) | The G-buffer: list `+0x10`, then `0x47FAF0`: pass `+0x2EF4` (list `+0x738`, flag `0x40`), the CrackDirt passes `+0x2F10` (lists `+0x760` flag `0x400`, `+0x774` flag `0x200`), the texture projectors (`0x4BD580`, `0x4BD680`, `0x4BD650`), "FillHole" (`0x4BCA80`, [lighting.md](lighting.md)) | `Renderer.mm` G-buffer pass, decals, `Projectors.mm` |
| 6 | `0x4AEF60` | The light pass: the spot shaft volumes (`0x4C8510`, into the shaft target; flag `0x240` spots), AO (`0x51A6B0`, never for ZOMBI; apply `0x51A570`), then every deferred light of the list in order: environment lights (`0x4B1490`, `0x4B30E0`, `0x4B1AB0`), omni (`0x4AF640`), spot (`0x4AFD20`, `0x4AE5A0`), the sun (`0x4B0330`) | `Lights.mm`, `Shadows.mm`, the shaft pass |
| 7 | pass `+0x2EF8` (`0x4C9000`, mask `0x100`) over list `+0x74C` | Items with render flag `0x100`, split off the G-buffer list by `0x4A9BC0` ([V] the first-person arms, whose draw mask `0x100` is the depth range: [visual.md](visual.md), How the parts draw) | in the G-buffer (the arms are drawn there; no order difference shows) |
| 8 | pass `+0x2F14` (`0x4C9330`, mask `0x1400`) over list `+0x788` | Items with flag `0x1000`; in forward mode (`+0x3E0` = 1) also the `0x200` / `0x400` ones | none of the shipped classes was found to set `0x1000` [I] |
| 9 | `0x4862E0` → `0x4C3550` | The fog quad (settings `+0x2DC`), then the G-buffer targets are released | `Renderer.mm` "fog" |
| 10 | pass `+0x2F18` (`0x4CA150`, mask `0x20000`) over list `+0x126C` | **The sky** (SkyMat layers). Its begin (`0x4CA240`) sets no depth state of its own: the draws take the context's state by their draw mask (section 4) | `Renderer.mm` "sky" |
| 11 | `0x4BE4B0`, pass `+0x2F20` over list `+0x130C` (flag `0x2000`), `0x4BE060` | **The smog**: the fog constants, the smog volumes into the smog buffer, then "Smog Final" (`0x4BE060`). Only when the list isn't empty and the settings' smog bit (`+0x2B4` & `0x20`) is set | `Renderer.mm` "smog objects" / "smog" (since 2026-11-10 after the sky) |
| 12 | `0x4AA9A0(·,0,0)`, `0x48E550(0,0,0)` | The 2D entries drawn before the transparency | `UserInterface.mm` |
| 13 | `0x4AB290(0,1,0,0)` ("MSAA color resolve") | The colour resolve (the engine doesn't use MSAA) | n/a |
| 14 | `0x4BE4B0`, pass `+0x2F04` over list `+0xB1C` ("EarlyTransparency result") | **EarlyTransparency**: the list of items with flag `0x800`, by the transparency pass class | no producer of `0x800` found [I] (section 7) |
| 15 | `0x4809E0` | `0x480540`: when any collected item has render flag `0x4000000` (a refracting SplashRabbids layer) the back-buffer copy target (`RenderTargetID_CopyBackBuffer`) is made and cleared once; then the **Transparency** list (pass `+0x2F04`, list `+0xEB0`, flag `0x8`, "Transparency result"); the smog buffer is released (`0x4BE020`) once the list is drawn: until then the forward draws that keep `USE_SMOG` (the pass's begin `0x4C96C0` adds it to their mask while the buffer exists) read it themselves, after their fog and before their pack ([lighting.md](lighting.md), Fog and smog); the depth resolve (`0x4AB290(1,1,1,1)`); the copy target is released ("Refract : back buffer copy") | `Forward.mm` |
| 16 | the shafts' render instance | Appended after the transparency list's sort, so it draws **last** of the list (`0x4C8DC0`): the shaft target screen-blended onto the scene ([lighting.md](lighting.md), Volumetric shafts) | `Forward.mm`, after the entries |
| 17 | `0x4B8F70` → `0x4B9C20` / `0x4B9120` | The post chain: pass 0 (AA), pass 1 (`postprocess_main.fx`: refraction, DOF, remanence, bloom, lens flare, noise, grade, vignette; the effects' own draws first, in slot order: slot 17's downscale, bloom, DOF, refraction, noise, remanence's accumulation draw `0x5202E0`, zoom blur), pass 2 (chromatic aberration); the order inside pass 1 is in [postprocess.md](postprocess.md), Main pass order | `PostProcessing.mm`, `PostEffects.mm` |
| 18 | `0x4C1050` | The HUD: the FIRe players draw into the post chain's output (depth always, no writes) | `UserInterface.mm` |

A render instance with a lightmap takes it (or, for a type 3 entry, its three RNM maps, stages 9 to 11) when the instance is made (`0x5297C0`), so the G-buffer and the lit forward draws of BasicRabbids read them at the pixel stage: `USE_LIGHTMAP` or `USE_RNM` in the instance's define mask, [lighting.md](lighting.md#rnm-lightmaps-type-3-use_rnm). The engine binds the first map at texture 1 and the other two at 5 and 6 of those draws (`FrameBuffers.mm`, `drawItem`).

The G-buffer pass context is made by `0x4CA310`; `0x4CA6D0` and `0x4CB3F0` make two more mask-`0x20` passes (used in forward mode, `+0x3E0` = 1) [I].

## 2. The lists

Each item (a render instance: a mesh instance, a particle system, a sprite pack, a light) carries render flags (`+0x10`), the OR of its materials' pass masks (`0x4D0AB0`; BasicRabbids `0x500A50`, SplashRabbids `0x5034B0`, particle systems `0x4DC8F0`, Projector `0x4FE890`, BasicOpaque `0x49BF00`). The view's add (`0x4A93C0`) puts the item in every list its flags name [V]:

| Flag | List (view +) | List class (vtable) | Consumer |
|---|---|---|---|
| `0x20` | `+0x10` | `0xC6B170`, sort `0x4A9F40`, **front to back** | the G-buffer |
| `0x8` | `+0xEB0` | `0xC6999C`, sort `0x4A9F40`, **back to front** | Transparency |
| `0x800` | `+0xB1C` | `0xC6999C`, back to front | EarlyTransparency |
| `0x1000` | `+0x788` | `0xC6999C`, back to front | pass `0x1400` |
| `0x200`, `0x400` | `+0x774`, `+0x760` | `0xC6B190` (sort `0x4AA3F0`) | the CrackDirt decal passes |
| `0x10`, `0x10000`, `0x80000`, `0x100000` | `+0x1244`, `+0x1258`, `+0x12E4`, `+0x12D0` | plain lists (`0xC6B160`) | the refraction pass (postprocess), and passes with those masks (`0x4C9C10`, `0x4CAF90`, `0x4CB110`): `0x80000` is K3D_material_PostProcessMask's (the post chain's mask texture, drawn first by `0x4B8950`: [postprocess.md](postprocess.md), PostProcessMask; engine `PostProcessing.mm`), `0x100000` K3D_material_LDRBloom's (the bloom's batch buffer, drawn in `0x4BAC30`: [postprocess.md](postprocess.md), Bloom; engine `AmbientOcclusionBloom.mm`) |
| `0x20000` | `+0x126C` | plain | the sky |
| `0x2000` | `+0x130C` | plain | the smog volumes |
| `0x4000`, `0x8000` | `+0x1294` (`0xC6B180`, sort `0x4A9F20`), `+0x12A8` | lights | the deferred and forward light lists |

A plain list is drawn in the order the collection filled it (the sector traversal, then each sector's items in their own list order: the light lists follow the traversal's pair order since 2026-11-11, [lighting.md](lighting.md), Which lights draw where; the draw lists don't: not mirrored, which matters only for equal sort keys). The pass loop (`0x480EF0`) walks a list front to back in array order and draws each item's draw records (`0x480F70` → `0x5A6200`) in the item's own order: a whole item, all its layers, is drawn before the next item starts [V].

The pass class of Early and late transparency is the same, `0x4C95A0`, with pass mask `0x808` (bits `0x8` and `0x800`): both lists draw with one state setup (`0x4C96C0`). Which classes produce `0x800` wasn't found (section 7).

## 3. The sort

`0x4A9C40` calls each sortable list's vt+8, `0x4A9F40` [V]:

- Each entry's **key** (`0x4D10D0`) is `(bits(f32) >> 3) | (ZList << 29)` where the float is `view depth` for a front-to-back list and `2 × far − view depth` for a back-to-front one (the list's sign field `+0x14`: +1.0 or −1.0; `far` is `DAT_00D94460 + 0x11C`). The view depth is `row2(view matrix) · centre + translation` (`DAT_00D93CA0 + 0xE8, 0xF8, 0x108, 0x118`): the distance along the view axis. The centre is the item's volume centre through its matrix (`volume vt+0x10`, `0xB66800`: matrix × the volume's local centre), or the item's `+0x50..0x58` without a volume. The float's bits keep the order of positive values, and `>> 3` drops the lowest three: depths within 2 mm of each other at 1,500 m tie. ZList is the item's `+0x92` (the `.vii`'s `u8_ZList`, the `.par`'s, the `.trl`'s, the effect's; the item constructor `0x4D0790` defaults it to **3**).
- The entries are sorted **ascending by key** (`0x4AA410` → `0x4A6BA0`): fewer than 60 entries by an exchange sort (`0x4A6C30`: the later of two equal keys can end up first), 60 or more by a four-pass byte radix sort (`0x4A7860`, `0x4A7790`, `0x4A7930`, `0x4A7A00`: stable). Sorting planes (an item's `+0xB4`, the `.vii`'s `useSortingPlane`) put an item in a BSP-style tree; all shipped `.vii` have none.
- So a **transparent list draws ZList 0 first, then 1, … 7; inside one ZList, the farthest centre first**. An item whose centre is behind the camera has a negative depth and sorts as the nearest (`2 × far − depth` is the largest): a large card or dome centred behind the viewer draws **over** everything else of its ZList, and as the viewer turns it flips (known-bugs.md #16 is the same effect).
- The engine does this in `Renderer::encodeForward` (transparency) and the G-buffer pass of `encodeScene` with `k3d::renderListKey`, `renderListDepth` and `renderListSort` (`K3D/WorldVisuals.h`): the entries are render items (all the draws of a scene instance, a run-time visual, or a particle system, which draws its elements in order, `0x480EF0`), each keyed from its centre and ZList, and the keys sorted exactly as `0x4A6BA0` does. `tools/render_sort_golden.py` runs `0x4A6C30` and the four radix passes under Unicorn on 172 key sets with many ties; `zd_dump --check-render-sort` (regress `render_sort`) compares the engine's order on all of them (0 differ). The keys' depth is the exe's `x * m02 + y * m12 + z * m22 + m32` with the camera's forward axis for the column and `2 * far - depth` for the back-to-front list; `far` is the camera's far plane. The G-buffer list is the same sort with the near end first. `ZD_LIST_COLLECTION_ORDER=f` / `g` (diagnostic) keeps the transparency list's old order (a stable sort by ZList and exact depth) / the G-buffer's collection order, to tell which list a render difference comes from; `ZD_LOG_FORWARD=1` prints each entry's key and item.

## 4. Draw states

- **Depth.** `0x4ABA00` builds six depth states per variant (`0x14FC + (variant + mode × 20) × 4`, set by `0x4AC8F0(mode, variant)`): mode 0 compare ALWAYS, no writes; 1 LESSEQUAL, no writes; 2 GREATER, no writes; 3 ALWAYS with writes; 4 LESSEQUAL with writes; 5 ALWAYS with writes [V for the table, I for reading the word's bits as compare and write]. The transparency pass sets mode 1 (`0x4C96C0`), so **a transparent draw is depth-tested and never writes depth**; only the refraction back-buffer copy writes (mode 4).
- **Per draw** (`0x5A6200`, `0x5A5EC0`, `0x5A5B80`, `0x5AF770`): the draw record's mask (`+0x70`; [I] the instance's `.vii` `fileDrawMask` after the view's mask, `0x47F5E0`) bit `0x4000` (`DAT_00D9B54C`, set by `0x475BE0`) chooses the context's `+0x224` (the pass's mode 1 state) over `+0x220` (mode 0: no depth test, no depth writes); the G-buffer list's begin (`0x4BCD00`) sets `+0x220` / `+0x224` to depth states of variant 2 modes 0 / 1 (`+0x1504`, `+0x1554`) and `+0x228` / `+0x22C` to variant 3 (the `0x1000000` stencil of the texture projectors), the transparency pass's (`0x4C96C0`) `+0x220` / `+0x224` to `+0x14FC` / `+0x154C`. bit `0x1000000` (`DAT_00D9B558`) picks `+0x228` / `+0x22C` when the pass set them (the texture projectors' stencil, [gore.md](../gameplay/gore.md) 6.3). `0x014E4235` and every other mask in the Palace, Safe House, Supermarket and Front Gates scenes have `0x4000`, so those draws test depth. A census of all 27,446 `.vii` finds one without it, `AsymetricExclusionZone.vii` (`0x014E0235`); the engine reads the bit (`DrawItem::depthTest`) in the G-buffer pass (a state of ALWAYS, no depth writes, the stencil as before: `gbufferStencilNoDepth`) and in the transparency list (`depthAlways`). The draw masks of particle systems (`0x014E4231`), trails, effects and sprite packs are taken as having it [I].
- **Blend.** Per material: the layer's blend state (`0x4AB7F0`), not the pass's. The transparent list's are in [material.md](material.md) (BasicRabbids transparency, SplashRabbids blend modes 1 to 4).
- **Cull.** The draw mask's `0x4` and the material's double-sided flag, in every pass (material.md).

## 5. What lands where (the engine's reading of the exe)

| Thing | List | When |
|---|---|---|
| Opaque and alpha-tested BasicRabbids, BasicOpaque, SplashRabbids blend 0, particle systems whose element material is blend 0 | G-buffer (`0x20`) | step 5 |
| CrackDirt decals, texture projectors | decal passes | step 5 |
| Fog, then the sky (SkyMat), then the smog | | steps 9 to 11 |
| BasicRabbids with transparency ≠ 0 (glass, puddles, fake lamp glows, bus windows), SplashRabbids blend 1 to 4 (fog cards, smoke planes, clouds, water, fire planes, pickup glows, spot glows, rain), particle systems, trails, effects, GPU sprite packs, Projector layers | Transparency (`0x8`) | step 15, sorted |
| Refracting SplashRabbids layers (render flag `0x4000000`) | Transparency, each with its own back-buffer copy | step 15 |
| The shaft target | after the sorted list | step 16 |
| K3D_material_Refraction layers (the heat-haze perturbation), lens flares, bloom, vignette | the post chain | step 17 |
| FIRe, the cinematic bars | after the post chain | step 18 |

SplashRabbids cloud layers (`CloudSkyFoggy`, `Pr_Gen_Sta_Clouds_moving`, `VFX_Lightning_Background*`) are **transparent-list items**, not SkyMat: they sort with everything else by ZList and centre. The SkyMat sky itself (step 10) is under the whole transparent list.

## 6. The reported symptoms, on the data

`ZD_LOG_FORWARD=1` (with `--screenshot` or the window) logs the sorted transparency list of each frame: ZList, view depth and what it is. Cases (the regress inputs; cameras `x,y,z,yaw,pitch`):

- **Market barrel on fire** (`M02_SupermarketEXTtoSupermarketSAS1`, the `barrel_market_burning` run, camera −13.6,100.9,1.3,138,−12): ZList 2 `Pr_Gen_Sta_Clouds_moving($E0)` (`Wa_Overcast_02`) first; ZList 3: the bus and police-car glass, the pickups, `VFX_AmbSmoke_01`, `VFX_Spray_Generic_Barrel` mist (depth 2.9) and last of the 3s `Pr_Gen_Sta_Clouds_moving` (`Wa_Overcast`, depth **−20.7**, behind the camera); ZList 4 the fog volumes; ZList 5 the barrel's fire and smoke, last. The cloud dome draws over the ZList 3 mist and glass; the fire (ZList 5) is over everything.
- **Front Gates helicopter** (`M04M05_FrontSwamptoFrontGates`, camera −17.5,24.3,1.6, pitch 8): at yaw 297 the wreck's fire (`VFX_FireHelico`, ZList 4, depth 18.8) is drawn before `VFX_Fog_ShapeBigOpaque_01` (ZList 4, depth **−34.2**, its centre behind the viewer), so the fog card covers the flames; in the `barrel_fire` view (yaw 117, pitch −14) the same card is at +31 m and draws first, under the fire. The glass of the wreck (`HelicoChinookGlassesCrashed`, ZList 3) is always under the flames (ZList 4).
- **Palace fire room** (`/Buckingham_Palace/MAP_Topo/`, camera −310,79,7,78,0): the room's fire planes and smoke are ZList 3, `FireBuck` ZList 4, the `VFX_RedRoom_Distortion` heat haze ZList 5 over them. A ZList 3 cloud dome behind the camera (as in the market) would draw over the ZList 3 fire.

So fire and particles end up below a translucent surface or the clouds when the surface has the higher ZList, or the same ZList and a centre nearer to the viewer, including a centre behind it. Both are the exe's rule. Whether retail looks the same depends on the same data, which the engine reads from the same files.

## 7. What the engine doesn't mirror

Each is [I] and listed in [deviations.md](../deviations.md) T312.

1. **The collection order of equal keys.** The sort is the exe's (section 3); what a tie between two *different* items comes out as depends on the order the view collected them in, which in the exe is: the sectors the traversal recorded (`0x47D990`, the engine has them in order as `SectorView::pairs`), each sector's item array in the order of the item's `+0x64` (its view distance: `max axis scale of its matrix x its volume's radius x 100 x the .vii's +0xA8`, set at `0x4D1E00`, default 10,000; the array is kept sorted by insertion at `0x4A1CC0`, so equal distances end in reverse insertion order, and re-sorted by `0x4A25C0` when the distance changes), an item kept once (the frame's stamp at `+0x14`). The engine has each item's `+0x64` now (`DrawItem::viewDistance`, T320) and the traversal's sector order, but not the sectors' item arrays (their insertion history, and the re-sorts when a distance changes, decide the order of equal distances), so it collects in its own order (the scene's instances in load order, then the run-time objects', particles, trails, effects, sprites), so a tie of two items comes out in that. A `ZD_LOG_FORWARD` census of the last transparency list of 55 regress renders (61 lists: the barrel, flare, fire, hud, inventory, ui, water, weather and Safe House families) found ties between different items in 19 of them: the two eyes of a zombie (equal depth by symmetry), the Ticket gates' glass panes and the ceiling neon lights (planes at one depth, not overlapping), the DRC pickup's two additive layers (blend 3 and 4 of two items at one place) and the Safe House door's two glass panes. None changed a render between the engine's collection order and the old stable order, and the exchange sort leaves no order between different items that the collection order doesn't decide, so the ties are the one place a different collection order could show.
2. **A particle system's centre** (traced and mirrored 2026-11-13, [vfx.md](vfx.md) The volume). The item's volume is the box `0x538730` / `0x538C70` hand to its volume object, in the object's space, and the key reads its centre through the item's matrix (the object's): `vfx::itemCentre`. Before the preparation hands it over (an object whose sectors the gate `0x602FE0` hasn't passed) the volume is a point at the object's position, which is the old centre. A mesh emitter's meshes are child items (`0x4DCAA0`, `0x4A93C0`) keyed on their own: the same volume through the identity matrix, or the emitter's for an emitter-space emitter, with the system's ZList (`vfx::meshItemCentre`; known-bugs.md #256). The same volume is the item's cull (`0x47D820` -> `0xB70D30`), which its mesh children skip.
3. **EarlyTransparency (`0x800`) and the `+0x788` list (`0x1000`).** Census of the exe for the stores of these bits in a render item's flags (`+0x10`, built by `0x4D0AB0` from the material template's `vt+0x68`, the attachments' `vt+0x14` and the constants `0x60` / `0x80`): no instruction stores an immediate with `0x800` or `0x1000` into `+0x10`, and none of the template mask functions (BasicRabbids `0x500A50`, SplashRabbids `0x5034B0`, particle systems `0x4DC8F0`, Projector `0x4FE890`, BasicOpaque `0x49BF00`, SkyMat, CrackDirt, GPUSprite, Refraction) builds them. The one `0x800` found, `0x4CD680` (a K3D object's own mask, `+0xC`, starts at `0x801` before its layers' masks are ORed in), is not read into an item's flags by any path traced; so both lists stay empty [I].
4. **The `0x400000`, `0x8000000`, `0x40000000` lists**: no producer found, no consumer reproduced.

## 8. Retail checks

1. Front Gates, camera at the barrel (−17.5, 24.3, 1.6): turn slowly around the burning Chinook and watch the fog over the flames; it should flip as the large fog cards pass behind the viewer (the engine does).
2. Market, the burning barrel (M02, outside the supermarket): the mist from a shot barrel and the glass against the clouds; the dome should draw over ZList 3 effects when you face away from its centre.
3. Palace fire room from outside, with the cloud dome in view: whether the clouds ever cover the fire planes (ZList 3).
4. Any smog scene (Front Swamp tunnels): the sky seen through a smog volume should be fogged.

5. A draw whose `.vii` lacks mask bit `0x4000` (`AsymetricExclusionZone`, if a level places it): in the original it is drawn with no depth test; the engine does the same since 2026-11-11, which no retail screenshot of the shipped scenes shows.
6. Two translucent effects at one place with equal ZList (a fire and its smoke on one object): the order they draw in comes from the order the view collected them (section 7, 1); if retail shows the other order, that collection order is what to look at.

## Addresses

`0x47FD00` scene render; `0x47DDD0` visibility; `0x4A93C0` add to lists; `0x4A9C40` sort the lists; `0x4A9F40` list sort; `0x4A9F20`, `0x4AA3F0` the other list sorts; `0x4AA410` sort tree; `0x4A6BA0` / `0x4A6C30` / `0x4A7860` the key sorts; `0x4D10D0` key; `0x4C29B0` the base item's key; `0x47F960` G-buffer; `0x47FAF0` G-buffer targets and decals; `0x4AEF60` lights; `0x4862E0` fog; `0x4BE060` smog final; `0x4809E0` transparency; `0x480540` back-buffer copy; `0x480EF0` pass loop; `0x4C95A0` / `0x4C96C0` transparency pass and begin; `0x4CA150` / `0x4CA240` sky pass and begin; `0x4ABA00` depth states; `0x5A6200` draw.
