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
| Ambient occlusion | `ambientOcclusion.fx` (14), `0x4AEF60` → `0x51A6B0` and `0x51A570` | `ambientOcclusion.metal` and `ambient_occlusion.mm`; 16-tap quarter-size AO with full-size edge resolve, settings-gated and inactive in shipped startup views. |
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
   without a lightmap and a dynamic SH-lit object.
2. **SkyMat layer-zero alpha.** `skyMat.fx` `ps_SkyMatMain` returns the sampled layer-zero alpha
   when `USE_LAYER0` is compiled, even if higher layers change its RGB; the PC cache includes a
   layer-zero pixel variant (file 31, technique 0, key `0x81F`, mask `0x4000000004`, whose bit 2
   is `USE_LAYER0`). Metal always returned 1. It now carries that alpha through. The current
   final scene path reads sky RGB, so this is a correctness fix with no expected visible change
   in the standard images.

The default Metal output still has three **documented intentional departures from PC retail**:
the restored vignette, opaque normal maps and stronger lens dirt (entries 1–3 in
[deviations.md](../deviations.md)). `ZD_PC_VIGNETTE=1`, `ZD_PC_NORMALS=1` and
`ZD_PC_LENS_DIRT=1` select the PC behaviour for
those comparisons. These are established Wii U-oriented choices, not newly discovered shader
mistakes. They should be considered when someone says an image differs from the PC port.

## Cached paths outside the current renderer

The cache also contains variants for material families not yet handled by the renderer:
`BasicOpaque` (14), `GPUSprite` (12), `PixelTransparency` (6), `SelfIllumOpaque` (6),
`SimpleSprite` (4), `VertexTransparency` (15) and `G0/scry_Rendering` (4). The existing
[engine gaps](../engine.md) call out the other material classes and the rain splashes. A cached
variant alone does not establish which current level or object visibly needs it; these require
material and scene reachability checks before a source-faithful port. Video, editor, debug and
system families in the cache similarly do not establish a gameplay pass.

The original ambient-occlusion code is a useful example of that distinction. Eight `.rdp` have
`+0xC8` enabled. Five of them claim the AO group `0x8`, but each of those five starts unapplied
(MDF flags bit 0). The other three do not claim group `0x8`; an applied block with the group can
therefore override their enabled value. In the gas-station startup view,
`BrkLnGS_Topo_A_LGT_Day.rdp` wins group `0x8` at priority 216 with AO off. The translated AO
pass is therefore idle there. A script that applies one of the dormant AO blocks **and lets it
win group `0x8`** would turn the pass on once script-driven modifier activation is implemented.
`ZD_FORCE_AO=0.55` can exercise it now; [lighting.md](lighting.md) records the source equations,
settings fields and sample-pattern limit.

## Verification

Built with `ninja -C engine/build-check`. Captured the pre-change branch's 60 render baselines
and added an AO-on baseline for the new `gs_park_ao` case. The final
`ZD_BIN=engine/build-check tools/regress.sh` run against all 61 is in progress; the preceding
60-render suite and its 123 headless gameplay checks passed. The standard gas-station view resolves AO off at group priority 216;
its capture is pixel-identical before and after the AO pass. `ZD_FORCE_AO=0.55` on the same
1280×720 view runs the gated pass and changes 8,573 pixels by more than two 8-bit levels.
The shader corrections changed only a handful of pixels in the standard views, so the
comparison rules out a broad visual regression; source and cache analysis above establishes the
corrected conditions. No live Windows retail capture was available for image-level parity testing.
