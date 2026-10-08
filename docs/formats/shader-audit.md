# PC shader audit (2026-10-07)

This is the source and cache check for the Metal shaders in `engine/shaders/`. The PC depot's
`Shaders/*.fx` and `*.fxh` describe the intended equations and pass interfaces;
`Cache/fxlist_PC.fxl` is the authority for the combinations the PC build compiled. The cache has
1,838 shader entries, of which 574 refer to identical bytecode, across 34 of the 52 files in
`FxDescription_PC.fxd`. A cache entry proves that a variant was compiled; it does **not** prove
that a particular level draws it. The existing [shader map](../engine.md#shaders) names all 42
current shader source files (28 `.metal`, 14 headers) and their counterparts or host-only roles.
This audit checked that map, the relevant define gates, render bindings and pass order. It did
not disassemble and compare all 1,838 bytecode entries instruction by instruction.

The cache key's low 7 bits identify the file, bits 7–10 its technique and bit 11 a pixel shader;
the pixel define mask is the high 64 bits. This let the audit distinguish a cached effect from one
the shipped settings can actually turn on. The main translated families in the cache are
`rabbids/basic.fx` (514 entries), `rabbids/SfxMat.fx` (679), `postprocess_main.fx` (142),
`deferredLight.fx` (83), `crackDirt.fx` (40), `ProjectorMaterial.fx` (36) and `skyMat.fx` (6).

## Frame pass inventory

The exe's render frame (`0x4AEF60`, `0x47FD00`, `0x4B9120` and their callees) and the Metal frame
in `render/metal/renderer.mm`, `forward.mm`, `effects.mm` and `postprocess.mm` were compared as
follows. Several original draws are combined into a Metal draw but retain the pixel equations.

| Original pass or effect | PC evidence | Metal path and audit result |
|---|---|---|
| Spot shadow maps and their masks | `shadowMap.fx`, `shadowFiltering.fx`, `0x4B3A90` | `shadowMap.metal`, `Shadows.h` and `shadows.mm`; present, including the projected masks and the light-camera caster traversal. |
| G-buffer, skinned and alpha-tested meshes | `basic.fx` tech_GBuffer (39 VS, 172 PS), `SfxMat.fx` tech_GBuffer (16 VS, 24 PS) | `basic.metal`, `SfxMat.metal`, `gbuffer.mm`; present. The Basic dynamic flag correction is below. |
| G-buffer decals and projectors | `crackDirt.fx` (40), `textureProjection.fx` (4), `0x4BD490` | `crackDirt.metal`, `textureProjection.metal`; present with the original RGB-only target blends. |
| Deferred omni, spot and environment lights; precomputed lightmaps and SH | `deferredLight.fx` (83), `precompLighting.fxh`, `0x4AEF60` | `deferredLight.metal`, `precompLighting.h`, `environmentLight.metal`; present. A single tiled draw combines the original per-light quads. |
| Ambient occlusion | `ambientOcclusion.fx` (14), `0x4AEF60` → `0x51A6B0` and `0x51A570` | The compute (`ambientOcclusion.metal`, `ambient_occlusion.mm`) is never drawn by ZOMBI: `0x4AF1E9` skips it for the "Rabbids" project. The apply runs whenever the settings' switch is on (`deferredLight.metal`, `ambientApply`), over a white fallback; the switch is off in shipped startup views. See below. |
| Volumetric shafts | `lightShaft.fx` (12), `0x4C8510`, `0x4C80D0` | `lightShaft.metal`; present, with the spot's shadow map shaping its volume. |
| Fog and smog | `fog.fx` (3), `smog.fx` (7), `0x4C3550`, `0x4BE2E0` | `fog.metal`, `smog.metal`, `smog.h`; present for opaque and forward draws. |
| Sky and transparent materials | `skyMat.fx` (6), `basic.fx` tech_Forward, `SfxMat.fx` tech_Forward | `skyMat.metal`, `basic.metal`, `SfxMat.metal` and `forward.mm`; present for their handled material classes. Sky alpha correction below. |
| Lens flare visibility, flares and dirt | `lensFlare.fx` (5), `0xC13AC0`, `0x4BAC30` | `lensFlare.metal`, `zd/lighting/lensFlare.metal`, `effects.mm`; present. Dirt restoration is an intentional deviation. |
| Scene colour, downscale, DOF, AA, bloom and blur | `postprocess_main.fx` (142), `postprocess_downscale.fx` (3), `postprocess_bloom.fx` (4), `postprocess_utils.fxh` (5) | `postprocess_main.metal`, `postprocess_downscale.metal`, `postprocess_bloom.metal`, `postprocess_utils.metal`; present, with the source's pass order and packed colour scale. |
| Refraction, grade, noise, fullscreen colour, vignette and chromatic aberration | `refraction_3DPass.fx` (16), `postprocess_main.fx`, `0x4B9120` | `refraction_3DPass.metal`, `postprocess_main.metal`; present. The vignette is intentionally restored; see below. |
| Remanence, zoom blur, box blur, glitch, TAA | `postprocess_main.fx` and `postprocess_DigitalGlitch.fx` | Not translated. None is enabled by an applied startup setting **with its override group**: remanence is set in `MNightmare_Topo_LGT.rdp` but that block lacks group `0x1000`; `Eye.rdp` and `_kit_PC_character_Blood.rdp` start unapplied. `RDP_Scanner.rdp` (zoom blur) and `Blur-DOF.rdp` start unapplied. Box blur, glitch and TAA have no shipped settings. Script-driven activation remains a separate task. |

`hdr_Rendering.fx` has no PC cache variant and its tone-map handles are never drawn (`0x485310`);
the Metal final-scene shader clamps to the PC packed range and leaves its optional tone map off.
Fire, picking and the debug shaders were checked against their separate source families. The
`zd/` shaders have no PC `.fx`: they implement depth-range recovery, tile culling, capture packing,
flare visibility/dirt and debug overlays around the original equations.

## Corrections made

1. **BasicRabbids G-buffer dynamic bit.** `basic.fx` `GM_ps_Main` sets `data.dynamic` to 1 only
   under `USE_SH` (around source line 398); 53 of the 172 cached G-buffer pixel variants have
   the `USE_SH` bit (`1 << 36`) and 119 do not. The Metal shader used *absence of a lightmap* as
   the test. Static unlightmapped meshes could therefore receive lights marked
   `EXCLUDE_LIGHTMAPPED_OBJECTS`, whose Metal equivalent tests this alpha in
   `deferredLight.metal`. It now uses `DrawUniforms.params.x`, the flag the draw setup sets when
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

The default Metal output still has three **documented intentional departures from PC retail**:
the restored vignette, opaque normal maps and stronger lens dirt (entries 1–3 in
[deviations.md](../deviations.md)). `ZD_PC_VIGNETTE=1`, `ZD_PC_NORMALS=1` and
`ZD_PC_LENS_DIRT=1` select the PC behaviour for
those comparisons. These are established Wii U-oriented choices, not newly discovered shader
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
| `GPUSprite` / `GPUSprite` | **World component reached; weather activation remains conditional.** Four active `VFX_Rain_SplashSurface_*.mta` layers belong to `VFX_Rain_SplashSurface.mat` (`06D0FBDA`). Seven `.ssg` components reference that list: one in `BrkLnGS_Topo_A_VFX_DayRain.wor` (`58009110`, M11 Gas Station states) and six in `MBukPaOut_A_Topo_VFX.wor` (`690000F8`, Front Gates states). The weather script starts the splashes ([vfx.md](vfx.md)); they are not mesh parts and this scan did not establish when they draw. |
| `PixelTransparency` / `PixelLitTransparency` | **No initially drawable scene part found.** The literal `PixelTransparency` class never appears in an `.mta`; the only two `PixelLitTransparency` class strings are later active layers of `Glass.mta` (`080281CA`) and `LD_Crystal.mta` (`52D084CB`). Their preceding `BasicOpaque` and `VertexLitTransparency` layers respectively stop the current parser, so the second layers were verified from raw layer bytes and flags, not decoded class payloads. No scanned world part selects either as an active, unhidden draw. `Glass.mta` appears on a hidden Thames LD part; the `.mat` lists also contain both as unused or potentially scripted slots. The exe's exact shader-key mapping for `PixelLitTransparency` is still open. |
| `SelfIllumOpaque` / `SelfIllum` | **Initially drawable** `Cinescreen_RoomGuard.mta` (`87D125E7`) is on the flat screen in `Buckingham_BunkerHUB_RoomGuard_CINE.wor` (`87D11305`), included by `M05_BunkerHUBtoBunkerRQ.wog` and other bunker states. Fifteen more screen bindings in five CCTV worlds are hidden at load and need script reveal. The shipped class name is `SelfIllum`; the exact selection of cached `selfIllumOpaque.fx` variants needs its shader-key trace. |
| `SimpleSprite` / `SimpleSprite` | **No initially drawable world mesh.** Seventeen `.mta` layers include `PS3_PAD_BUTTONS`, reticles and other HUD/font assets. Three bind to the hidden `_fonts.obj` in `_kit_fixe.wor` (`44D02A7A`); none binds to an unhidden mission-world part. The STR/HUD glyph path can still use `FONTS.mat` separately and is not settled by a world-mesh scan. |
| `VertexTransparency` / `VertexLitTransparency` | **Initially drawable** `VhLoBigRedBusWindows.mta` (`43D00419`) on `VhLoBigRedBus` in `BrkLnNur_Topo_LA_03.wor` (`1E0081F5`), loaded by M12 Nursery states. The bullet's three shipped `.trg` files also reference `VFX_Trail.mat` (`08026FCF`) with its active `VFX_Light_Trail.mta` layer; the XMen trail renders through that class. Five broken-glass LD parts in Ravens Flat have the class but their layers start inactive; other world hits are hidden. The trail currently selects the PC source's no-lighting variant [I: shader-key branch still untraced, [deviations.md](../deviations.md) T67]. |

Reverse references to the 21 `.mat` lists containing these layers yielded 599 `.geo`, 19
`.vii`, seven `.ssg` and three `.trg` links. None names a character puppet or weapon mesh;
the two “Zombi” matches are collision geometry. This excludes direct character mesh bindings
to these particular lists, but does not exclude later material animation, scripted layer
activation, UI text, or a shader key selected by a runtime component. The scan made no shader
port or renderer change. The existing [engine gaps](../engine.md) describe the unported paths.
Video, editor, debug and system cache families remain outside this reachability check.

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

Built with `ninja -C engine/build-check`. Captured the pre-change branch's 60 render baselines
and added an AO-on baseline for the new `gs_park_ao` case. The final
`ZD_BIN=engine/build-check tools/regress.sh` run passed all 61 render views and 123 headless
gameplay checks. The standard gas-station view resolves AO off at group priority 216;
its capture is pixel-identical before and after the AO pass. `ZD_FORCE_AO=0.55` on the same
1280×720 view runs the gated pass and changes 8,573 pixels by more than two 8-bit levels.
The shader corrections changed only a handful of pixels in the standard views, so the
comparison rules out a broad visual regression; source and cache analysis above establishes the
corrected conditions. No live Windows retail capture was available for image-level parity testing.

Review (2026-10-07), against baselines from `42937ca` (before the shadow, shader and AO commits),
62 renders and 123 headless checks: every headless check is identical. The images that differ are
the three volumetric views (`swamp_crypt_shaft`, `swamp_crypt_gate_loaded`,
`ravens_flat_outer_wall`) and seventeen Safe House subway, weapon and Ravens Flat views
(`pistol_*`, `rifle_bolt`, `subway_*`, `zombie_*`, `bat_blood_on_cam`, `ravens_flat_disco_room`;
up to about 2,300 pixels; five more change under the 300-pixel threshold), all from the light-start caster traversal: with `ZD_NO_SECTORS=1`
the before and after images of `pistol_aimed` and `ravens_flat_disco_room` are pixel-identical,
and `ZD_LOG_SECTORS=1` shows each spot's map now starting in its own sector. The dynamic-bit and
sky-alpha corrections change no standard image. `gs_park_ao` and `gs_park_ao_lyngame` differ by
design (the forced switch). The review's own AO changes leave the 60 standard renders bit-identical to `eafe1da`'s;
only the two forced-AO views change.
