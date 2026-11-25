# PC shader cache reference

This is the source and cache check for the shaders in `engine/shaders/` (HLSL, built into Metal libraries). The PC depot's
`Shaders/*.fx` and `*.fxh` describe the intended equations and pass interfaces;
`Cache/fxlist_PC.fxl` is the authority for the combinations the PC build compiled. The cache has
1,838 shader entries, of which 574 refer to identical bytecode, across 34 of the 52 files in
`FxDescription_PC.fxd`. A cache entry proves that a variant was compiled; it does **not** prove
that a particular level draws it. The existing [shader map](../engine.md#shaders) names the shader source files and their counterparts or host-only roles.
This audit checked that map, the relevant define gates, render bindings and pass order. It did
not disassemble and compare all 1,838 bytecode entries instruction by instruction.

The cache key's low 7 bits identify the file, bits 7–10 its technique and bit 11 a pixel shader;
the pixel define mask is the high 64 bits. This let the audit distinguish a cached effect from one
the shipped settings can actually turn on. The main translated families in the cache are
`rabbids/basic.fx` (514 entries), `rabbids/SfxMat.fx` (679), `postprocess_main.fx` (142),
`deferredLight.fx` (83), `crackDirt.fx` (40), `ProjectorMaterial.fx` (36) and `skyMat.fx` (6).

## Frame pass inventory

The order of the passes, the lists that feed them and the sorting are in [render_order.md](render_order.md). The exe's render frame (`0x4AEF60`, `0x47FD00`, `0x4B9120` and their callees) and the Metal frame
in `Render/Metal/Renderer.mm`, `Forward.mm`, `PostEffects.mm` and `PostProcessing.mm` were compared as
follows. Several original draws are combined into a Metal draw but retain the pixel equations.

| Original pass or effect | PC evidence | Metal path and audit result |
|---|---|---|
| Spot shadow maps and their masks | `shadowMap.fx`, `shadowFiltering.fx`, `0x4B3A90` | `shadowMap.hlsl`, `Shadows.hlsli` and `Shadows.mm`; present, including the projected masks and the light-camera caster traversal. |
| The sun, its cascades and screen shadow mask | `deferredLight.fx` tech_SunLight2D (4), `shadowFiltering.fx` tech_SunShadow_FilteringMediumDB (1), `shadowMap.fx` (ortho bias), `0x4B0330`, `0x49DA40`, `0x4AFB60` | `deferredLight.hlsl` `sunLight`, `shadowFiltering.hlsl`, `shadowMap.hlsl`, `Shadows.mm`; present (2026-10-15) without the quarter-size mask pass and the forward `USE_SUN` path (deviations.md T190). |
| G-buffer, skinned and alpha-tested meshes | `basic.fx` tech_GBuffer (39 VS, 172 PS), `SfxMat.fx` tech_GBuffer (16 VS, 24 PS) | `basic.hlsl`, `SfxMat.hlsl`, `FrameBuffers.mm`; present. The Basic dynamic flag correction is below. |
| G-buffer decals and projectors | `crackDirt.fx` (40), `textureProjection.fx` (4), `0x4BD490` | `crackDirt.hlsl`, `textureProjection.hlsl`; present with the original RGB-only target blends. |
| Deferred omni, spot and environment lights; precomputed lightmaps and SH | `deferredLight.fx` (83), `precompLighting.fxh`, `0x4AEF60` | `deferredLight.hlsl`, `precompLighting.hlsli`, `environmentLight.hlsl`; present. A single tiled draw combines the original per-light quads. The RNM lightmaps (`USE_RNM`: the ten `basic.fx` pixel shaders, run on the CPU by `tools/check_rnm_lightmap.py` and bit for bit the Metal function) since 2026-11-14: [lighting.md](lighting.md#rnm-lightmaps-type-3-use_rnm). |
| Ambient occlusion | `ambientOcclusion.fx` (14), `0x4AEF60` → `0x51A6B0` and `0x51A570` | The compute (`ambientOcclusion.hlsl`, `AmbientOcclusionBloom.mm`) is never drawn by ZOMBI: `0x4AF1E9` skips it for the "Rabbids" project. The apply runs whenever the settings' switch is on (`deferredLight.hlsl`, `ambientApply`), over a white fallback; the switch is off in shipped startup views. See below. |
| Volumetric shafts | `lightShaft.fx` (12), `0x4C8510`, `0x4C80D0` | `lightShaft.hlsl`; present, with the spot's shadow map shaping its volume. |
| Fog and smog | `fog.fx` (3), `smog.fx` (7), `0x4C3550`, `0x4BE2E0` | `fog.hlsl`, `smog.hlsl`, `smog.hlsli`; present for opaque and forward draws (the forward draws' smog since 2026-11-14, correction 4). |
| Sky and transparent materials | `skyMat.fx` (6), `basic.fx` tech_Forward, `SfxMat.fx` tech_Forward | `skyMat.hlsl`, `basic.hlsl`, `SfxMat.hlsl` and `Forward.mm`; present for their handled material classes. Sky alpha correction below. |
| Lens flare visibility, flares and dirt | `lensFlare.fx` (5), `0xC13AC0`, `0x4BAC30` | `lensFlare.hlsl`, `zd/lighting/lensFlare.hlsl`, `PostEffects.mm`; present, the five cached shaders compared instruction by instruction (2026-11-09): the query's helper cube at the end of the G-buffer pass, the A8R8G8B8 flare buffer and its clamp. Dirt restoration is an intentional deviation. |
| Scene colour, downscale, DOF, AA, bloom and blur | `postprocess_main.fx` (142), `postprocess_downscale.fx` (3), `postprocess_bloom.fx` (4), `postprocess_utils.fxh` (5) | `postprocess_main.hlsl`, `postprocess_downscale.hlsl`, `postprocess_bloom.hlsl`, `postprocess_utils.hlsl`; present, with the source's pass order and packed colour scale. |
| Refraction, grade, noise, fullscreen colour, vignette and chromatic aberration | `refraction_3DPass.fx` (16), `postprocess_main.fx`, `0x4B9120` | `refraction_3DPass.hlsl`, `postprocess_main.hlsl`; present. The vignette is intentionally restored; see below. |
| Remanence | `postprocess_main.fx` `PS_RemanenceCopy` (`tech_RemanenceCopy`) and `ENABLE_REMANENCE` | Translated 2026-11-14 (`postprocess_main.hlsl`, `PostProcessing.mm` `encodeRemanence`; regress `eye_remanence`): [postprocess.md](postprocess.md#remanence-slot-6-v-exe-data-2026-11-14). `Eye.rdp` applies it in the Nightmare's fall; `MNightmare_Topo_LGT.rdp` has the bit without the group; `_kit_PC_character_Blood.rdp` is applied by nothing. |
| Box blur, glitch, TAA | `postprocess_main.fx` and `postprocess_DigitalGlitch.fx` | Not translated. None is enabled by an applied startup setting **with its override group**. `Blur-DOF.rdp` starts unapplied. (The zoom blur is translated: `PS_ComputeZoomBlur`, [postprocess](postprocess.md).) Box blur, glitch and TAA have no shipped settings. Script-driven activation remains a separate task. |

`hdr_Rendering.fx` has no PC cache variant and its tone-map handles are never drawn (`0x485310`);
the Metal final-scene shader clamps to the PC packed range and leaves its optional tone map off.
Fire, picking and the debug shaders were checked against their separate source families. The
`zd/` shaders have no PC `.fx`: they implement depth-range recovery, tile culling, capture packing,
flare visibility/dirt and debug overlays around the original equations.

## Corrections made

1. **BasicRabbids G-buffer dynamic bit.** `basic.fx` `GM_ps_Main` sets `data.dynamic` to 1 only
   under `USE_SH` (around source line 398); 53 of the 172 cached G-buffer pixel variants have
   the `USE_SH` bit (`1 << 36`) and 119 do not. Our shader used *absence of a lightmap* as
   the test. Static unlightmapped meshes could therefore receive lights marked
   `EXCLUDE_LIGHTMAPPED_OBJECTS`, whose Metal equivalent tests this alpha in
   `deferredLight.hlsl`. It now uses `DrawUniforms.params.x`, the flag the draw setup sets when
   it selects and supplies SH. This restores the original distinction between static geometry
   without a lightmap and a dynamic SH-lit object. The compiled variants agree: the flag sits in
   the albedo target's alpha (`oC2.w` = shadow × 2/255 + dynamic/255): the 53 `USE_SH` variants
   write `shadow × 2/255 + 1/255`, the other 119 `shadow × 2/255` (60 of them the constant
   254/255, a shadow of 1), lightmapped or not.
2. **SkyMat layer-zero alpha.** `skyMat.fx` `ps_SkyMatMain` returns the sampled layer-zero alpha
   when `USE_LAYER0` is compiled, even if higher layers change its RGB; the PC cache includes a
   layer-zero pixel variant (file 31, technique 0, key `0x81F`, mask `0x4000000004`, whose bit 2
   is `USE_LAYER0`). Metal always returned 1. It now carries that alpha through. The current
   final scene path reads sky RGB, so this is a correctness fix with no expected visible change
   in the standard images.

3. **Ambient occlusion (review, 2026-10-07).** The first port drew the compute whenever the
   settings' switch was on and multiplied the whole lit scene after every light. The trace shows
   ZOMBI never draws the compute (the project gate above), and the apply multiplies only the
   baked and environment light, before the other lights; it now does both like that, with the
   white fallback. The ported compute (`ZD_AO_LYNGAME`) also drew the 16-tap technique once;
   `0x51A6B0` draws it twice, with each half of the 32 offsets, the second added (blend state 5).
   It now does, takes the normal-offset point's depth for the scale and the clip (the cache's
   `rcp r2.z`, `mad_sat r0.w, r2.z, -c0.y, c0.z`) and keeps the copy only where the edge is
   below 0.1 (`texkill`). Group `0x8`'s blend copies the target (`0x6A6940`, case 8) instead of
   fading. None of this changes a default render.

4. **Forward draws read the smog buffer (2026-11-14, OT-0131).** `ComputeForwardFogAndSmog` (`smog.fxh`)
   applies `USE_FOG` and then `USE_SMOG` in `basic.fx`, `SfxMat.fx` and `GPUSprite.fx` tech_Forward; the Metal
   forward shaders applied the fog only, and `applySmog` in `smog.hlsli` was never called. The transparency pass
   (`0x4C96C0`) keeps `USE_SMOG` in the pixel-shader mask while the smog buffer exists and the settings allow
   it, the layers keep it by their flag (BasicRabbids `0x4`, SplashRabbids `0x4`, GPUSprite `0x1`), and the cache's
   34 USE_SMOG pixel variants (`basic.fx` 9, `SfxMat.fx` 21 + 2 `tech_BackBufferCopy`, `ProjectorMaterial.fx` 4) are
   the proof of which shaders carry it: the first two families hold the smog block, the last two are their
   twins' bytes. This is the first place the audit *did* disassemble and run bytecode (`tools/check_forward_smog.py`,
   24 variants executed against `applySmog`'s formula). Visible only where a forward draw with the flag lies
   behind a smog volume (the Brick Lane freezer's smoke particles, the gas station's rain layers); details and the
   cases that change in [lighting.md](lighting.md), Fog and smog.

5. **RNM lightmaps (OT-0132, 2026-11-14).** The cache has ten pixel shaders with `USE_RNM`, all
   `basic.fx` (nine G-buffer, one lit forward), which the engine drew as a plain lightmap of the
   first of the three maps. They weigh the three maps (stages 9 to 11, the slots 1 to 3 of the
   lightmap entry, sampled with a border-addressed state) by the pixel's tangent-space normal with
   the basis (0.8165, 0, 0.577), (-0.408, -0.707, 0.577), (-0.408, 0.707, 0.577), then scale and
   offset like a plain lightmap: `tools/zombi/shadercache.py` disassembles and runs the blobs, and
   `tools/check_rnm_lightmap.py` compares them with the Metal function on 1,800 random cases (bit
   for bit). The weights use the normal map even where the PC G-buffer's lighting normal does not
   (deviations.md #2). The visible change is the Front Gates' leaf pile; the Nursery's RNM fixtures
   are almost black at night and the Safe House's `Generator_GRAPH` is hidden at load.

The default Metal output still has two **documented intentional departures from PC retail**:
the restored vignette and opaque normal maps (entries 1–2 in [deviations.md](../deviations.md)).
The default vignette is the PC build's own (deviation #1 retired 2026-11-14); `ZD_RESTORE_VIGNETTE=1` selects the Wii U look and `ZD_PC_NORMALS=1` the PC normal maps for those comparisons. The
stronger lens dirt (entry 3) was retired on 2026-11-10: the PC's own dirt is the default. These are established Wii U-oriented choices, not newly discovered shader
mistakes. They should be considered when someone says an image differs from the PC port.

## Cached paths outside the current renderer

The cache also contains `BasicOpaque` (14 variants), `GPUSprite` (12),
`PixelTransparency` (6), `SelfIllumOpaque` (6), `SimpleSprite` (4),
`VertexTransparency` (15) and `G0/scry_Rendering` (4). The six material families were
checked against the shipped Data on 2026-10-08. This is a **binding trace**, not a shader-key
trace: the layer class and active flag come from each `.mta` (`0x54CAF0`, `0x4D3DE0`), its
`.mat` slot and mesh part from `0x54B2B0` / `0x7DCEB0`, and the containing `.wor` from the
`.wog` world list. We enumerated all 3,945 `.mta` files, the 444 distinct worlds reached by
441 mission/world `.wog` files plus the kit worlds, every visible and hidden scene part with
its LODs, and reverse references through `.mat`, `.geo`, `.vii`, `.ssg` and `.trg`. Every world
loaded for this check; some individual objects still produced parser warnings. The table's
“initially drawable” means only an active layer on a scene part not marked hidden at load; it
does not prove the object passes every retail view, sector or script condition. A cached variant
alone does not establish any of those conditions.

| Cached family and shipped layer | Reachability from shipped data |
|---|---|
| `BasicOpaque` / `BasicOpaque` | **Initially drawable** in gameplay worlds. `Material 349.mta` (`0A202734`) is on `BLoH6shopB` in `MBrkLnSM_Topo_LA.wor` (`ADD0B21E`), loaded by `M02_SupermarketEXTtoSupermarketSAS1.wog` (`ADD19183`) and the M08/M11 Supermarket states. `Ground_Default.mta` (`08025E0B`) also binds to parts in the Palace (`MBukPaBFP_Topo_LA`) and Front Underground (`MBukPaBFU_Topo_LD`). The scan found 12 active, unhidden part/LOD bindings and 51 hidden bindings. |
| `GPUSprite` / `GPUSprite` | **Drawn (2026-10-15), by the GPU sprite packs** ([gpu_sprite.md](gpu_sprite.md)). Four active `VFX_Rain_SplashSurface_*.mta` layers belong to `VFX_Rain_SplashSurface.mat` (`06D0FBDA`). Seven `.ssg` components reference that list: one in `BrkLnGS_Topo_A_VFX_DayRain.wor` (`58009110`, M11 Gas Station states), which never turns on (known-bugs.md #186), and six in `MBukPaOut_A_Topo_VFX.wor` (`690000F8`, Front Gates states), which the weather turns on (`0x102BAF10`). They are no mesh parts: their generators spawn sprites into the packs, which the forward list draws with `tech_Forward` (file 21). The cache's twelve entries are the four layers' variants: vertex `USE_ALPHABLEND` + `USE_EXTRUSION_BIT0` with `USE_SUB_SPRITE` or `USE_DEPTH_TRANSPARENCY` or neither, pixel the same with `USE_RGB10A2`, and a no-extrusion (mesh) pair; no lit, rotating or animated variant. `shaders/material/GPUSprite.hlsl` follows the `.fx` for the extrusion path. |
| `PixelTransparency` / `PixelLitTransparency` | **No initially drawable scene part found.** The literal `PixelTransparency` class never appears in an `.mta`; the two `PixelLitTransparency` layers of `Glass.mta` (`080281CA`) and `LD_Crystal.mta` (`52D084CB`) follow decoded BasicOpaque / Refraction and VertexLitTransparency layers. Their payloads are decoded since 2026-11-13 (`0x4F2D30`, version 9: [material.md](material.md#material-layer-classes-ot-0144)); `tools/data_census.py materials` finds them on `LD_Material`, `LD_MaterialXYZ` and `LD_Surface`: 63 objects in 25 worlds, all level-design parts. No scanned world part selects either as an active, unhidden draw. `Glass.mta` appears on a hidden Thames LD part; the `.mat` lists also contain both as unused or potentially scripted slots. The class's draw (`0x4F2600`) is not mirrored (deviations.md T351). |
| `SelfIllumOpaque` / `SelfIllum` | **Initially drawable** `Cinescreen_RoomGuard.mta` (`87D125E7`) is on the flat screen in `Buckingham_BunkerHUB_RoomGuard_CINE.wor` (`87D11305`), included by `M05_BunkerHUBtoBunkerRQ.wog` and other bunker states. Fifteen more screen bindings in five CCTV worlds are hidden at load and need script reveal. The shipped class name is `SelfIllum`; its key selection is below. |
| `SimpleSprite` / `SimpleSprite` | **No initially drawable world mesh.** Seventeen `.mta` layers include `PS3_PAD_BUTTONS`, reticles and other HUD/font assets. Three bind to the hidden `_fonts.obj` in `_kit_fixe.wor` (`44D02A7A`); none binds to an unhidden mission-world part. The STR/HUD glyph path can still use `FONTS.mat` separately and is not settled by a world-mesh scan. The class is decoded since 2026-11-13 (`0x4D7FA0`, version 7: [material.md](material.md#material-layer-classes-ot-0144)), the STR font sources read their texture and colour through it, and all 17 layers bind to `FONTS.mat` only (`tools/data_census.py materials`: `Fonts.PC.geo`, `_fonts.obj`, `_kit_fixe.wor`); the class's world-mesh draw is not mirrored (deviations.md T351). |
| `VertexTransparency` / `VertexLitTransparency` | **Initially drawable** `VhLoBigRedBusWindows.mta` (`43D00419`) on `VhLoBigRedBus` in `BrkLnNur_Topo_LA_03.wor` (`1E0081F5`), loaded by M12 Nursery states. The bullet's three shipped `.trg` files also reference `VFX_Trail.mat` (`08026FCF`) with its active `VFX_Light_Trail.mta` layer; the XMen trail renders through that class. Five broken-glass LD parts in Ravens Flat have the class but their layers start inactive; other world hits are hidden. The trail's no-lighting selection is traced below, retiring T67's [I]. |

Reverse references to the 21 `.mat` lists containing these layers yielded 599 `.geo`, 19
`.vii`, seven `.ssg` and three `.trg` links. None names a character puppet or weapon mesh;
the two “Zombi” matches are collision geometry. This excludes direct character mesh bindings
to these particular lists, but does not exclude later material animation, scripted layer
activation, UI text, or a shader key selected by a runtime component. The scan made no shader
port or renderer change by itself. The following material pass adds the initially drawable paths.
Video, editor, debug and system cache families remain outside this reachability check.

## Initially drawable cached material ports (2026-10-08)

The PC cache variants below are keyed by file, technique and defines as described in
[material.md](material.md#the-pc-shader-cache-cachefxlist_pcfxl). The exe chooses a technique and
adds the material, mesh and view defines; the exact 128-bit key can vary with vertex format,
lightmap, RLI and RGB10A2. The cited cache entries establish the equations used here. The Metal
passes use the cache's PC maths, with the shipped PC `.fx` sources as readable labels, not Wii U
source code.

| Check | Evidence and result |
|---|---|
| [V] VertexLitTransparency, bus | `0x4F6200` registers file 35; `0x4F6930` selects technique 0 when global `+4` and material `+0x190` are zero. `VhLoBigRedBusWindows.mta` has `+0x190 = 0`, no UV modifier or detail texture. File-35 technique-0 has lit VS keys `0x0023` and `0x0184000000000023` (the latter includes the mesh RLI and compressed-position defines), with PS key `0x0823` and its PC RGB10A2 variant. The translated VS sums the cached full-Lambert omni/spot and ambient terms, multiplies the material colour, adds the material's `+0x1D8` self-illumination, then multiplies vertex colour; the PS samples the window texture. `ZD_PICK` at Nursery camera `-142.1,314.5,2,90,0`, pixel `400,330`, lists `VhLoBigRedBusWindows.mta` as a forward draw. |
| [V] VertexLitTransparency, XMen trail | The active `VFX_Light_Trail.mta` (`08026FD2`) has `+0x190 = 1`; `0x4F6930` therefore selects technique 1, `vs_Transparency_NoLighting` + `ps_Transparency_Vertex` (file-35 cache keys `0x01840000000000A3` and `0x08A3`, with the RGB10A2 PS variant). The cached VS has no `USE_UV_TRANSFORM` despite the material's stored rotation modifier: the strip now uses unmodified UVs. This retires T67's no-lighting [I]. |
| [V] BasicOpaque, shop and ground | `0x49A290` registers file 16; `0x49AB40` selects technique 0, `tech_CreateGBufMono`, in the deferred path. `Material 349.mta` has neither UV transform nor XYZ mapping: plain VS `0x0010` / PS `0x0810`, with mesh RLI/compressed-position VS `0x0184000000000010` when those geometry defines are present. It is the untextured grey shop strip. `Ground_Default.mta` has a planar UV mapper (`axis 0x21`) and `+0x218 = 1`, the loader's `m_isLevelDesignMaterial`: `0x49AB40` sets `USE_XYZ_MAPPING` and `USE_UV_TRANSFORM`; file-16 VS `0x0184800180000010` and PS `0x0810`/high `0x00100000` are the cached combination with the common planar and geometry bits. Its PS chooses yz/xz/xy object-space axes by the dominant normal and scales them by the UV-row lengths, as the PC shader does. `+0x20C = 0` is `USE_COLOR2_MOD`, not the XYZ switch. The G-buffer shader uses `0x4EE3D0`'s light-parameter channel order. `ZD_PICK` lists `Material 349.mta` at `-23.2,123.4,2.75,180,0` and `Ground_Default.mta` at Palace `-257.5,120,7,180,0`; the latter is visible as the grey centre panel in the albedo view. |
| [V] SelfIllum, guard-room screen | `0x4F5230` registers file 29 technique 0. The exe's draw setup `0x4F56B0` loads diffuse and optional mask textures, sets tone-map only from the view's `+0x264`, and `0x4F58B7` enables UV transform only when the mapper has active modifiers. Its pixel constants at `0x4F579A`–`0x4F5836` multiply diffuse **alpha** by `+0x58`, mask colour by `+0x9C × +0xA0`; `0x4F583D` gates opacity clipping by `+0x7C`, `+0x5C` and blend state. `Cinescreen_RoomGuard.mta` has no mask, no opacity clip and no UV transform: file-29 technique-0 plain VS `0x001D` (or `0x018400000000001D` with mesh RLI/compressed position), PS `0x081D` (plus the PC RGB10A2 bit). `ZD_PICK` at `-3.2,-20,2.2,90,0` lists its forward layer. Its `CCTV_Guard.tex` is a Bink animated texture (`0x54E8E0` → `0x4DA240`); the current render shows a decoded frame instead of the former white screen. |
| [V] Parser continuation | `0x49B100`, `0x4F6E00` and `0x4F5980` now consume all shipped fields of their classes: `Glass.mta` reaches its later PixelLitTransparency layer, `LD_Crystal.mta` reaches its later layer, and `Cinescreen_RoomGuard.mta` reaches its SplashRabbids layer. `zd_dump --check-materials`: 3,945 parsed, zero failures, 3,850 complete to their exact last byte at that date (all 3,944 the exe can make since OT-0144, [material.md](material.md#material-layer-classes-ot-0144)). |

[V] All nine shipped SelfIllum layers have blend state 27 (`0x1B`), no mask, no opacity
test and no UV modifier (`zd_dump --check-materials` material sweep); the same
plain material variant covers the script-revealed screens once they are activated.

The original ambient-occlusion code is a sharper example of that distinction: its seven
compiled techniques (file 9: 0, 3, 4, 5, 6, 7, 8) are exactly what `0x51A6B0` and `0x51A570`
draw, yet ZOMBI never draws the compute. `0x4AEF60` calls `0x51A6B0` only when the project isn't
"Rabbids" (`0x4AF1E9`), and the PC runs as "Rabbids" (`0x45B8EF`; default.cfg's
`ProjectID = RABBIDS`). The apply `0x51A570` has no such gate: with the settings' switch on it
multiplies the baked and environment light by `1 − contrast` from the device's white fallback
texture ([known-bugs.md](../known-bugs.md) #80). Eight `.rdp` have `+0xC8` enabled. Five of them
claim the AO group `0x8`, but each of those five starts unapplied (MDF flags bit 0 clear). The
other three do not claim group `0x8`; an applied block with the group can therefore override
their enabled value. In the gas-station startup view, `BrkLnGS_Topo_A_LGT_Day.rdp` wins group
`0x8` at priority 216 with AO off. `ZD_FORCE_AO=0.55` forces the switch (ZOMBI's darkening), and
`ZD_AO_LYNGAME=1` adds the compute as the LyNGame project would draw it; [lighting.md](lighting.md)
records the trace, the source equations, settings fields and sample-pattern limit.

## Verification

`zd_dump --check-materials` checks resource boundaries; `ZD_PICK` identifies live material variants. The `gs_park_ao` / `gs_park_ao_lyngame` cases exercise the forced AO switches, and the volumetric/sector views cover light-start caster traversal. No live Windows retail capture has established image-level parity for every shader variant.
