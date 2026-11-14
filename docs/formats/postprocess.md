# Render settings and post-processing

Status: render settings are read through the post-process object, and every world and `.rdp` in the game checks out against its reference table. Settings combine like the original: world modifiers by priority per parameter group, with the render-parameter volumes weighted by where the camera is in their boxes and composited over them. Implemented: bloom (with its depth fog and feedback), lens flares (with the lens dirt restored, deviations.md #3), depth of field, radial zoom blur, edge anti-aliasing, refraction, the colour remap (with `.crv` curves), desaturation, noise, fullscreen colour, the vignette and chromatic aberration, in the original's pass structure. The worlds' render-parameter blocks a script switches (the fades, the cinematics', the scopes') and the timed cross-fades between a group's blocks run (see Timed cross-fades). Not yet: remanence, zoom blur extended, and a vignette fading between two textures. The regular fog is in lighting.md. The other effects are switched on by no shipped settings.

## Where the settings come from

Render settings blocks (read by `0x48A200`; see [lighting.md](lighting.md) for the lighting and HDR parts) come in three places:

- **World modifiers**: `.rdp` files (tag `RDP`) in a world's `.mdf` list (reference role `0x10028 | n << 16`); 141 of the 479 `.rdp`. The world code sets component flag `0x40` on them (`0x6A2C40` and siblings). They're global: every frame the applied ones are added to the priority list (`0x63B910` → `0x6A2270`). The Safe House `_LGT` world's is `MSafeHouseRo_Topo_LGT.rdp`: priority 42, groups `0x14000041` (viewport, AA, vignette, chromatic aberration), ambient (38, 38, 38), vignette `LGT_vignette.tex` with strength 1.3, centre 0.48, width 0.52, chromatic aberration 0.5, AA on.
- **Object volumes**: `.rdp` files an object carries as component class 40 (constructor `0x746EE0`, load callback `0x7ABCA0`); 338 of the 479. The file is the 18-byte modifier header, the settings block, then, for modifier version > 1, `m_boxNear` and `m_boxFar` (3 floats each, the last 24 bytes): half-extents of an inner and an outer box centred on the object, in its local, scaled space. The Safe House room's is `rdp_MSafeHouseRo.obj` in the `_LGT` world (object scale 13.2 × 1.65 × 5.3, so the boxes span about 63 × 70 m inside, 74 × 77 m outside): priority 64, layer 2, groups `0x100487` (viewport, colours, fog, bloom, grade, slot 10), ambient black, light factor 0.5, colour remap with the `New_MSafeHouse_R/G/B/RGB.crv` curves, saturation 0.55, bloom with depth fog.
- The kit worlds' world modifiers: every mission state loads `MAP_kit.wog` (through the area's Common group), and its `_kit_RDP.wor` applies `Culling.rdp` (group `0x10` only, priority 100: the camera's clip planes 0.03 to 1500 m) and `_kit_PC_character.wor` `_kit_PC_character.rdp` (the viewport mask and shake, priority 21); their other modifiers wait for scripts. The engine loads these modifiers with every scene, without the kit worlds' objects.
- The worlds' own settings blocks (section 1, after the four editor views). They aren't a source in `0x6A6940`: the base is a built-in defaults block (`mgr+0x4A70`, priority 0, every group). That the world blocks go unused is inferred, not traced; scripts (`WOR_Ambiant*/Fog*/Hdr*Set`) can change the base.

**Applied at start.** The modifier header's `mu32_Flags` bit 0 decides whether a modifier is applied when the level loads (`0x63EBC0`: apply flag 2 = bit 0, render flag 8 = bit 2). Scripts switch it later with `MDF_ControlApplySet` (`0x752A30`). 62 world modifiers are applied at start (essentially every world-wide `_LGT` block); the other 79 are screen fades, scopes, cinematics and the like. 332 of the 338 object volumes are applied at start. In the engine every world's block is a modifier (`rdp::Modifier`, `rdp/modifier.h`) that `WOR_MDFGetByID(0x28, id)` finds and `MDF_ControlApplySet` switches; the object volumes are the scene's, applied at start (deviations.md T165).

The many `RDP_FlashLight_*` volumes aren't tied to the torch: they're ordinary volumes that set ambient 0 and the light factor (0.1 to 0.75), which only scales lights with flag 8, the torch's among them. They set the torch's strength per area.

## How settings combine (`0x6A6940`)

Every settings block starts with `u32 version, u8, u8 priority (+1), [v > 0x11] u8 layer (+4), u8 viewport mask (+2), u8` and, after the post block, has `u32 groups (+0x10)` (default `0x3FFFFFFF`; bit 13, HDR, is always cleared for version > 0x13) and two floats, fade in (`+8`) and fade out (`+0xC`). The groups say which parameters the block overrides:

| Group | Parameters | Effect bit |
|---|---|---|
| `0x1` | viewport mask | |
| `0x2` | colours: `+0x9C` (the background colour), ambient, `+0xA4`, light factor, the precomputed light's four group factors (`+0xB0..+0xBC`, [lighting.md](lighting.md), Precomputed-light groups), environment intensity, rim colour (`0x6AA330`) | |
| `0x4` | fog (`0x6AB320`) | |
| `0x8`, `0x10`, `0x20` | `+0xC8..+0xD0`, `+0xD4..+0xF8` (the camera block: clip planes and object distances, lighting.md), `+0x200..+0x20C` (copied) | |
| `0x40` | anti-aliasing, settings `+0x1DC..+0x1F8` (copied) | `0x2` when `+0x1DC` ≠ 0 |
| `0x80` | bloom, including its depth fog (`0x487A60`) | `0x1` |
| `0x100` | DOF (`0x6A8D70`) | `0x4` |
| `0x200` | refraction | `0x8` |
| `0x400` | colour remap + saturation (`0x487E20`) | `0x10` |
| `0x800` | noise (`0x6A9110`) | `0x20` |
| `0x1000` | remanence | `0x40` |
| `0x2000` | HDR (never overridden) | |
| `0x4000` | zoom blur | `0x100` |
| `0x8000` | box blur (slot 9) | `0x200` |
| `0x100000` | digital glitch (slot 10) | `0x400` |
| `0x400000` | shake | `0x800` |
| `0x1000000` | zoom blur extended | `0x1000` |
| `0x2000000` | TAA | `0x2000` |
| `0x4000000` | vignette (`0x6A94F0`) | `0x4000` |
| `0x8000000` | fullscreen colour (`0x487FB0`) | `0x8000` |
| `0x10000000` | chromatic aberration (`0x487DF0`) | `0x10000` |
| `0x20000000` | the border: the cinematics' bars (`0x489070`; The border, below) | |

The effect mask of the view's settings is rebuilt from the groups every frame: each group's winner supplies its effect bit.

**Global sources.** For each group, the highest-priority source that claims it wins: the base, then the applied world modifiers in world order (on a tie the later one wins).

**Volumes.** Each frame every applied object volume gets a weight from the view's camera position (`0x747600`, not the player's): in the object's local, scaled space, per axis `saturate((far − |q|) / (far − near))`, and the smallest of the three. So the weight is 1 inside the inner box and falls linearly to 0 at the outer box. For each group, the volumes that claim it are stacked by layer, highest first (`0x6ACED0`): each layer only covers what the layers above left (`acc += layerSum · rem; rem = max(0, 1 − acc)`), the weights are then normalised to shares, and the group's coverage is `C = min(Σ weights, 1)`. `0x6AC490` builds one composite block from them:
- colours, fog, bloom and grade are the share-weighted sums of the volumes' values (bloom and grade only from volumes with that effect on). The grade's curves are summed at 16 points (`x = i/15`) into 16-point linear curves;
- any other group a volume claims comes out with neutral values and its effect off. 66 volumes claim AA and the vignette this way, so inside them, when their priority wins, those turn off;
- the composite's priority is the highest priority of the volumes feeding colours, fog, bloom or grade, and its fade times are 0.

The composite then competes with the global sources. Where it wins a group, the result is `lerp(previous, composite, C)`, where previous is what the group was when the composite took it (the global winner, walking in from outside). Leaving a volume switches back at `C ≈ 0`, so the ramp between the boxes is what makes volumes smooth; their own fade times are never used.

**Per view** (`0x607270` → `0x6A6940(view, CAM view +0x174)`): every CAM view with a display entry has its own composite (`mgr + 0x770 + view × 0x10C0`), weighted at its own camera (`0x6ACED0`, the render view's `+0xB8`), built only while the CAM view is on (`+0x174`, `lynutils::DisplayInterface` vt+`0x40`, which the views manager sets for each view). Reset (`0x48A7A0`) to priority 0, viewports 0xFF and no groups, it takes from the group-0 volumes (`0x6AC490`) their viewports byte and group bit 0: each with a share and a layer above the composite's `+4`, which that branch leaves at 0, so the last of them in the stacked order (known bug #198). The view's update then skips the composite like any block whose viewports byte lacks the view's bit: the level's volumes are 0xF1 (views 0 and 4–7, 418 of the data's blocks), so the minimap's picture in picture (view 1) never takes a room's bloom, grade or vignette. The engine keeps the composite out of a view the same way (`settingsAt`, `viewIndex`).

**Blending a group** (the per-group functions in the table): values are interpolated; an effect that's off on one side fades from or to the **neutral** block (`mgr+0x4310`) and stays on until the blend finishes. Neutral values: bloom threshold (1, 1, 1, 1), weights 0, aspect 1, radius 8; no remap curves, saturation 1; noise 0; vignette strength 0, centre 0.5, width 0.5, no texture; fullscreen colour alpha 0; chromatic aberration 0. Other details: bloom switches are OR'ed and its depth-fog colours blend per byte; the grade blends two curve sets (`y = lerp(from_c(x), to_c(x), b)`, then `|lerp(fromMaster(y), toMaster(y), b)|`); fullscreen colour fades by alpha (the side without it takes the other's colour with alpha 0); the vignette keeps the old texture as `+0x2D0` of the post settings (`+0x4F0` of the view's block: its blend, `0x6A94F0`, writes `this+0xC`) and blends the two by `+0x2D4` (`ENABLE_VIGNETTING_BLEND`); the bloom blend writes its factor at `this+0xB0`, which is `+0x2D0` of the **block** (the LDR bloom's multiplier, below); AA and the copied groups switch instantly.

**Timed cross-fades.** When a group's global winner changes, it fades linearly in engine seconds from the current output: over the incoming source's fade in if the winning priority rose or stayed equal, the outgoing one's fade out if it fell. Only script-driven world modifiers change winners. 52 of the 62 world modifiers applied at start have 2 s fades, which the original also plays from the defaults when the level starts.

The bookkeeping, per view (`mgr + view × 0x10C0`): each group's entry (`+0xED0 + g × 0xC`: the block it shows, the fade's start on TIME's clock `DAT_00D93A58`, its duration) and the group's last highest priority (`+0x1038`). Each frame before the render, `0x6A6920` empties the frame's source list (`+0x4A78`) and the prepare pass (`0x63B910` → each world's `0x6A2270`) has every applied world block register (`0x747380`: a world's block, component flag `0x40`, goes in that list each frame; an object volume once in `+0x4A84`, until it's switched off, `0x747420` → `0x6ABBB0`). `0x6A6940` then takes the highest priority per group among the blocks the view sees (a block's viewports byte `+2` counts when its groups have bit 0; FadeBlack's `F3` is views 0 and 1, the scopes' `F4` the GamePad's view 2), compares it with the last one (rose or held: the incoming block's fade in; fell: the outgoing one's fade out), and walks the defaults then the list: each block with the group's priority that doesn't already show it takes it, its fade starting now (so on a tie the last one wins, its fade started again every frame: the group freezes). The blend factor is `t × lerp(from.strength, to.strength, t)`, `t = (now − start) / max(duration, 0.001)`, 1 when past or for a duration of 0; the strengths (`+0x24 + g × 4`) are 1 except the composite's, its coverage. The defaults block (`+0x4A70`) has fades of 2 s. `MDF_Setf` on a block sets its fade in (param `0x67`, `+8`) and fade out (`0x68`, `+0xC`), the precomputed light's group factors (`0x6E`..`0x71`, the settings' `+0xB0..+0xBC`) and the environment intensity (`0x72`, `+0xC0`) among many other fields (`0x7AA910`), in its settings at `+0x2C`, an object's volume as a world's block (the Safe House generator's events, [video.md](video.md), Parameter tracks); a world reinit (`0x7475B0`) restores a block's copy (header flag `0x10000`) and its file's applied flag (`0x63EBC0`).

**In the engine**: `k3d::RenderParamsManager` (`k3d/render_params_manager.h`) is the bookkeeping, updated for view 0 each frame after the prepare pass; the renderer blends each group from its previous block to its current one by the fade (`Renderer::setRenderParams`, `render/metal/view_settings.mm`), then the volumes' composite over that as before. Without a session (a `--wog` view, `--map`) the blocks applied at start are the sources, as before. What isn't mirrored (the snapshot, the composite outside the bookkeeping, the object volumes, the other `Setf` parameters): deviations.md T165. `ZD_LOG_VIEW=1` logs the groups still fading; `ZOMBI --headless --render-params` prints each group's block and fade as they change (regress `render_params_nightmare`).

**In the Safe House**: the world modifier (priority 42) gives AA, the vignette and chromatic aberration everywhere. Inside the room volume's inner box, which is the whole Safe House, the composite (priority 64, C = 1) gives colours, bloom and the grade; slot 10's group comes out neutral.

Two original bugs noticed here: a priority tie restarts the transition every frame (the group can freeze), and TAA's blend uses `1/b` instead of `1 − b`.

## The post-process object (`0x4D4180`)

Version 35 in all shipped data. The live object (`DAT_00d95050`, `view+0xA5A0`, constructed by `0x4B8170` on the post-parameter base `0x487390`) gets the combined settings by a member copy every frame (`0x51BB00`). Fields in load order (`readPost()` in `engine/src/engine/world/wor/world.cpp`, `read_post` in [tools/zombi/rendersettings.py](../../tools/zombi/rendersettings.py)):

| Offset | Read when | Meaning |
|---|---|---|
| `+0x2F8` | v ≥ 5 | effect mask (below) |
| `+0x4`, `+0x8` | | forced to 1 |
| `+0x30` | | luminance weights (0.2125, 0.7154, 0.0721) |
| `+0x40` | | bloom threshold `f4_Threshold` |
| `+0x90`, `+0x94` | `+0x94`: v ≥ 9 | bloom blur radius (`0x488A80`), and a `.crv` animating it (none shipped) |
| `+0x50`, `+0x54` | v ≠ 0 | bloom blur weights W (rgb) and A (alpha) |
| `+0xC`, `+0x14`, `+0x10` | v > 3 | stars, bloom feedback, god rays (each `& 1`) |
| `+0x64`, `+0x60`, `+0x68`, `+0x6C`, `+0x58` | v > 3 | star length, star gain, two bloom values (use not traced), bloom aspect |
| `+0x18`, `+0xA0..+0xAC` | v > 9 | auto-luminance threshold; luminance adaptation (`0x4BA7E0`) |
| `+0x5C` | v > 10 | `f4_BloomBooster.w`, the bloom feedback's blend factor |
| `+0x70`, `+0x74`, [v > 0x1F] `+0x78` | v > 11 | god rays |
| `+0x1C`, `+0x20`, `+0x80..+0x8C` | v > 0x1A | god rays |
| DOF switch, `+0xF0..+0x10C`, [v > 0x22] `+0x110` | v > 1 | DOF (below); the switch sets mask bit 2 |
| remap switch, `+0x138..+0x144` | v > 2 | colour remap curves red, green, blue, master; the switch sets mask bit 4 |
| `+0x124`, [v > 0xE] `+0x128`, [v > 0x19] `+0x16C` | v > 5 | saturation; `+0x128` the remap mask default; refraction flags (2 `REFRACTION_MASK`, 8 half size) |
| `+0x190`, `+0x194`, `+0x1A0` | v > 6 | remanence |
| `+0x174` | v > 7 | noise strength |
| `+0x1C0..+0x1CC` | v > 0xC | zoom blur |
| `+0x1E0..+0x1EC` | v > 0xD | box blur |
| `+0x1F4..+0x20C` | v > 0xF | digital glitch |
| `+0x220..+0x270`, `+0x254` | v > 0x11..0x13 | shake (a texture and four curves) |
| `+0x290..+0x2AC` | v > 0x14 | zoom blur extended |
| `+0x2B4..+0x2C0` | v > 0x18 | TAA |
| `+0x2C8`, `+0x2D8`, `+0x2CC` | v > 0x1B | vignette: flags, strength, texture |
| `+0x2DC`, `+0x2E0` | v > 0x1C | vignette alpha window centre and half-width |
| `+0x2E4`, `+0x2E8`, `+0x2EC` | v > 0x1D | fullscreen colour: flags (bit 2 ignores the mask), colour (bytes R, G, B, A), mask default |
| `+0x24`, `+0xBC`, `+0xB4`, `+0xB8`, `+0xC0..+0xD0`, [v > 0x20] `+0xD4` | v ≥ 0x1F | bloom depth fog (below) |
| `+0x2F0`, `+0x2F4` | v > 0x21 | chromatic aberration (`0x488A00`) |

At the end the loader sets `+0xD8` (the depth fog's runtime fade) to 1 if the depth fog is on. Anti-aliasing isn't in the post block: it's the settings block's `0x489BF0` sub-block (`+0x1DC` enable, `+0x1E0` flags, [block version > 1] `+0x1E4..+0x1EC` luminance weights, `+0x1F0` threshold, `+0x1F4` z weight, `+0x1F8` direction step).

## Which effects run: the effect mask (`+0x2F8`)

The post chain has 17 effect objects, created in this order by `0x4B8170` (slot i at `+0x340 + 4i`, on with mask bit i), plus a hidden slot 17, the scene downscaler (`+0x384`, `0x51BF10`), which runs when an effect asks for it (`0x20000`: bloom, DOF, remanence, zoom blurs, box blur, glitch). An effect runs when its bit is set and its own test passes (`0x4B90C0` clears the bits whose test fails).

| Bit | Effect | Test | Settings that switch it on (of 479 `.rdp`) |
|---|---|---|---|
| 0 | bloom + lens flares | a blur weight ≥ 1/255 (`0x4BC8A0`) | 279 (92 drive bloom) |
| 1 | AA | from settings `+0x1DC`, not the file's bit | 61 (59 with the group) |
| 2 | depth of field | always | 32 (27 with the group) |
| 3 | refraction | the view's refraction list isn't empty (`0x51F110`) | 10 (5 with the group) |
| 4 | colour remap + desaturation | a curve set, or `\|1 − sat\| > 1/255` (`0x51FA10`) | 245 |
| 5 | noise | `+0x174 > 1/255` (`0x5201C0`) | 5 |
| 6 | remanence | | 3 (2 with the group) |
| 7 | nothing: an empty stub whose test always fails (`0x5DC8C0`) | | 0 |
| 8 | zoom blur | | 3 (1 with the group) |
| 9 | box blur | | 0 |
| 10 | digital glitch / scan lines (`postprocess_DigitalGlitch.fx`) | | 0 |
| 11 | shake | a per-viewport mask not in the files | 1 |
| 12 | zoom blur extended | | 0 |
| 13 | TAA | | 0 |
| 14 | vignette | a texture set (`0x521F10`) | 66 |
| 15 | fullscreen colour | colour ≠ 0 (`0x522070`) | 29 (26 with the group) |
| 16 | chromatic aberration | strength > 0 (`0x5221D0`) | 58 |

Film grain is on in only 5 settings (`SEWER_RDP_Viv`, `05_LABO_SEWER_Gabarit`, `BPalace_exterior`, `RDP_Scanner`, `09_Test_Menu`), so it's almost never visible.

**PostProcessMask** (`0x4B8950`, called by the chain's run `0x4B8BE0` after the effects' tests `0x4B90C0` and before the passes `0x4B9120`): objects with `K3D_material_PostProcessMask` layers (68 materials: scanner-highlighted pickups and the like; [material.md](material.md#material-layer-classes-ot-0144) for the class and its draw) are drawn into a mask texture whose channels restrict the colour remap (and the desaturation, which shares its key), the box blur and the fullscreen colour: r, g and b. **When**: the effect mask (`+0x2F8`) has `0x10`, `0x200` or `0x8000`, the view's mask list is not empty (`view80+0x12EC`; the visible items of the layers whose enable `+0x180` is set) and `0x4B9D40` finds an effect to restrict (`post+0x3D4` non-zero). `0x4B9D40`'s inputs are each effect's mask default (the remap's `+0x128`, the box blur's `+0x1E8`, the fullscreen colour's `+0x2EC`, each blended with its group: `0x487E20`, the box blur's, `0x487FB0`, which also ORs the two sides' flags `+0x2E4`, bit 2 "ignores the mask") and `view80+8`, the channels the objects write: each mask layer's refresh (vt+`0x1C`, `0x4F42A0` -> `0x4F42C0`) sets or clears pairs of its bits, bit 1 / 2 for R = 1 / 0 (`+0x178` 1 / 2), 4 / 8 for G (`+0x174`), and for an active layer 0x10 (B = 1: `+0x17C` 1 or 3), 0x20 (B = 0: 2), 0x40 (4). An effect reads the mask when its default is at least 0.01 or an object writes 1 to its channel, and some object writes the channel (remap: bits 1 | 2; box blur: 4 | 8; fullscreen colour, unless its flags ignore the mask: any of `0x70`); otherwise its default is under 0.01 and nothing writes 1, and the effect is left out. **The texture**: `PostProcessMaskTex`, the scene's size, A8R8G8B8 (flags `0x10000`), cleared to R = the remap default, G = the box blur default, B = the fullscreen default (each x 255 + 0.5 clamped to 0..255 and rounded, `0x4B8950`; alpha 0), the scene's depth bound; the list is drawn by pass class `0xC6C274` (`0x4CAF90`; begin `0x4CB060`: depth state 1, LESSEQUAL without writes; blend state 0, then each layer's own colour-write blend state) with `PS_RenderMask` (`tech_RenderMask`: alpha clip, then the layer's constants). **The main pass** (`0x4B9120`, each pass, while the texture exists): for each of the three effects in the effect mask that the mask doesn't leave out and `0x4B9D40` set to read it, the key gets `COLOREMAP_USE_MASK`, `BOXBLUR_USE_MASK` or `FULLSCREENCOLOR_USE_MASK` (`+0x3E0..+0x3F4`), and the texture is bound as `samp_Mask` (slot 11; point sampler state 0): `postprocess_main.fx` reads `EffectMask = tex2D(samp_Mask, uv)` at the refraction's shifted uv and lerps the desaturation and the remap by `.r` (`lerp(c, effect, r)`), the box blur by `.g`, and multiplies the fullscreen colour's alpha by `.b`. An effect left out has its key cleared: the box blur's and the fullscreen colour's own, **the remap's slot 9's instead** (the box blur's, known-bugs.md #6: the remap then runs over the whole screen, unmasked). The mask texture is released at the chain's end and `post+0x3D0` reset. **In the engine**: `post_process_mask.mm` (`encodePostProcessMask`), run first in `encodePost` for `ViewSettings::effects & 0x8210`; the shader reads it through `FrameUniforms::mask`; the lists are `postProcessMaskItems` (the scene's parts) and `itemPostProcessMask` (a run-time item's active layers: a pickup whose material animation instance switches its layers, `visual_items.mm`). Shipped modes and what each does: 0 0 2 (65 layers): B = 0 over the object, R and G untouched (their pipelines' write mask has only B), so the fullscreen colour's alpha is multiplied by 0 on the object and the scanner's black overlay (`RDP_Scanner`, 174/255, mask default 1) leaves it clear; 0 0 1: B = 1.0 where the layer is enabled; 0 0 4: B through DestColor / InvDestColor; 2 0 2: R = 0 and B = 0 (the remap and the fullscreen colour both leave the object). Not mirrored [I]: the order of the refreshes that set `view80+8` (the engine folds the visible mask layers in list order each frame and keeps the word between frames, deviations.md T353); the box blur isn't drawn (no shipped settings), but its mask default and tests are read.

The **PC build's `LGT_vignette.PC.tdt` is blank** (all DXT5 blocks zero, every copy in every archive), so on PC the vignette is a flat ~5% darkening. See deviations.md #1 for what the engine does about it. `vignette_DA.tex` (used by `RDP_FrontGates`) is a real one: black, alpha 0 in the centre up to ~145/255 in the corners.

## Passes

Each effect's key builder puts it in one of three passes (`obj+0x20`): 0 for AA and TAA, 1 for everything else, 2 for chromatic aberration (`0x522120`). Empty leading passes are dropped (`0x4B8830`), and `0x4B9120` draws the rest. A pass that isn't the last renders into an A2R10G10B10 `PostProcessBuffer` with `PACK_COLOR_OUPUT`, and the next pass reads it as its scene. So in the Safe House the frame goes **AA → main pass → chromatic aberration**: the aberration applies to the graded, vignetted image. It's only folded into the main pass (applied as the scene is read) when nothing else runs.

The PC build keeps its buffers as `USE_RGB10A2` (`0x4B87B0`, when `view+0x268` is set, which the view's constructor `0x475BE0` does): the lit scene is an A2R10G10B10 target holding colour / 4, so it tops out at 4. Slot 17 downscales the pass's source with `tech_Downscale2x2` twice (full → half → quarter, each a bilinear tap between four texels, so a 2×2 box; A2R10G10B10). The bloom and DOF targets are A8R8G8B8. Sampler states used below: 0 point clamp, 5 bilinear wrap, 10 point mirror, 11 bilinear mirror.

## The game's viewport in the window [V, 2026-11-10]

What the exe draws into a window that isn't 16:9, from the display object `DAT_00D93F68` (`0x170` bytes, made by `0x48D200`). The engine mirrors it since 2026-11-10 (`k3d/display_viewport.cpp`, `Renderer::Impl::encode`; what's left is deviations.md T313).

- **The ratio.** `+4` is the screen ratio: `0x48D240` maps it to an aspect (0 free, 1 4:3, 2 2.4, **3 16:9 = 1.7777778**, 4 16:10, 5 5:4, 6 1:1, 7 3:2). The constructor sets 3. `K3D_ScreenRatio` (read at `0x600630`) could set it from the config; `default.cfg` has no such key. The gamecode's views manager calls `K3D_RatioSet(3)` (`0x6BE560`: writes `+4`) and `K3D_ClearUncoveredScreenSet(1, 0x121212)` at its init (`rabbids::ViewportManager`, `0x102E09A0`). `+0` (a stretch flag) is never set.
- **The window.** The resize handler `0x4830D0` takes the window's size each frame: windowed, the client rectangle (`0x483D40`, `GetClientRect`); fullscreen, the chosen resolution. When it changes it stores it at `+0x14` / `+0x18`, recomputes the viewport with `0x48D2D0` and tells the listeners (`0x477F80`). So a resizable window re-letterboxes live.
- **The viewport** (`0x48D2D0`: `+0x1C` x, `+0x20` y, `+0x24` width, `+0x28` height), with `A` the aspect and `W` × `H` the window; it starts as the window. If `W / A < H` (taller than 16:9): `y = round((H − int(W / A) + 1) / 2)` and the height is `round(W / A + 0.5)`. If `H · A < W` (wider): `x = round((W − int(H · A) + 1) / 2)` and the width is `round(H · A + 0.5)` (x87 round to even; a 1440×900 window gets y 46 and height 810, 46 px above and 44 below). Everything else is a fraction of this rectangle: a view's rectangle (`0x4767A0`, `0x48CDA0`: each edge `round(size × r + 0.5)`), its scene target (`RenderTargetID_Viewpoint` takes the view's pixel size, `0x4B60A0`), the post chain's targets and the D3D viewport (`0x4772B0`; `0x4767A0` adds `+0x1C` / `+0x20`). So the 3D view's projection, the post chain, the cinematic bars, the HUD and every menu draw into a 16:9 picture.
- **The bars.** `K3D_ClearUncoveredScreenSet` stores its switch at `+0x2E4` and its colour at `+0x2E8` (`0x479180`). The device's per-frame entry `0x482BB0` (vt+`0x2C`, run by `0x480830` before the display entries) calls `0x4828E0` when the switch is on: the whole back buffer and its depth are cleared to that colour (`0x5A0460(0x3F, …)`, "FullScreenClear"). The game's colour is `0x121212`, so the bars are (18, 18, 18), not black.
- **FIRe's display.** The render device's size (`0x4C1620`, by `+4`): 0 the viewport's width and height; 1 800×600; **3 800×450**; 4 800×500; 6 the view's target size; otherwise 512×512. A 1280×720 stage show-all-fits 800×450 exactly (scale 0.625) and the entry's projection (`0x4C0800`) maps those display pixels onto the view's rectangle, so the menus and the HUD fill the viewport edge to edge in any window; only the window's bars are left.
- **The post chain's own letterbox** (`0x4B9120`, the last pass) bars a target wider than 16:9 (`f = 1.7777778 / (w / h)`, clamped to 1; `round((H − f · H) / 2)` rows top and bottom, cleared to 0). With ratio 3 the targets are already 16:9, so `f` = 1 and it draws nothing.
- **The pointer.** Two readers. The IO's mouse position (`0xBA0AA0` → `0x45EB30`, which the DLL's menus read, `zd_MousePosition`) is normalised to a 16:9 rectangle centred in the window: `0x45EE70` (on every resize) keeps the window's size (`0xD30090` / `0xD30094`) and makes the rectangle's width `(H / 9) × 16` and height `(W / 16) × 9`, each kept within the window; the position is `(cursor − (window − rectangle) >> 1) / rectangle` (the cursor is the client position, the frame's border taken off in a window). Integer sizes and a halved leftover rounded down, so it can differ by a pixel from the viewport's (`0x48D2D0` rounds to nearest: 1440×900 gives y 46 for the viewport and 45 for the pointer). A cursor in a bar reads below 0 or above 1. The menus' rows and the STR pointer are in those fractions, so the cursor lands on the highlighted row in a letterboxed window; the host's `app.mm` does this. FIRe's own mouse feed (`0x70EB90`, once a frame per player whose flag `+0x18` has bit 0) reads the cursor with `GetCursorPos` / `ScreenToClient` in client pixels, scales it by the movie's pointer size (`0xAB26E0`) over the viewport's width and height (`+0x24` / `+0x28`), truncates, and when it is strictly inside the pointer area (not on its first row or column) posts mouse events (`0xAB2B80`: move, press, release from the buttons `0x45EF90` / `0x45F040`); it never subtracts the viewport's offset `+0x1C` / `+0x20`, so in a letterboxed window FIRe's pointer is shifted by the bars. Who reads which pointer [V, all nine movies and the DLL]: the DLL's menus, the STR cursor and the notebook's touch read the IO pointer above; of the nine movies only `HUD_DRC_APPLICATION` reads FIRe's (`pages._xmouse` / `_ymouse` in the notebook book's frame function, for the page turn that follows a drag); no movie has buttons or `onPress`-style handlers. The engine's `_xmouse` / `_ymouse` are 0 (T313 (3)); `zd_dump --check-view-pointer` (regress `view_pointer`) checks the IO pointer against the viewport at 1440×900, 2560×1080 and eight more sizes: a cursor on the viewport's rows reads as that row within a pixel (the sizes that aren't multiples of 16 by 9 differ by what `0x45EE70`'s integer rectangle and `0x48D2D0`'s rounded one differ by, up to 4 px at 1000×1000).

**In the engine.** `Renderer::Impl::encode` takes the viewport from `k3d::displayViewport(K3D_RatioSet's value, window)`; in a window of another aspect it draws the whole frame (scene, post chain, bars, FIRe, STR, the later displays) at the viewport's size into a target and sets that into the window over the uncovered colour (`ps_DisplayViewport`, after the display ramp, the bars' colour mapped through the same ramp on the CPU). Before the gamecode's `K3D_ClearUncoveredScreenSet` the bars are black: the exe's clear (`0x482BB0`, device vt+`0x2C`, once a frame) runs only when the native's flag (device `+0x2E4`, 0 from the constructor `0x475BE0`, set by `0x479180` together with the colour `+0x2E8`) is set, so until the gamecode's views manager calls it the bars are whatever the back buffer held, which D3D9 leaves undefined. `ratio` starts at 3 as the constructor sets it. FIRe's players draw on the 800×450 display of ratio 3 (`fire::zd_FireDisplaySize`) stretched over the viewport, as `0x4C0800` does, and the IO pointer is `io::zd_PointerInWindow`. At a 16:9 window nothing changes (every regress render). Regress: `ui_pause_tall` (1440×900), `ui_pause_wide` (2560×1080), `view_viewport_tall`, `view_viewport_wide`: flat (18, 18, 18) bars.

**Retail checks.** Run the retail PC game windowed (or fullscreen on a 16:10 or 21:9 display) at a non-16:9 size: expect the whole picture, the 3D view and the pause menu alike, at 16:9 with dark grey (18, 18, 18) bars, none of the world in them; resize the window and watch the bars follow; in a letterboxed window, check where the menu cursor lands against the highlighted row (the pointer note above: the IO's pointer should land on it, FIRe's own feed is unmirrored).

## Tone mapping: not used in gameplay

`postprocess/hdr_Rendering.fx` ("Trailer HDR" in the engine's feature list) is loaded by `0x485310`, but nothing ever draws its techniques: the handles it stores (`+0xA57C..`) are only referenced by that init function. The deferred lighting has a per-light alternative (`TONEMAP_ON_THE_FLY`, `view+0x264`, exposure `0.72 / adapted luminance` in `PS_HDRI`), off by default. So the PC build runs the post chain on the lit scene as it is, and so does the engine (`ZD_TONEMAP=1` brings back the old Reinhard stand-in for comparison).

What made the scene look too bright without it was gamma: see "Gamma" in lighting.md.

## Main pass order (`postprocess/postprocess_main.fx`, `PS_Main`)

**refraction** (displaces the UV for everything after) → **chromatic aberration** (only when it's the only effect) → unpack → TAA → scan lines → **DOF** → remanence → box blur → zoom blur extended → zoom blur → **bloom depth fog** → **bloom** (screen blend, plus `bloom.a / 2`) → **lens flare** (screen blend) → **noise** → **desaturation** (`lerp(dot(c, LUM_VECTOR), c, sat)`, `LUM_VECTOR` = 0.299, 0.587, 0.114) → **colour remap** → shake → **fullscreen colour** → **vignette** (`lerp(c, tex.rgb, saturate((tex.a·y + z)·w))`). Bold = done by the engine. The last pass also letterboxes to 16:9 (`0x4B9120`).

## Colour remap

`0x51F2C0` builds 16 samples per channel: `lut[c][i] = clamp(|master(curve_c(i/15))|, 0, 1)` (x accumulated in steps of 0.06666667), stored as 8-bit texels in an L8 (red) and an A8L8 (green, blue) texture. While two curve sets blend (`+0x130 & 4`, factor `+0x12C`), `0x51F140` builds `|lerp(fromMaster(y), toMaster(y), b)|` with `y = lerp(from_c(x), to_c(x), b)`. The shader reads the table at `(c + 0.5/16) · 15/16` with bilinear filtering (see known-bugs.md).

## Curves (`.crv`, tag `CRV_`, version 5)

Loader `0xB61080`: `u32 version, f32 minx, miny, maxx, maxy, u32 sample count (÷5 before version 5), [v ≥ 3] u32 type, [v ≥ 1] f32 gridx, gridy`, then per sample `{f32 posX, posY, param0, param1, u32 segment type}`, then (type & 2, v > 3) colours. Evaluation (`0xB61450`): x is normalised to the range (wrapping when type & 1), the segment is found by posX, and y is interpolated by segment type (1 linear, 2 quadratic, 3 sine, 4 steps, 5 Bézier via `0xB618F0`, 6 zero), clamped to 0..1 unless type & 8, then scaled to miny..maxy. The engine implements all of them (`k3d/curve.cpp`; type 5 is the cubic Hermite of `0xB618F0` with the sample's two tangents); the Safe House curves are all linear.

## Noise

`0x51FD50` fills a 32×32 A8R8G8B8 texture from the engine's LCG (`u = (u·0xF25 + 0x7385) & 0x1FFFF`, byte `((u >> 8) ^ u) % 255`): per texel A = a, R = d & a, G = a & c, B = a & b. It takes the shared generator (`DAT_00D91CC0`) where it stands, without reseeding it. The generator's initial 42 is used up by the random table at start (lighting.md, Volumetric shafts), and the texture is made the first time the effect needs it (`0x51FF60`, slot 2 of the effect's vtable `0xC6F4E8`), so it starts at the 2,049th draw at the earliest, later if particles or scripts drew in between; the exact texture isn't fixed. The engine takes the 2,049th (`core::rand17`). It's sampled with the point/wrap sampler state (`view+0x1428`, filter 1, made by `0x4823C0`). Every frame `0x51FFE0` picks a new UV scale (1.1–1.2 texels per 32 pixels of the back buffer, × `+0x178`/`+0x17C`) and offset from a random table. The grain goes in before the desaturation and the colour remap, as in the engine.

## Bloom (`0x4BAC30`)

Mask bit 0 (the loader forces the old `+0x4` switch on) and a blur weight of at least 1/255.

1. Slot 17's quarter-size downscale of the pass's source (packed colour / 4).
2. Brightpass (`PS_BloomBrightpass`, point mirror) into a quarter-size A8R8G8B8 target: the max of the centre and its four diagonal neighbours, `a = dot(rgb, LUM_VECTOR)`, then per component `c > f4_Threshold / 4 ? c : 0`. `f4_Threshold` = `+0x40` (plus `lum × 0.25 − 0.25` when `+0x18` auto luminance is on; no shipped settings use it). The non-RGB10A2 variant, `f4_BloomBooster.xxxy × (c − T)`, isn't used on PC.
3. Eight `PS_LogBlur` passes (bilinear mirror), ping-ponging two quarter-size A8R8G8B8 targets. Each keeps `saturate(1 − w)` of the centre and adds `w / 3` of three taps at `+offset` and `±offset / 2`, with separate weights for rgb (`w`) and alpha (`wa`). With `R` = `+0x90`, `W` = `+0x50`, `A` = `+0x54`, and the aspect `+0x58` scaling x (or y by its inverse when above 1), passes 0–3 use offsets (−1, −1.5), (−1.5, 1), (1.5, −1), (1, 1.5) × `R` texels and `w` = `W` × (0.5, 2/3, 0.75, 0.8), `wa` = `w × A / 2`. Passes 4–7 repeat them at −0.33 × the offset with `wa` = `w × A`. When `W` > 1 the passes gain (`w` > 1 drops the centre and adds `w` in total).
4. `PS_Main` merges it (bilinear wrap): `c + b − c·b + b.a / 2`, on the unpacked scene with the packed bloom.

The radius `R` (`+0x90`) is 6 by default (`0x488110`); of the 92 settings that drive bloom, 59 use 11, the others between 2.6 and 16.

**LDR bloom batch** (K3D_material_LDRBloom, the view's list `view80+0x12D0`, render flag `0x100000`; [material.md](material.md#material-layer-classes-ot-0144)). Between the downscale and the brightpass `0x4BAC30` makes a view-sized buffer (`po_TempBloomTex`, A8R8G8B8, cleared to 0) when bloom is on and the list has a visible item (`0x4BC8A0` sets the bloom effect's `+0xA8` from the settings' bloom switch and the list's count `view80+0x12D8`), draws the list into it over the scene's depth (`0x4CB1E0`: LESSEQUAL, no writes; blend state 5, One / One; colour = `samp_Bloom` x the layer's colour x intensity x `f4_bloomMul`), and adds it to the brightpass result with `tech_Copy` (blend state 5, bilinear) before the blurs. `f4_bloomMul` is `v^4` of the float at `+0x2D0` of the view's settings block (`0x4CB390`), which is **the bloom group's blend factor** (`0x487A60`'s `this+0xB0 = factor`): `t x lerp(from strength, to strength, t)`, 1 in the steady state, `t` during a timed cross-fade, the volumes' coverage while their composite wins: the batch adds its glow whenever the bloom runs ([material.md](material.md#material-layer-classes-ot-0144), LDRBloom; deviations.md T352). The engine's pass is `ldr_bloom.mm` (`ViewSettings::bloomBlend`; regress `ldr_bloom_rope`, `shelter_lamp`).

**Feedback** (`+0x14`): the brightpass is drawn into last frame's bloom with blend factor `+0x5C` (BlendFactor / InvBlendFactor), but the target is cleared first (`0x4BB114`), so on PC it only scales the brightpass by `+0x5C`, from the second frame it's on. 4 settings use it (`Bloom.rdp` ×2, `BloomEnd.rdp`, `Bloom_End.rdp`).

**Stars** (`+0xC`) are dead content: no shipped settings switch them on and their shaders aren't in the PC shader cache. (`+0x64` is the streak length, `+0x60` the per-pass gain.)

**Depth fog** (`ENABLE_BLOOM_DEPTH_FOG`, when `+0x24` is set; key builder `0x4BC670`, constants `0x4BC6D0` into `bloomDepthFogParams`, PS c38–c40). Colours are per byte / 255 (byte 0 → red):
- `curveCoefDir` = (`(B8 − B4) / BC` per channel, `1 / (D0 − CC)`), `curveOffset` = (`B4`, `−CC / (D0 − CC)`), `params` = (`C0` saturation, `C4` bloom multiplier, `C8` density, `D4 · D8` strength × runtime fade).
- In `PS_Main`, with `b` the packed bloom and `d` the view depth (`GBufferZRead`: the G-buffer normal target's `.w`, view z in metres; 10000 at the background, lighting.md FillHole): `t = saturate(float4(b.rgb, d) · coefDir + offset)`, `fog = lerp(dot(t.rgb, LUM_VECTOR), t.rgb, C0)`, `c = lerp(c, fog, pow(t.a, C8) · D4 · D8)`, then the bloom merge with `b.rgb × C4`.
- 260 `.rdp` have it on and 80 drive bloom; no worlds. The Safe House room volume: ramp colour (13, 20, 51) → white over the full bloom range, saturation 0.5, **bloom × 0.2**, density 0.3, depth 0 → 30 m, strength 0.75. So the room gets `lerp(scene, fog, 0.75 · (d/30)^0.3)` and a fifth of the bloom: about 0.27 at 1 m, 0.75 from 30 m. Where no opaque geometry was drawn the depth is 10000 (FillHole, lighting.md), so the fog is at full strength there, and it covers whatever transparent draw lies in front of the background too (known-bugs.md #19).

The Safe House room volume sets threshold (0, 0, 0, 0.4), `W` 1.6, `A` 1.0, aspect 0.65, radius 11. With a zero rgb threshold the whole scene is bloomed, and the passes gain about 2.7×, but the depth fog scales the result by 0.2.

## Depth of field (slot 2)

Vtable `0xC6F21C`, draw `0x51CDA0`, key `ENABLE_DOF`. At half size, from slot 17's half-size downscale:
1. `PS_DOF_FirstPass` into `DOF_result` (A8R8G8B8): rgb = the scene × 4 (unpacked, so clamped to 1), alpha = `0.5 · near + 0.5 · far` with `near = saturate((d − F8) / (F8 − F4))` and `far = saturate((d − F104) / (F104 − F100))` (`Fx` = `+x`, `d` the view depth): 0 is full near blur, 0.5 sharp, 1 full far blur. With the defaults (0.5, 2, 40, 50): full near blur up to 2 m, sharp from 3.5 m, far blur from 50 m, full at 60 m.
2. `PS_DOF_BorderPass` into `DOF_temp` (point clamp): the smallest alpha of the centre and four taps at `uv ± (F10C/W, −F10C/2W)` and `uv ± (−F10C/2W, F10C/W)` (W the half width), then `lerp(min, centre, saturate(4·min))`: near blur spreads over edges.
3. One `PS_DOF_BlurPass` back into `DOF_result` (bilinear mirror): four taps at `uv ± (F108/2560, ±F108/960)` averaged.
4. `PS_Main` (bilinear wrap): `c = lerp(c, dof.rgb, 2·|dof.a − 0.5|)`.

`F0` and `FC` go into `f4_DOFParams2`, which no PC shader reads; `+0x110` and `TRANSPARENT_DEPTH_BUFFER` have no effect either. 27 settings drive DOF, mostly cinematic ones.

## Anti-aliasing (slot 1)

Vtable `0xC6F190`, draw `0x51C710`, pass 0. On when the winning group-`0x40` settings have `+0x1DC` ≠ 0; no graphics option touches it (the exe's only AA switch is the unrelated `msaa:N` command line). Three draws into pass 0's buffer: `tech_CopyAA`; `tech_EdgeDetect`, which marks the stencil where `dot(|−4c + Σn|, weights) ≥ threshold` for four bilinear neighbours at (½, 1), (1, −½), (−½, −1), (−1, ½) pixels, weights normalised to sum 1; `tech_EdgeSmooth` on the marked pixels: a gradient from the four diagonal neighbours' luma (`dot(c, 1/3)` unpacked, Ne + 1/384) with z = `+0x1F4`, normalised, damped where the neighbours don't agree (`smoothstep(−0.1, 0, dot(dir2, dir3))`) and along axes (`× 1.2 − smoothstep(0, 0.7, min(|x|, |y|))`), then the average of the centre and four taps at ±2s and ±4s pixels along it (s = `+0x1F8`). `+0x1E0` bit 0 paints the edges red. The engine does it in one pass. 59 settings drive it, nearly all world-wide `_LGT` blocks; the Safe House's: weights 0.5 × 3, threshold 0.1, z weight 0.1, step 0.5.

## The fades to black and white (`rabbids::SFXManager`)

The screen fades are two world blocks of `_kit_RDP.wor`: `FadeBlack.rdp` (ID 10, priority 25, viewports `F3`, groups `0x8000001`: the fullscreen colour, opaque black; fades 0 / 2 s) and `FadeWhite.rdp` (ID 11, priority 26, fades 0.25 / 0.25 s). The gamecode's SFX manager (`Mng_SFX.obj`, the AI manager's `+0x4C`) switches them (`0x1028E960`) with a `rabbids::FadeParams` {`m_Way`, `m_Duration`, `m_Color`, `m_SMX_ID`} (`0x1028EF50`, all 0 by default):

- way 0 stops a fade's clock still running (`+0x94C`); ways 1 and 2 keep the parameters (`+0x93C`) and start the clock (`TIME_Get`), then walk every world's class-`0x28` blocks (`WOR_CountGet`, `WOR_MDFGetByIndex`) for ID 10 (colour 0) or 11 (colour 1): way 1, from the colour, sets the block's fade out (`MDF_Setf` `0x68`) to the duration and switches it off; way 2, to the colour, sets its fade in (`0x67`; with no duration, a fade out of 0.5 s too) and switches it on. The timed cross-fades above do the rest.
- the sound: an `m_SMX_ID` other than −1 plays that item of the manager's kit (`Mng_SFX($100).skm`: 0 `Map_FadeOut_Standard_ 2S.smx`, 1 `Map_FadeIn_Standard_ 2S.smx`, both mix snapshots); with −1 a timed fade to the colour plays item 0 (`SND_InstanceRqPlay`, kept at `+0x938`), and a fade from it stops that instance when it still plays, else plays item 1.

Who asks: `Exec_StartFade` (`0x10022C70`, 61 script calls: the airlocks' and teleport doors' fades to black, the Nightmare's fade in at 1.5 s, the title's fade to black at its frame 264); the SFX manager's reset (`0x1028E7F0`, run by the AI manager's init `0x10284DB0` at the boot and every world reinit): black at once (`{2, 0, black, −1}`) for a load that isn't a continue, a rebirth or a reload before dying, unless the game flow's `+0xD8` is set (a direct start's); the flow's start state (`0x1019D320`): a 2 s fade in (`{1, 2, black, −1}`) in multiplayer or for any load mode but a new game's; the death screen's exit (`0x1019EE40`): black at once outside those three modes; an activator's `m_Start_Fade` / `m_Stop_Fade` (states 7 and 9, `0x1014E120`, `0x1014E1C0`, exits `0x1014E0E0` → `0x1028EC70`), whose transitions wait for the fade (`0x1014E160`: none, or its duration passed; only `CineEVT_ELLIPSE` and the Nursery fall set a duration, never a way, so they don't fade). So M00's exit goes black at the title's frame 264 and stays black through the airlock's load (the reset's black), and M01 fades in over 2 s at its start. What isn't mirrored: deviations.md T166.

## Fullscreen colour (slot 15)

Pass 1, after shake and before the vignette: `c = lerp(c, rgb, a · mask)` with `f4_FullscreenColorParams` = `+0x2E8` bytes / 255, on when that colour isn't 0. Scripts drive it by switching modifiers on and off: 26 settings use it, nearly all opaque black or white fades (`FadeBlack`, `BlackScreen`, the sleep and shelter cinematics), plus `RDP_Scanner` (black at 174/255, with mask objects), `MiniMap` and the RTS kits.

## The border: the cinematics' bars (group `0x20000000`)

[V exe, data] Not a post-process effect. From settings version `0x16` the block ends with a second `0x489B10` record at `+0x748` (`0x48A6D1`; after `0x48A170`'s block at `+0x624` and `0x48A720`'s two words at `+0x1FC`): its own version, a switch (`+0x748`), a size (`+0x74C`) and a colour (`+0x750`). The group's blend (`0x489070`) ORs the two sides' switches and interpolates the size and the colour, so a block's fade times slide the bars in and out. After the view's post chain, or its full-screen video, and before its FIRe players (`0x47FD00` → `0x4B8F70` → `0x4B9C20`), a view whose switch has bit 0 draws two rectangles of that colour (`0x4C30F0`): `(0, 0, 1, f)` and `(0, 1 − f, 1, 1)` with `f = min(size, 50) / 100`, nothing at `f = 0`.

Of the 479 `.rdp` only `CINE_FX_BackBorder.rdp` (ID `0x1A5`, a world block of `_kit_RDP.wor`, priority 255, viewports `F1`, groups `0x20000001`, fades 0.4 / 0.4 s, not applied at load) has it: on, 4, black. `rabbids::ActivatorEvent` applies it while an event with `m_DisplayCinematicInterface` runs (`0x1014DA20`, `0x1014DAD0`; the class default is 1, and the reset `0x1014E960` clears it for kind 0 and sets it for kind 2), so every kind-1 or kind-2 cinematic has black bars over the top and bottom 4 % of the TV view, under the HUD. Until 2026-11-09 the engine skipped the record and drew nothing. Engine: `wor::RenderSettings::border`, `Group::kBorder`, `Renderer::Impl::encodeBorder`; the rectangle's draw is traced: `0x4B9C20` sets blend state 0 (opaque, every channel) and depth mode (0, 0) (`0x4AB820(0, 0, 0)`), builds the shader key with `0x481280` from the device's `core/utils.fx` bytes (`0x4829D0`: `+0x1384` the file, `+0x1387` `tech_FillConst`), puts the colour in pixel constant 0 (`0x5A9E90`, `ps_MulConstColor`) and draws each rectangle through `0x4C30F0`; `ps_FillConst` returns that constant unchanged (`vs_Copy` / `ps_FillConst`, `USE_MRT1` off), so a bar is the block's colour written to all four channels with no blend or test. The block's alpha (0 in the one shipped block) lands in the back buffer's alpha, which D3D9 never shows; the host writes alpha 1. `circus_button_presentation` (`tools/check_circus_presentation.py`) checks the block's fade in and out and the bars' pixels.

## Chromatic aberration (slot 16)

Strength `s` = `+0x2F4`. On when `s > 0` (`0x5221D0`). `0x522150` sets `chromaticAberrationParams` = (1 − 0.01s, 1 − 0.02s): red is read at the pixel, green at `(uv − 0.5) × x + 0.5` and blue at `(uv − 0.5) × y + 0.5` (bilinear). It's the last pass (see Passes). The Safe House's world-wide settings use 0.5 (58 settings have it on).

## Refraction (slot 3)

Vtable `0xC6F400`: key handles `0x51EE60` (`ENABLE_REFRACTION`, `REFRACTION_MASK`), draw `0x51EEB0`, release `0x51F080`, constants `0x51F0E0`, key `0x51F0A0`, test `0x51F110`. It distorts the whole frame by a screen-size texture that the objects with a `K3D_material_Refraction` layer draw into ([material.md](material.md), Refraction class data): glass, the Nursery's windows, heat haze over fires, smoke and water distortion.

**Settings.** Group `0x200`, effect bit `0x8`. The winner's flags `+0x16C` come with it at once (`0x6A4B10`); a volume that claims the group turns it off (the composite is neutral). Of the 5 settings with the bit and the group, 3 are applied at start: the world modifiers of the Nursery (`BrkLnGS_Topo_A_LGT_Nursery`, in `BrkLnNur_Topo_LGT`, priority 128) and the gas station (`BrkLnGS_Topo_A_LGT_Day`, 216), both with flags 2, and the test level's `09_Test_Menu`. `BuckinghamInterior` and `BrkLnGS_Topo_A_LA` wait for a script. So in the shipped areas refraction runs in the Nursery, whose windows (`Nursery_Windows_refract_*`) and a sink (`VFX_Lavabo_Rempli`) have Refraction layers, and in the gas station, which has none. The Palace fire room's `VFX_Room_on_Fire` meshes have them too, but there the group has no winner unless a script applies `BuckinghamInterior`.

1. **Test** (`0x51F110`): `[view80 + 0x124C] ≠ 0`, the count of the view's refraction list (`view80+0x1244`). The view's collection (`0x4A93C0`) puts an instance there when its render flags have `0x10`, which only the Refraction class's pass mask gives. The list isn't sorted (`0x4A9C40` sorts the others).
2. **Key** (`0x51F0A0`): pass 1 (`post+0x3BC`), so chromatic aberration moves to its own pass; `ENABLE_REFRACTION`, plus `REFRACTION_MASK` with flag 2.
3. **Draw** (`0x51EEB0`), before the main pass: creates `RefractionPerturbationTex` (format 0, A8R8G8B8, the viewport's size), binds the scene's depth buffer (`view+0xA5AC`), clears the colour to `0x00007F7F`, which `0xB605F0` turns into D3D's ARGB as (R 127, G 127, B 0, A 0), and draws the list with the list renderer `view+0x2F08` (constructor `0x4C9A90`, pass mask `0x10`). Its begin (`0x4C9B60`): blend state 0 (opaque, all channels), no alpha test, depth state (4, 0) (`view+0x163C`: LESSEQUAL with depth writes) for draws with the `.vii` z-test bit, (0, 0) otherwise; each part is culled as usual (`0x5A8540`). Flag 8 halves the texture and the viewport, skips binding the depth buffer (`0x47B690`; what stays bound isn't traced) and makes the main pass read it bilinear; no shipped settings use it.
4. **Constants** (`0x51F0E0`): sampler 4 (`samp_Refraction`) = the texture, sampler state 0 (point, clamp), or 1 (bilinear, clamp) with flag 8.
5. **`PS_Main`**, first of all (checked against the PC blobs, e.g. mask `0x4000020000` @`0x189E7A` and `0x4010420800` @`0x6561E`): `t = tex(uv)`, `uv' = uv + (t.xy·2 − 1) · t.z · t.w · 1.9921875` (255/128). With `REFRACTION_MASK`, `uv = tex(uv').z ≥ 0.01 ? uv' : uv`: only where the shifted lookup lands on a refracting pixel too, so nothing from outside an object bleeds in. The scene is then read with the bilinear sampler (`samp_SourceSceneBilinear`, state 1) instead of the point one, and every later read uses the shifted `uv` (DOF, the depth, bloom, the lens flares, the vignette); the noise keeps its own coordinates.

What an object writes (`refraction_3DPass.fx`): its distortion map's xy, the mask × the vertex alpha, and its intensity. Cleared pixels have z = w = 0, so they don't move. In the Nursery the windows write (`vitre_refract_NM` DXT1, vertex alpha 0.5, intensity 0.05 → 13/255), which moves the view through them by up to about 5% of the screen: frosted, rippled glass.

**In the engine** (`encodeRefraction` in `render/metal/effects.mm`, `postprocess/refraction_3DPass.metal`, `PS_Main`): the list is the scene's parts with an active Refraction layer that pass the frustum test (the original's collection has its own visibility, not traced), plus mesh and sprite particles with such layers (none in the areas where refraction runs). It draws after the lens flares, whose occlusion queries read the depth buffer, into an RGBA8 texture over the scene's depth (after the forward pass's writes), with LESSEQUAL and depth writes. The post chain keeps reading the opaque depth: when no forward draw copied it, the pass copies it first. Flag 8 isn't done. `ZD_DEBUG_VIEW=10` shows the texture, `ZD_NO_REFRACTION=1` skips the effect and `ZD_FORCE_REFRACTION=2` switches it on anywhere.

## Not implemented yet

- **Remanence** (slot 6): a half-size accumulation buffer blended each frame; 2 settings (`Eye`, `_kit_PC_character_Blood`).
- **Zoom blur** (slot 8) is implemented: `0x51E9B0` downsamples to quarter size, supplies centre (`+0x1C0/+0x1C4`), strength × 0.015 (`+0x1C8`) and opacity capped at 1 (`+0x1CC`) to the shipped `postprocess_main.fx` six-tap `PS_ComputeZoomBlur` (point-clamped source reads). Its RGB stays packed until `PS_Main` unpacks and blends by the result alpha, after DOF and before bloom. `0x51EBA0` requires strength and opacity > 0.01; group `0x4000` blends the four values through `0x6A5160` → `0x6A96E0`. DOF near-ramp setters are `0x3EC/0x3ED` (settings `+0x314/+0x318`, post `+0xF4/+0xF8`); `0x3EB/0x3EE` address the unused second parameter pair. The Circus knockout animates its strength through `MDF_Setf 0x643`; the scanner also uses it.
- Box blur (slot 9), digital glitch (slot 10), zoom blur extended (slot 12) and TAA (slot 13): no shipped settings. Shake (slot 11) needs a runtime mask no data sets.

## Lens flares (`.lns`, component class 83)

An object carries a flare as component class 83 (493 `.lns` files; the Safe House `_LGT` world has `Neon_lensflare_*` and `Lensflare*`). The flares draw inside the bloom pass (`0x4BAC30`), so they need the effect mask's bit 0.

### File (tag `LNS`, version 6 everywhere; loader `0x8342A0`)

After the modifier header:

| Field | Read when | Notes |
|---|---|---|
| `u32` viewport mask | version > 5 | |
| `u32` flags (`+0x28`) | | 2 fade in with distance, 4 fade out with distance, 0x40 take the first visibility at once (cleared after use; all 493 files have it) |
| `f32` fade in near, far (`+0x2C`, `+0x30`); fade out near, far (`+0x34`, `+0x38`) | version > 1 | metres from the camera |
| `f32` smoothing (`+0x3C`) | version > 2 | how fast the visibility follows the occlusion result, per frame |
| `f32` intensity (`+0x44`, copied to `+0x4C`), then a `.crv` reference | version > 3 | clamped to 0..1 |
| box min, box max (3 floats each) | version > 4 | the render instance's bounding volume, in object space (not the occlusion query's mesh, below) |
| `u32` element count, then the elements | | |

Each element (0x44 bytes in memory): texture reference (`+0x00`), [version > 3] dirt texture reference (`+0x04`), `u32` flags (`+0x08`), `u32` blend state (`+0x0C`), `f32` size (`+0x10`), [version ≠ 0] second size (`+0x14`), position (`+0x18`), intensity (`+0x20`), [version ≠ 0] `u32` colour (`+0x24`), alpha (`+0x28`), [version ≠ 0] second alpha (`+0x2C`), edge fade (`+0x1C`), [version ≠ 0] aspect, second aspect, `+0x38`, `+0x3C`, [version > 1] rotation in degrees (`+0x40`). Every shipped element uses blend state 14 (SrcAlpha / One).

### The modifier and its registration [V, 2026-10-16]

The loader (`0x8342A0` → `0x76D5F0`) makes the object's lens flare modifier (class 83, constructor `0x76D1D0`, vtable `0xCA6768`) with a render instance at `+0x2C` (`0x4D0790`, the visual kind: `+0x71` = 0) whose data is the flare (`0xC14600`, vtable `0xD1FE90`, `K3D_LensFlare`). The view draws it from its lists (`0xC14A10`: `0xC13AC0`, the occlusion query, in the Z colour pass, `0xC13C60` in the flares' pass) only while the instance is registered with the visibility manager, which the modifier's state change does (vt+`0x40`, `0x76D550` → `0x63F550`): with change flag 1 the instance goes into the object's sectors when the modifier renders and is active (`(+0xC & 0x1008) == 8`) and the object draws its visuals (`+0x18 & 0x800`, which `0x63DB30` sets from its control `0x20` unless something else hides it), and out of them otherwise. The render flag starts as the header's bit 2 (vt+`0x1C`, `0x76D3E0` → `0x63EBC0`; 491 of the 493 `.lns` have it, `Lensflare01($7D9)_12` and `Lensflare01($1D9)_1` don't), and both `MDF_ControlRenderSet` (vt+`0xA0`, `0x6375C0`: vt+`0x40` with 1) and `OBJ_ControlRenderSet` on the object (`0x632D10` → `0x630B40` → `0x63DB30(1)`) run it again. So **a flare whose object an event hides doesn't draw**: `CineEVT_M01_LumOff` binds four of the Safe House's nine (`Lensflare01($7DD)`, `Lensflare_spot_buckfront($7DD)_1`, `Neon_lensflare_0($7DD)_1`, `Neon_lensflare_0($680)_4`) with its lights and clears their render bits, and `CineEVT_M01_GenOn` sets them again (the arrival's retail screenshot, `safehouse_arrival_workbench_retail.webp`, has no flare over the workbench's lamp). An unregistered flare isn't queried, eased nor drawn, and keeps its visibility (`+0x84`) for when it's collected again. `MDF_Setf` 1 (vt+`0x80`, `0x76D390` → `0xC14EB0`: render command `0x100C01`) sets the flare's intensity (`0xC14C90`: `+0x44` and `+0x4C`, clamped to 0..1), as `rabbids::SynchronizedBlink` does to its lenses.

In the engine: `k3d::LensFlareModifier` (`k3d/lensflare_modifier.*`) on the objects the engine's world runs, whose registration and intensity the renderer takes from their placements (`k3d::ObjectPlacement::lensFlares`, `Renderer::Impl::setObjectPlacements`); the level's flares are still the scene's (`k3d::SceneLensFlare`: registered at load when the object renders from load and the header has bit 2), with position, occlusion box and sectors updated from the live placement. EXE `0x63F550` change bit 2 calls `0x4C2B90` to copy the current object matrix into the visual item; the occlusion pass `0xC13AC0` and flare draw `0xC13C60` use that matrix. The host previously updated only visibility/intensity, stranding the helicopter's `E4200E34 Lensflare_flash_LD` at its initial location. `tower_helicopter_flare` captured the corrected moving source until 2026-11-09, through the tower's wall: from that camera the helicopter is behind the Traitors' Gate tower, and with the query's real cube its flare is hidden there (the view keeps the gate lamps' flares); `tower_helicopter_attachments` verifies its 0.10056 m authored offset from `11000581 Spot_Helico` and both spotlight items' matching live positions during the approach. The two actual spotlights already follow through `0x50A4D0`; they were not replaced or given a guessed attachment. Regress `safehouse_generator_off` and `safehouse_arrival_dark` (LumOff's flares gone; until 2026-10-16 they showed over the dark room), `safehouse_flares_lit` (the same view past the generator).

### Drawing (`0xC13C60`, per flare, per frame)

1. Distance fades: flag 2 multiplies by `saturate((d − in near) / (in far − in near))`, flag 4 by `1 − saturate((d − out near) / (out far − out near))`.
2. Visibility: the occlusion query (`tech_LensFlare_OcclQuery`, below) gives 1 if any pixel passed. The stored visibility (`+0x84`, 0 at first) moves toward `query × fades` by the smoothing factor each frame, times the intensity; with flag 0x40 the first frame the flare is drawn takes `query × fades × intensity` at once and clears the flag.
3. The light's screen position `l` (0..1, y up); `c = 0.5 − l`, `dist = |c|`.
4. Per element:
   - Its centre is `position × c + 0.5`: −1 sits on the light, 1 is mirrored through the screen centre.
   - Flags 2, 4 and 8 blend size, aspect and alpha toward their second values by `dist`.
   - Flag 0x20 makes the size world-sized: it is divided by `clip w × tan(fovY / 2)`.
   - Flag 1 turns the sprite toward the screen centre.
   - The quad is `size` screen heights tall and `size × aspect` wide.
5. Edge fade: `saturate(edge × (1 − √2 × dist))`, 0 when the light is behind the camera. Alpha = visibility × alpha × edge fade; elements under 1/255 are skipped.
6. Colour: the colour's bytes (the first byte is red) / 255 × intensity. When the view packs its buffers as RGB10A2 (view `+0x268`, with `+0x3E0` clear), which the PC build does, it is also × 0.25.
7. `PS_LensFlare_Render`: sprite × dirt × colour, all four components (PC cache, file 12: `texld r0, v0, s0`, [`texld r1, v0.zwzw, s1`, `mul r0, r0, r1`,] `mul oC0, r0, c0`). With `USE_DIRT_TEXTURE`, the dirt texture is sampled at the pixel's screen position (y up, so the image is flipped; sampler state 5, the sprite its own). Neither texture is sRGB-decoded on PC: only lightmaps are (lighting.md, Gamma).
8. The target is `po_TempBloomTex`, half size, **A8R8G8B8** (`0x4BAC30`: format 0, like `RefractionPerturbationTex`; `PostProcessBuffer`'s A2R10G10B10 is format 0xF), cleared to 0, with the element's blend state (14, SrcAlpha / One). A fixed-point target takes the shader's output clamped to 0..1 before the blend and saturates the sum, so **an element's colour and alpha each count for at most 1**: 634 of the 2,166 elements have an intensity above 4 (colour constant above 1, up to 16 × 0.25 = 4) and 825 an alpha above 1 (2 or 4, which keeps the element at full strength until the visibility × edge fade falls under 1/2 or 1/4), and several flares over one pixel stop at white. The engine's buffer is RGBA8Unorm, which clamps the same way; until 2026-11-09 it was a float target, where such an element counted up to 16 times (4 × 4) and sums went past 1.

`PS_Main` merges the flare buffer after bloom with a screen blend, `c + l − c·l`, on the unpacked scene (PC cache, file 41, mask `0x4000008080`: `texld r1, v0, s5`, `add r2, r0, r1`, `mad oC0, r0, -r1, r2` after the bloom's lines). The flares aren't in the bloom's source, so they aren't bloomed, and nothing after them but the grade (desaturation, colour remap, fullscreen colour, vignette) touches them.

### The occlusion query (`0xC13AC0`) [V, 2026-11-09]

Drawn in the same frame, at the end of the G-buffer pass (the "Z Color buffer" pass, `0x4CA3C0`: it clears depth and stencil, draws its list, then the flares' list in query mode, `0x4CB4C0(1)` → `0xC14A10` → `0xC13AC0`), so against the opaque scene's depth before any forward draw.

- **The mesh is the view's helper cube** (view `+0x2F48`, built once by `0x484FB0` → `0x4CE130(2.0)`: eight corners at `(i − 0.5) × 2` = ±1), drawn with the render instance's matrix (`+0x20`, the object's world matrix, `0x4C2B90`) times the view-projection (`VS_3D`: four `dp4`). So the volume is a cube of **2 × the object's scale** around the flare's origin: 4 to 14 cm for the Circus lamps (scales 0.02 to 0.07).
- State: `tech_LensFlare_OcclQuery` (its pixel shader returns 0), blend state 0x14, no culling, depth state (1, 0) (test, no writes), the viewport's depth range reset to 0..1 when the last draw had narrowed it.
- The result is read by the flares' pass later in the frame (`0xC13C60` → `0x5A96B0(query, 0)`: `GetData` without a flush). Any pixel count but 0 is visible, and so is a query that hasn't finished (`S_FALSE` returns −1) or has no result; no query slot (−1 from `0x5A9470`) is hidden. A new query is taken every frame, so a late result is never read.
- **The `.lns` box isn't the query's.** The loader writes it into the bounding volume `0x76D5F0` made from −1..1 and gave the render instance (`0x4D0760`: instance `+0x60`, the flare's `+0x10`), which the view's collection tests under the instance's matrix (`0x47D820`: the volume's vt+`0x24`). The shipped boxes are not around the origin (the Circus flares': 1.88, −0.10, 0.26 to 11.62, 4.05, 4.29; 29 files have −54.4, 2.0, −0.3 to 56.0, 14.6, 23.3), so as query volumes they sat up to a metre beside the lamp.

The engine (`encodeLensFlareQueries`, after the G-buffer pass; `lighting/lensFlare.metal`) draws the cube's 12 triangles against the G-buffer's depth with no writes; a fragment that survives marks the flare visible. Until 2026-11-09 it drew the `.lns` box, after the forward pass: a lamp behind a wall kept its flare whenever the offset box reached past the wall (regress `circus_flare_occlusion`: two of the four flares seen from the yard behind the bus were such), and a visible lamp could lose it. A flare whose origin sits inside an opaque lamp body shows only from where its cube is exposed (Ravens Flat's disco projectors, 4 cm cubes at the middle of the housing, have none from behind). The collection now tests the `.lns` box instead of the flare's position, as the box volume's vt+`0x24` (`0xB70D30`) does: the box's centre and half-extents against each plane of the volume the sector was reached through, carried into the box's own space, so the oriented box is tested (`SectorView::acceptsOrientedBox`; until 2026-11-10 the engine tested the world box around it, which accepts a rotated box's empty corners). Transparent surfaces (glass) aren't in the G-buffer's depth, so flares show through windows, as in the original. A small compute pass updates each flare's visibility on the GPU every frame, eased like the original (known-bugs.md #4). One visibility is kept per flare, where the original keeps one per view (`+0x84 + 4 × view`); the shipped game has one view that eases (the easing is in the post chain's flare pass, and the minimap's picture in picture collects no flare), so the state is the same (T291). The collection also applies the occluder groups of the sectors (a box fully inside one is dropped), which the engine doesn't build (11 `.occ` files, T291).

**Retail check** (flares through walls on PC): the original counts an unfinished query as visible, and reads it in the frame it was issued without a flush, so whether a hidden lamp's flare shows depends on the driver having finished the query by the post chain. Stand in the Circus yard behind the bus (after the first arena's waves), look toward the arena's wall so a stage lamp is hidden behind it, and see whether its flare (streak and glow) shows or flickers. The engine always has the result.

### Lens dirt

Flares use one dirt texture, `lens_dirt2_D.tex`: 1280×720 DXT1 with the gamma flag. Half its texels are a faint haze at 1–2/255, and 93% of those are pure green (mean 0.1, 1.1, 0.1): DXT1's 6-bit green is the only channel fine enough for such low values. The brighter texels (the blobs and smudges) are close to neutral. `lens_dirttest_D.tex` exists but nothing references it. `lens_dirt2_D` peaks at 20/255 (99% of texels are at most 4/255), and colour maps aren't decoded on PC, so it is at most 8% of the sprite (earlier notes assumed an sRGB decode and 0.7%); a dirt element's colour constant is its intensity × 0.25, up to 4, so on PC its brightest smudges reach 31% and its haze (1–2/255) 2–3%. The PC's dirt is what the game draws (deviations.md #3, which stretched it for the Wii U look, was retired 2026-11-10); `ZD_RESTORE_LENS_DIRT=1` still stretches it, as an enhancement for the later branch, and the buffer's clamp (Drawing, 8) stops that at 1 per element.

The dirt elements use intensities of 1.25 to 16 and are sized up to 10 m, against 0.1 to 3 for most plain glow and streak elements: on PC those intensities are what makes the dim texture show at all. The optional restore (`ZD_RESTORE_LENS_DIRT=1`) multiplies the texture by 12.75 on top, and with it the dirt is the strongest part of a flare (the Circus arena: `circus_arena_flares`).

### The Circus stage lights (M14) [V data, 2026-11-09]

The arenas' lamps carry `Lensflare<n>_ARENE_0<m>.lns` (flags 0x46: fade out 20..35 m, first visibility at once; smoothing 0.1 to 0.25, intensity 1), six elements each, all at the light (position −1), edge fade 4, blend 14:

| Sprite | Dirt | Flags | Size | Aspect | Intensity | Colour (R, G, B) | Alpha |
|---|---|---|---|---|---|---|---|
| `bloom5_D` | – | 0x20 | 3 m | 1 | 3 | FF A7 35 | 1 |
| `lens11` | – | 0x20 | 2.5 m | 16 | 1 | FF AF 60 | 1 |
| `bloom4_D` | `lens_dirt2_D` | 0x20 | 10 m | 1 | 6 | FA FF BF | 1 |
| `lens11` | `lens_dirt2_D` | 0x20 | 3 m | 32 | 3.5 | 5E 9E FF | 1 |
| `bloom4_D` | `lens_dirt2_D` | 0x20 | 2 m | 1 | 16 | 8C ED FF | 4 |
| `bloom4_D` | – | 9 | 2 screen heights | 1 | 1 (0.75 in some) | FF C3 8C | 1 |

So each lamp in view adds, as authored, a 3 m core at 0.75, a 40 m streak at 0.25 and a glow two screens tall at up to 0.25 (`bloom4_D` is still 0.72 at 30% of its radius): three lamps lift the whole frame. That part is the data's and the traced maths'; what the engine added on top was the unclamped dirt elements and the flares of hidden lamps. The second arena's lamps (four more flares) aren't registered until its lights go on. **Retail check**: in the first arena after the waves, stand at about 107, 11 facing the three lamps over the cage (north-east); compare the veil over the dark sky and floor with `circus_arena_flares` (the default render is the PC's dirt).
