# Materials and textures: .mat, .mta, .tex, .tdt

```
.geo ──► .mat ─── element material ID picks one ──► .mta ──► class data ──► texture slots ──► .tex ──► .tdt
```

Parsers: [material.py](../../tools/zombi/material.py) and [texture.py](../../tools/zombi/texture.py).

## Reference table offsets

For these types (and `.geo`, `.vii`, `.wor`), a reference's third field is the **byte offset in section 1 where the referenced key is stored inline**. Examples: `.mat` 8, `.tex` 83 (`0x53`). `.obj` is the exception: there, the same field is a component class ID.

## .mat (tag `MAT_`, v4)

Loader: `zd_MAT_Load` (`0x54B2B0`).

`u16 flags, u16 0xFFFF, u16 version (4), u16 count, u32 .mta key[count]`

A mesh element uses entry `element.index` (the element's `u16` at +4). This is 3ds Max-style multi/sub-object: the index isn't the element's position, and lists often have more entries than the mesh uses. A key of 0 leaves its slot null (the loader only loads the others, in place); a part whose slot is null has no material, so no layer draws it. 19 of the game's 17,963 GPU groups point at a null or missing slot: gore zones (`GORE.mat` slots 2 and 3; the Nursery's `GoreZone02b`, which the engine used to draw as a white sheet under the corpses), test tags, a collision mesh and a video placeholder.

## .mta (tag `MTA`, v3, inner version 6)

Loader: `zd_MTA_Load` (`0x54CAF0`). All 3,945 in the game are version 6.

`u32 version, u16, f32 (1.0), u32, u32, u32, u16 layer count`, then per layer:

- `char[0x40]` class name, instantiated as `K3D_material_<name>` from a class registry. `K3D_material_BasicTransparent` is hard-renamed to `PixelLitTransparency`.
- `u32 flags (+0x08), u32 group ID (+0x14), string (u32 length + bytes), u32 sub-material key (.mat, +0x20), u32 (+0x18)`. Flags bit 0 marks the layer **inactive**: `0x4D3DE0` sets the draw's `+0xF` bit 0 to its inverse and the draw loop `0x5A6580` skips it; scripts switch layers with `MAT_ActivateMaterialMask`. 62 materials have layer 0 inactive (a few skies, `Gl_Gl_LoU_Glass`, some ceilings, VFX overlays); 118 layers in all. The data fits: the runtime overlays (HeavyRain, puddle ripples, Burning, some Putrefaction) are the inactive ones, the LightRain ones are active. The group ID names what a layer is for: 1 "LightRain …", 2 "HeavyRain …", 11 Putrefaction, 12 Burning, 14 / 15 blood light / heavy, 16 BlackBurnt, 51 pickable weapon, 31–33 others. The sub-material is a library: a material animation instance of the material (`MATANIM_CreateInstanceAnim`, `0x4EB000` → `0x4EA9F0`) clones every layer of every `.mta` in that `.mat` and appends it, and the gamecode switches them on by group (the zombies', survivors' and weapons' libraries `VFX_*_Generic_*Shaders.mat`, whose blood layers are `K3D_material_Projector` for the zombies and SplashRabbids for the arms and weapons: [../gameplay/gore.md](../gameplay/gore.md) 7, 8; Material animation instances below). The render instance keeps a layer-enable mask (visual instance `+0xF0`, all bits set by default, `0x4D08A2`) that messages 0x62 and 0x67 change per group; nothing in the AI DLL calls `MAT_ActivateMaterialMask`.
- Every active layer is its own draw, each in the pass its class and settings pick (the layer loop `0x5A6EA0`). The engine does the same. Every class of the shipped data is decoded since OT-0144 ([Material layer classes](#material-layer-classes-ot-0144)), so the white opaque stand-in for an undecoded base layer is left only for a class whose loader fails; the layers that never draw scene colour (`CastShadowOnly`, `PostProcessMask`, `LDRBloom`, `Refraction`, and the unreached `SimpleSprite` and `PixelLitTransparency`) are skipped. `ZD_FIRST_LAYER=1` draws only the first active layer, for comparisons. The rule comes from the code; a few character materials would show odd layers (`H_COP_Suit`'s `TEST_Body_GreenCOP`), which are probably switched by script.
- class data, read by the class's virtual `Load` (vtable +100)

Classes in use (count of `.mta` files by base layer):

| Class | Count | Load | Shader |
|---|---|---|---|
| BasicRabbids | 2,734 | `0x500400` | `rabbids/basic.fx` |
| SplashRabbids | 861 | `0x5028F0` | `rabbids/SfxMat.fx` |
| CrackDirt | 219 | `0x4F0530` | `material/crackDirt.fx` |
| BasicOpaque | 55 | `0x49B100` | `material/basicOpaque.fx` |
| others (11 classes) | 76 | | |

The 19 classes the exe registers (the `K3D_material_<name>` strings `0xC6AA94`..`0xC70710`): BasicRabbids, SplashRabbids, CrackDirt, BasicOpaque, SkyMat, SmogRabbids, Refraction, Projector, VertexLitTransparency, SelfIllum, GPUSprite, **LDRBloom, PostProcessMask, SimpleSprite, CastShadowOnly, PixelLitTransparency** and, in no shipped file, SphericalBillboard, AnimLayers and BasicTransparent (which `0x54CAF0` renames to PixelLitTransparency when the name is the full `K3D_material_BasicTransparent`). The data's layer count by class: BasicRabbids 2,753, SplashRabbids 1,001, CrackDirt 220, BasicOpaque 69, PostProcessMask 68, Refraction 34, SimpleSprite 17, VertexLitTransparency 17, SkyMat 11, SelfIllum 9, GPUSprite 4, LDRBloom 4, Projector 2, SmogRabbids 2, PixelLitTransparency 2, CastShadowOnly 1, and one layer named SpecularEnvLight, which is no class.

### Newly decoded cached classes

`BasicOpaque` (55 base layers, shipped class version 20) loads at `0x49B100`. The version-16-and-later path calls the diffuse/detail reader `0x4EEC20`, three UV mappers and the other component readers `0x4EEB90`, `0x4EF3A0`, `0x4EE970`, `0x4EF2D0`, `0x4EF1C0` and `0x4EE880`. Its `+0x20C` flag controls `USE_COLOR2_MOD`; `+0x218` (`m_isLevelDesignMaterial`) controls `USE_XYZ_MAPPING` at `0x49AB40`. The common scene path is file 16, technique 0, `tech_CreateGBufMono`; its draw constants include `0x4EE3D0`'s light parameters (specular power, cube intensity divided by four, cube blur, specular intensity). `Material 349.mta` is the untextured Supermarket shop strip; `Ground_Default.mta` is the Palace and Front Underground ground with `USE_XYZ_MAPPING`, choosing object-space texture axes by the dominant normal (`GM_ps_Main`). Both now reach the G-buffer shader. See [shader-audit.md](shader-audit.md#initially-drawable-cached-material-ports-2026-10-08) for cache keys and checks.

`VertexLitTransparency` (shipped class version 8) loads at `0x4F6E00`. Its diffuse colour stores four floats in B, G, R, A order followed by intensity; the previously omitted alpha made the parser stop four bytes before the next layer. The loader also reads self-illumination B, G, R at `+0x1E0..+0x1D8`; `0x4F6930` passes those into the lit vertex shader. `0x4F6930` picks file 35 technique 0 for the Nursery bus windows (`+0x190 = 0`) and technique 1, the no-lighting VS, for the active XMen trail layer (`+0x190 = 1`). Its two UV mappers and blend state are read through the tail. The trail's cached technique-1 VS lacks a UV-transform define, so its stored rotation modifier does not change the drawn strip.

`SelfIllum` (shipped class version 3) loads at `0x4F5980`; draw setup `0x4F56B0` selects file 29 technique 0. The class has separate diffuse and mask textures and colours, an opacity-test flag at `+0x7C`, an alpha scale at `+0x58`, and a UV mapper. All nine shipped SelfIllum layers have blend state `0x1B`, no mask, no opacity test and no UV modifier. The guard-room `Cinescreen_RoomGuard.mta` uses `CCTV_Guard.tex`, a [Bink animated texture](video.md); the monitor render now displays a decoded frame. **Its pass mask** (vt+`0x28`, `0x4F5FA0`; the exclusion vt+`0x2C`, `0x4F5F90`, is 2 when `+0x5C` is set): `+0x5C` set gives `8` (the transparency list); clear gives `0x100`, and `0x120` when the blend state (`+0x54` after the loader's translation, `0x4F5980`: the file's 0 gives `0x1B`, 1 `0x1D`, 5 `0x1A`) is `0x1B` or `0x1A`. All nine shipped layers (the Safe House's `Screen_SafeHouse01` to `05`, the guard room's) have `+0x5C` clear and state `0x1B`: mask `0x120`, so the item is in the G-buffer list and in the list the pass "End final shading" draws after the lights (`0x4C90C0`, [render_order.md](render_order.md) 1 step 7), never in the transparency list; the "Z Color buffer" pass (mask `0x20`) draws it too, depth only, so a screen's depth is in the depth buffer before the lights (render_order.md 1, The Z Color buffer pass). A `0x100` without `0x20` (another blend state) would be in no list (the list `+0x74C` is split off the G-buffer list): none shipped. The engine: `K3D::MaterialLayer::SelfIllum::passMask`, `GpuMaterial::selfIllumFinalShading`, `FinalShading.mm`.

`GPUSprite` ("GPU Sprite Material", the rain splashes' four layers, class version 0) loads at `0x4FC000`, every field whatever the version; its draw setup `0x4FB890` selects `material/GPUSprite.fx` `tech_Forward` (file 21). The fields and what the draw makes of them are in [gpu_sprite.md](gpu_sprite.md) 5.

**Material flags.** The u16 after the `.mta` version (`zd_MTA_Load` `0x54CAF0`): `0x80` double-sided (445 of 3,945 materials, e.g. bushes and fog planes; `0x4D38B0` → `0x5AE800`). A draw part is back-face culled (`0x5A8540`, in every pass, the transparent list included) when its `.vii` draw mask has `0x4` and its material isn't double-sided; a draw mask bit `0x8` flips the direction, and the view collection sets it once per mirrored axis of the `.vii` (instanceFlags bits 1, 2, 4; `0x47F5E0`: the instance's mask is `(vii | 0xFEB9BDCA) & view+0x270 | vii & 0xFEB9BDCA`, then `^ 8` per axis; no shipped `.vii` has `0x8` itself). The spot shadow maps' depth batch ignores the double-sided flag (lighting.md, Spot shadow maps).

**Pass flags** (`+0x18`, the u32 after the float at `+0x4`): bit 2 adds the spot shadow-map pass (mask 2) to every layer (`0x499AA0`). 2,534 BasicRabbids materials have it; glass and a few others (200 BasicRabbids, 821 of 861 SplashRabbids) don't. D3D culls clockwise triangles; with Metal's default clockwise front face the engine culls "front" faces (checked on the taxi glass, `Gl_VhTaxiGlass`, whose far-side window must not show through the windscreen).

### BasicRabbids class data (version 17-19 shipped)

`u32 version, u32 flags (+0x50)`, then 5 texture slots of 28 bytes: `{u32 texture key, 4 × u32, u32, u32}`, then `u32 transparency (+0x58)`, then the version-gated fields (read by `readBasicRabbids`, `K3D/Material.cpp`).

Each slot is `{u32 texture key, f32 colour[4], f32 intensity (v ≥ 6), u32 enabled}`; a slot is used only when both its key and its flag are non-zero.

After the transparency, versions 17-19 (all shipped) continue with, in order: `u32 RGBAO mode (+0x5C)`, 4 × f32 at `+0xF0`, a 20-byte block (`0x515A90`: vec4 + u32, at `+0x100`), 4 × f32 at `+0x104`, and from version 19 `f32 alpha threshold (+0x60)`. Defaults (constructor `0x4FFBB0`): `+0xF0` (1, 4, 0.5, 0), `+0x104` (1, 1, 1, 1), threshold 0.5. Every shipped BasicRabbids material ends exactly there, so multi-layer materials can be followed to their next layer (96 have 2 or 3 layers).

The shader-key builder (`0x4FFDC0`) turns these into defines and `PS_MatConst`:

- `f4_Diffuse1Multiplier` = slot 0's colour × its intensity.
- `f4_RimParams` = (`+0xF4` rim power, `+0xF0` rim mul, `+0xF8` normal tweening, `+0xFC` × 0.25 cubemap specular intensity).
- `f4_AlphaThreshold` = (`+0x60`, 0, 0, 0).
- Slot 3 (sampler 8, RGBAO) by mode `+0x5C`: 1 `USE_AO`, 2 `USE_SELFILLUM`, 3 both.
- Flags `+0x50`:

| Bit | Define |
|---|---|
| `0x1` | `USE_INSTANCECOLOR` |
| `0x4`, `0x8` | allow `USE_SMOG` / `USE_FOG` (forward pass; the vertex shader never gets `USE_FOG`) |
| `0x8000` | `USE_INSTANCECOLOR2` (instead of the above) |
| `0x40` | `USE_ALPHATEST`, plus `DXT1_ALPHATEST` for DXT1 diffuse maps (the pixel shader kills the texels under the threshold, then multiplies the colour by 1 / the multiplied alpha: `basic.fx` `PS_ComputeAlbedo`, "fix black border due to blend with black transparent"; 48 of the 172 cached G-buffer pixel shaders and 6 of the forward ones; the engine's `GM_ps_Main_AlphaTestDxt1` and the forward flags since 2026-11-30, shader-rewrite.md 7.3 D1 and D2) |
| `0x80`, `0x100` | `DO_DIFFUSE_LIGHTING`, `DO_SPECULAR_LIGHTING` (forward pass) |
| `0x800` | `USE_UV2DETAILS`: the RGBAO map uses the second UV set. A skinned draw has none: `CommonReg.fxh` sets `VERTEX_HAS_UV2 0` under `USE_GEOM0/1`, and `basic.fx`'s `GM_vs_Main` / `FW_vs_Main` then write `f4_TexCoords01 = f2_TexCoord0.xyxy`, so the second UV is the first (the survivors' and Sondra's heads, whose skinned vertex format `0x487B` has no second UV) |
| `0x1000` | `USE_RIM` |
| `0x2000` | `USE_RIM_VERTEX_NORMAL` |
| `0x400` | allow `BOX_ENV0/1` (forward pass); without it they are masked out. The loader sets it below version `0x12` (and clears `0x2` below `0xF`), so every version 17 material has it |

The normal map in slot 1 sets `USE_BUMP_TEXTURE`, plus `USE_NORMALMAP_BC5` for BC5 maps. Slot 2 sets `USE_UV1_PARAMS`.

**Forward pass** (transparency `+0x58` = 1..4, `tech_Forward`, `FW_vs_Main` / `FW_ps_Main`; the engine's of the same names in `rabbids/basic.hlsl`). The transparency picks the blend state like a SplashRabbids blend mode: 1..4 → `0x25..0x28` (table below). With `DO_DIFFUSE_LIGHTING` or `DO_SPECULAR_LIGHTING` the draw is lit:
- the vertex shader sums up to 3 omni and 6 spot lights (`ComputeAccumulateLighting`, half-Lambert, the same as SplashRabbids) into a colour and a weighted direction, and computes the box environment attenuation (× `MAX_RGB10A2_RANGE`) when `BOX_ENV0/1` are on;
- the pixel shader uses the normal map (`GetWorldSpaceNormal` on the interpolated tangent frame; the PC's G-buffer bug doesn't apply here), and computes `colour = albedo × (precomputed lighting + N·L × vertex light) + cube(R, _ENC.b × 4) × env attenuation × _ENC.r × f4_RimParams.w + _ENC.r × pow(saturate(L·R), _ENC.g × 100) × vertex light`, plus the rim with `USE_RIM`, then fog and `PackColor`.

Without either define the draw gets only `albedo × (self-illumination × 4 + AO × ambient)`: no lightmap, SH or lights. In the Safe House, Palace and Brick Lane every forward BasicRabbids is lit (puddles, glass, bottles, floor litter). The forward binormal is `normalize(cross(T, N) × w)`, the opposite of the G-buffer's `cross(N, T) × w` (known-bugs.md #13).

Slot meaning = the shader's sampler registers (`rabbids/basic.fx`): **0 `samp_DiffuseMap`**, 1 `samp_NormalMap`, 2 `samp_UV1ParamsMap` (the `_ENC` textures: r specular intensity, g specular power / 100, b cubemap blur, a vertex colour blend). Slot 3 holds `_RGBAO` / `_AO` / `_SI` maps (sampler 8, `samp_RGBAO`); slot 4 is rarely used.

Checked: for every BasicRabbids and SplashRabbids material in the game, each non-empty slot key sits at an offset its reference table lists (7,322 of 7,322). Empty slots hold 0.

### SplashRabbids class data (version 18 shipped)

`K3D_material_SplashRabbids` (vtable `0xC6E548`) is the general VFX material, `rabbids/SfxMat.fx`: water (rivers, swamps, drains), rain sheets, fog cards, light glows and beams, spider webs, signs, and the particles' sprites ([vfx.md](vfx.md)). There is no water shader in the shipped game: `material/ocean.fx` and `material/reflection.fx` have no material class and nothing in the PC shader cache.

Load `0x5028F0`, defaults `0x5014B0`, compile `0x5017C0` (instances, defines, constants), shader key `0x503250`, per-frame update `0x503580`. Read order (version gates as in the loader; every shipped layer is version 18):

| # | Field (member) | Read when | Use |
|---|---|---|---|
| 1 | u32 version | | |
| 2 | u32 flags (`+0x58`) | | below; `v < 0x11`: `\|= 0xC` |
| 3 | 5 slots `{u32 texture, f32 colour[4], u32 enabled}` (`+0x68 + 0x1C i`) | 2 slots if `v < 7`, 3 if `v < 13` | 0 diffuse, 1 normal map, 2 `_ENC`, 3 refraction layer 1, 4 refraction layer 2 |
| 4 | 4 × `{u32 .crv key, f32 value}` (`+0xF4`..`+0x110`) | `v != 0` | threshold, opacity, U speed, V speed; the curve (`0xB619F0`) replaces the value |
| 5 | u32 blend mode (`+0x60`) | | 0 G-buffer; 1..4 forward |
| 6 | u32 sprite lighting (`+0x64`) | `v > 0x11` | 1 `SPRITE_LIGHTING_HALF_NORMAL`, 2 `…_NO_NORMAL` (plus half normal in the pixel shader) |
| 7 | f32 clock period (`+0x54`), 4 skipped bytes | `v > 1` | clock wrap with flag `0x20`, sheet period |
| 8 | f32 depth transparency factor (`+0x128`) | `v > 2` | soft edges |
| 9 | f32 specular intensity (`+0x114`), power (`+0x118`), self-illumination (`+0x124`) | `v > 3` | |
| 10 | f32 sheet speed (`+0x134`), columns (`+0x138`), [`v > 10`] lines (`+0x13C`) | `v > 4` | |
| 11 | UV mapper 0 (`+0x160`) | `v > 5` | the diffuse, normal and `_ENC` UVs |
| 12 | (fix-up) | `v < 8`, blend ≠ 0, no flag `0x80` | self-illumination = 1 |
| 13 | f32 cube intensity (`+0x11C`), cube blur (`+0x120`) | `v > 8` | |
| 14 | vec3 noise intensity (`+0x1C4`), scale (`+0x1D0`), speed (`+0x1DC`) | `v > 9` | vertex waves |
| 15 | f32 refraction intensity (`+0x2A0`), UV mapper 1 (`+0x1F0`), UV mapper 2 (`+0x248`), [`v > 13`] u32 only-refract (`+0x2A4`), [`v > 14`] u32 refraction mask (`+0x2A8`) | `v > 12` | |
| 16 | u32 UV2 details (`+0x1BC`) | `v > 11` | `USE_UV2DETAILS`: the second UV set |
| 17 | f32 near-fade distance (`+0x12C`), angular fade (`+0x130`) | `v > 15` | |
| 18 | (fix-up) | blend 0 | flags `&= ~(0x4 \| 0x8 \| 0x200)` |

Defaults: clock period 1, flags `0xC`, blend 1, slot colours 1 and slot 4's alpha 0.5, threshold 0.5, opacity 1, specular 0 / power 1, cube intensity 1 and blur 0.5, self-illumination 0, depth factor 1, sheet speed 1, 16 columns, 1 line, fades 1, noise scale 1, refraction intensity 1.

Every shipped material reads to its last layer and ends exactly, bar the one whose second layer the exe has no class for: 3,944 of 3,945 (`zd_dump --check-materials`; it was 3,854 until the five classes of [Material layer classes](#material-layer-classes-ot-0144) were decoded), with 1,001 SplashRabbids layers. Parsers: `readSplashRabbids` in `engine/src/LyN/K3D/Material.cpp` and `_slots_splash_rabbids` in [material.py](../../tools/zombi/material.py).

**Flags (`+0x58`).**

| Bit | Meaning |
|---|---|
| `0x4` / `0x8` | allow `USE_SMOG` / `USE_FOG` (forward). BasicRabbids' key builder (`0x4FFDC0`) uses the same two bits |
| `0x10` | the material clock runs |
| `0x20` | the clock wraps at the period instead of 256 s |
| `0x40` | `USE_ALPHATEST` against the threshold |
| `0x80` / `0x100` | `DO_DIFFUSE_LIGHTING` / `DO_SPECULAR_LIGHTING` (forward) |
| `0x200` | `USE_DEPTH_TRANSPARENCY` |
| `0x400` / `0x800` | `USE_ANIMATED_TEXTURE` / `USE_ANIMATED_BLEND`; `USE_ANIMATED_LINES` when lines ≠ 1 |
| `0x1000` | `USE_PARTICLE_TIME`: the four curves are evaluated per vertex from the particle's age |
| `0x2000` | allow `BOX_ENV0/1` (cube map reflections) |
| `0x4000` | noise weighted by vertex red, and vertex RGB → 0.5 |
| `0x8000` | noise only pushes outwards (`f4_NoiseIntensity.w` = 0 instead of −100000) |
| `0x40000` / `0x80000` | `USE_NEAR_FADE` / `USE_ANGULAR_FADE` |
| `0x100000` | `USE_LIGHTING_TO_ALPHA` |
| `0x200000` | `USE_INSTANCECOLOR` |
| `0x400000` | `DONT_USE_VERTEX_COLOR_RGB` |

**Textures.** The diffuse is used only when its slot is enabled (else the default white). The normal map needs its slot enabled and either lighting (`0x180`) or blend 0; a BC5 map (format byte 32) adds `USE_NORMALMAP_BC5`. `_ENC` (`USE_ENCODED`): r specular intensity, g power, b cube blur. The refraction layer 2's enable flag is ignored: `USE_REFRACTION2` is on whenever the slot has a key (`0x5017C0` tests `+0xD8` only).

**Blend modes and techniques.** Techniques: `tech_GBuffer`, `tech_Forward`, `tech_ZOnly`, `tech_BackBufferCopy`, `tech_OnlyRefract`.

| Blend | Technique | Blend state (`0x4ABA00`) | Colour | Alpha | Layers |
|---|---|---|---|---|---|
| 0 | `tech_GBuffer` | none | | | 62 |
| 1 | `tech_Forward` | `0x25` | SrcAlpha / InvSrcAlpha | Zero / InvSrcAlpha | 589 |
| 2 | `tech_Forward` | `0x26` | One / InvSrcAlpha | Zero / InvSrcAlpha | 2 |
| 3 | `tech_Forward` | `0x27` | SrcAlpha / One | Zero / InvSrcAlpha | 342 |
| 4 | `tech_Forward` | `0x28` | One / One | Zero / InvSrcAlpha | 3 |

Forward draws always have `USE_ALPHABLEND`; fog, smog and the box environment lights are masked by flags `0x8`, `0x4` and `0x2000`, and `USE_SH` stays only when lit. Blend 0 draws with alpha test or noise also get `tech_ZOnly` and shadow-map instances. The blend states carry a 3-bit fog mode (bits 26–28, the 5th argument of `0x5AAFE0`): `0x5AFA10` picks the forward fog colour by it per draw (table `0xD9B5E8`: 0 the settings' fog colour, 1 black, 2 white, 3 grey), and the additive states `0x27` / `0x28` have mode 1, so additive draws fade to black with the fog. A refracting draw uses blend state 0 (mode 0) even in blend mode 3, so it fades to the fog colour. `USE_SH` also needs the draw's object to be dynamic (lighting.md, SH probe cloud): static water, rain sheets and glows without a lightmap get the ambient term alone.

**Refraction** (`+0x1C0`): blend 1 or 3, intensity > 0, slot 3 set and enabled (87 layers). The main draw then uses blend state 0 (it composites itself) with `tech_OnlyRefract` when `+0x2A4` is set, else `tech_Forward` with `USE_REFRACTION1` (+ `2`, + `USE_REFRACTIONADDALPHA` for blend 3, + `USE_REFRACTIONMASK` with `+0x2A8`). An extra instance comes first, `tech_BackBufferCopy`: it copies the scene under the object into `RenderTargetID_CopyBackBuffer` (render-target set 1: the scene set with RT0 replaced), depth-tested LESSEQUAL **with depth writes**. `0x4809E0` allocates the copy target and clears it to 0 once per frame when any collected object has render flag `0x4000000`, and releases it after the transparency list. The main draw reads the copy at the pixel, shifted by the refraction layers (`r.xy · 2 − 1`, × `r.a`, × intensity), and keeps the shifted value only where the copy's alpha is 1, i.e. inside what the object itself copied, so foreground objects never bleed in. Opaque refraction (`tech_OnlyRefract`) writes the shifted copy with alpha 1.

**Constants.** VS `VS_MatConst` (c17, 7 registers or 19 with `USE_PARTICLE_TIME`):

| Reg | Name | Value |
|---|---|---|
| c17 | `f4_Curves` | threshold, opacity, U and V translation at the material clock (all 0 with particle time) |
| c18 | `f4_Anim` | columns × lines, 1 / columns, period (`+0x54` with flag `0x20`, else 256), speed |
| c19 | `f4_NoiseSpeed` | noise speed |
| c20 | `f4_NoiseIntensity` | noise intensity, w = 0 with flag `0x8000`, else −100000 |
| c21 | `f4_NoiseScale` | noise scale / 2π, w = 1 with flag `0x4000` |
| c22 | `f4_AnimLines` | lines, 1 / lines, 1 / (columns × lines) |
| c23 | `f4_Fades` | 1 / near fade, −max(angular fade, 1) (the shader takes `abs()`) |
| c24–c35 | curve tables | particle time: each curve's first five samples as four linear segments (`0x502560`; x is the sample's own 0..1 position, y scaled to the range) |
| c47 + 2n | `mat_UV1..3` | the UV mappers' matrices (`0x5A4AC0`) |

PS `PS_MatConst` (c5): `f4_Params[0]` = (specular intensity × 4 when blend ≠ 0, power × 0.01 when blend = 0, cube blur, cube intensity × 0.25); `f4_Params[1]` = (1 / columns, −1, self-illumination, depth factor); `f4_Color` = slot 0's colour; `f4_refractParam` = (slot 4's alpha: the layer-2 blend, refraction intensity).

**Clocks.** Three, all from TIME's dt (`0x469930`, clamped to 1/6 s):
- the global time (`Trans_VS_Global.f4_Ambient.w`): sheets without particle time (`speed · posmod(T, period)`) and the noise;
- the material clock (`+0x50`, `0x503580`, once per frame): advances with flag `0x10` unless the layer is inactive, and wraps at 256 s (or the period). `f4_Curves` = (curve or value) for threshold and opacity, (curve, or speed × clock) for U and V. The scroll therefore jumps by speed × 256 every 256 s (known-bugs.md);
- the UV clock (`DAT_00D9B4F0`, `0x5A58B0`, reset on level load): every UV modifier.

**Shader** (`rabbids/SfxMat.fx`, checked against the PC blobs). Vertex: geometric noise in object space (`ComputeCos4`); vertex colour × 2, alpha × opacity, × instance colour; UVs: `mat_UV1 · uv` with `USE_UV_TRANSFORM`, + the curve scroll, then the sheet (`u = (u + floor(t · cols · lines)) / cols`, and with lines `v = 1 − (1 − v + floor(t · lines)) / lines`, so line 0 is at the bottom); refraction UVs from the untransformed UVs; near fade `saturate(clip.w / near)`; angular fade `saturate(|V · N| · max(ang, 1))`; per-vertex half-Lambert omni and spot lights (up to 3 + 6) summed with a weighted direction; box environment attenuation per env light. Pixel: diffuse × vertex colour (second sheet frame blended in), alpha test, × `f4_Color`; lit: precomputed lighting (SH, or the lightmap sampled **at the diffuse UVs**, known-bugs.md) + self-illumination, ×4, plus N·L × vertex light, and specular `pow(saturate(L · R), power) · vertex light + cube(R, blur · 4) · att · cube intensity`, × specular intensity; unlit: × self-illumination; fog on clip w; soft edges `saturate((GBufferZ − clip.z) · factor)` against the G-buffer's linear depth (10000 where there's no geometry, from the FillHole pass), applied after the fog; `PackColor`; refraction. There is no Fresnel term. The forward pixel shader of the swamp and river surfaces' define set (cache keys `0x…01407C86`, e.g. `0x0007004001407C86`: both box environment lights and fog) matches this instruction for instruction, the vertex shader (`0x0006184021007C86`) too.

**UV mappers and modifiers.** Mapper (`0x4ED1E0`): `u32 version`; if > 5: `u8 type` (1 = planar gizmo: `USE_PLANAR*`), `u8 axis`, `u8`, `u8 count`, then per modifier a class name (u32 length + string; `char[0x40]` below version 7) and its data. `K3D_UVModifier_TileAnimationFixedDT` is skipped as 0x14 bytes. Each modifier's data starts with an 8-byte base (`0x549B70`) and a u32 version:

| Class | Load | Data after the version | Draw-time matrix (`0x5A4BC0`, T = UV clock) |
|---|---|---|---|
| Translation | `0x54A2D0` | f32 speed u, v; u32 flags (1 animate u, 2 animate v) | offset `((T − 1) · animated + 1) · speed` |
| Scale | `0x549D00` | f32 scale u, v; [v > 1] centre; [v > 2] u32 flags (1 animate) | `((T − 1) · flag + 1) · scale` about the centre |
| Rotation | `0x549BF0` | f32 speed; [v > 1] centre; u32 flags (1 animate) | angle `((T − 1) · flag + 1) · speed` in **radians** about the centre (the CPU `Apply` `0x548E00` uses degrees) |
| TileAnimation | `0x54A1F0` | u16 columns, u16 rows, f32 rate (inverted in version 1) | frame `N · frac(int(rate · T) / N)` (+N when the rate is negative); scale (1 / columns, 1 / rows), offset (frac(frame / columns), 1 − row / rows) |
| Sinus | `0x54A0D0` | f32 amplitude u, frequency u, amplitude v, frequency v | offset `sin(freq · T) · amplitude` |
| SinusRotation | `0x549E50` | f32 amplitude, frequency, centre u, v | angle `sin(freq · T) · amplitude` about the centre |
| SinusScale | `0x549F60` | 6 × f32 (not shipped) | not decoded |

Modifiers apply in list order, each to the result of the ones before (row vectors, `M = M · N`); the 2×3 result goes to `mat_UVn` as two rows. `USE_UV_TRANSFORM` is on when any of the draw's mappers has a modifier or is planar (`0x5A5190`). Shipped: Scale 326, Translation 265, Rotation 65, TileAnimation 15, Sinus 10, SinusRotation 2. `uvMatrix` in `engine/src/LyN/K3D/Material.cpp` builds the matrix.

**Planar mappers** (type 1; 23 shipped mappers in 20 SplashRabbids .mta files: `VFX_DarkWater2_Water_Foam`, `VFX_SEW_Liquids_Foam`, `VFX_Rain_Environment_SplashMesh_Horiz`, the blood, brain and flesh shapes' refraction mappers, TV halos, the DRC screens) take their UVs from the vertex position instead of the mesh UVs:
- `0x4ED360` turns the mapper's second byte into the draw's UV block `+0x1A`:
  - its low nibble picks a gizmo type, which `0x5A51E0` turns into a matrix G that the position goes through (row vectors) before the plane picks two of its coordinates: 0 → type 4, the identity (the constant at `0xD0E180`), so the UVs follow the object's axes; 1 → type 3, the draw's **world matrix**, so they follow the world's; 2 → type 2, the world matrix times a matrix of the draw's pass (`+0x60`), with the plane scaled by the pass's `+0x14` (`0x5A5340`); 3 → type 1, a matrix held in the UV block itself (at the offset in `+0x1C`). Only 0 and 1 are shipped in SplashRabbids; the one other planar mapper found, `refract.mta`'s (a Refraction layer, plane x, y), has gizmo 2;
  - its high nibble picks the plane (`0x5A5340`): `0x10` (x, z), `0x20` (x, y), `0x30` a diagonal (s = 0.707·(x − y), t = 0.577·(x − y + z)), anything else (y, z).
- Where the matrix comes from: the draw loop (`0x5A6200` → `0x5A6EA0` → `0x5A7E40`; also `0x5A8A00`, the shadow-map pass, and `0x5A8DA0`, through `0x5AFAF0`) passes `0x5A49D0` the render instance and its pass. G for type 3 is the render instance's first 12 floats, the 3×4 world matrix `0x5A76F0` builds the draw's world-view-projection from (rows: world x, y, z of the position, translation in the fourth column), transposed with the translation as its fourth row, so `(x, y, z, 1)·G` is the world position. Type 2 combines it with the pass's `+0x60` matrix (`0xB6AD40`, not traced further).
- `0x5A4BC0` multiplies G, the plane's projection and the modifiers (`0xB6B1C0`, which writes the product's columns) and uploads the rows. The shader dots them with `(x, y, z, 1)`, the object-space position after the vertex noise (`ComputeSourceUV`; cache variant `0x0000184820004082` @`0x11FA6A`: `dp4 r0.x, pos, c47`; the rain splash's `0x0000184820085E80` @`0xEFEF6`: `dp4 r3.x, r0, c47` on the decompressed position), so the gizmo lives entirely in the constants.
- `USE_PLANAR1` covers mapper 0, `USE_PLANAR2` the refraction mappers 1 and 2 (`0x5A49D0`; mapper 2 has no define and follows mapper 1's).
- `0x5A4BC0` also writes G's first column (w 1) into the UV block, and `0x5A49D0` uploads it as `f4_Tangent` (c46). `ComputeSourceUV1AndTangent` copies it into the tangent when there's a normal map, but `VS_ComputeTexCoords` gets `BO_vs_Input` by value, so the tangent the lighting uses is the vertex's own. No shipped planar mapper 0 has a normal map, and the PC cache has no `USE_PLANAR1` variant with `USE_BUMP_TEXTURE`, so this can't be checked in compiled code.

Shipped: 16 mappers have gizmo 0 (both water foams, the TV halos, `VFX_DRC_Screen_Pickable`, the blood, brain and flesh refraction mappers, `GPE_C4`), 7 gizmo 1: the four layers of `VFX_Rain_Environment_SplashMesh_Horiz` (plane x, y), `VFX_DRC_Screen` (the GamePad's screen in the player's kit, `Wor_F6000AAC`), `VFX_Nurse_Generic_Shaders_Death` and `VFX_Nurse_Generic_Shaders_DistortWave_CINE` (plane y, z; character shaders). BasicRabbids has none: its loader (`0x500400`) reads no mapper and `rabbids/basic.fx` never calls `ComputeSourceUV`. Other classes' loaders read mappers (CrackDirt's `0x4F0530`, three in `0x49B100`, Refraction's two, and others); of those only Refraction's are surveyed: one planar, `refract.mta`'s with gizmo 2.

The engine projects both shipped gizmos (`UvMapper::planarProjected`; the world gizmo per draw in `planarWorldGizmo`). Drawn from its mesh UVs, `VFX_DarkWater2_Water_Foam` (the foam along the wall bases of the Front Underground's water) was stretched into streaks. The rain splash layers (the ground part of the `VFX_Rain_InsideView_Door2` meshes of the Front Gates) were drawn with sprite-sheet cells about 1.5 × 0.4 m; in world space their scales of 6 and 7.5 make each 78 × 64-pixel cell of `VFX_Liquid_Splash_14_DA` 17 or 13 cm square, a fine field of splashes. The DRC screen and nurse shaders use the same projection path on their drawn player and character objects.

**The engine** draws SplashRabbids with `engine/shaders/rabbids/SfxMat.hlsl`: blend 0 in the G-buffer after the alpha-tested draws, the rest in the forward pass (see [engine.md](../engine.md)). Differences from the original are listed there: the forward-light choice, smog; the transparent list's order is [render_order.md](render_order.md).

### CrackDirt class data (version 10 shipped, all 219)

Loader `0x4F0530`; the draw setup `0x4EFF50` turns the fields into `crackDirt.fx` defines and constants. Read order (members in parentheses), for version ≥ 7:

| Field | Use |
|---|---|
| u32 version, u32 flags (`+0x74`) | flags ≠ 0: `USE_UV2DETAILS` |
| diffuse slot: u32 key (`+0xF0`), u32 enable (`+0xF4`), f32 colour **w, z, y, x** (`+0x104`..`+0xF8`), f32 intensity (`+0x108`) | sampler 3; `USE_DIFFUSE`, plus `DXT1_DIFFUSE` for DXT1; `f4_Diffuse` = colour × intensity |
| mask slot: u32 key (`+0x10C`), u32 enable (`+0x110`) | sampler 5, `USE_MASK` (no shipped material has the texture) |
| specular slot: u32 key (`+0x128`), u32 enable (`+0x12C`), 4 × f32 colour, u32 (`+0x140`) | sampler 4 (an `_ENC` map), `USE_SPECULAR` |
| 4 × f32 (`+0x16C`..`+0x160`) | |
| bump slot: u32 key (`+0x144`), u32 enable (`+0x148`) | sampler 0 (an `_NM` map), `USE_BUMP`, plus `USE_NORMALMAP_BC5` for BC5 |
| version > 7: 5 × f32 (`+0x158`, `+0x154`, `+0x14C`, `+0x150`, `+0x15C`) | |
| f32 alpha (`+0x184`) | `f4_Alpha.w` |
| 2 × u32 (`+0x190`, `+0x194`) | |
| u32 blend mode (`+0x198`) | 0 alpha blend, 5 additive, 0xB multiply (+ `UNBIAS_ALBEDO`) |
| f32 fade near, far (`+0x170`, `+0x174`) | `f4_FadeNearFar_Env` = (−1 / (far² − near²), far² / (far² − near²)), on clip w; near is clamped to far − 0.001 |
| UV modifiers (`0x4ED1E0`): u32 version; if > 5: 3 × u8, u8 count, then per modifier a class name (u32 length + string) and its data | `K3D_UVModifier_Scale` (Load `0x549D00`): 8-byte base, u32 version, f32 scale u, v, [v > 1] 2 × f32, [v > 2] u32 |
| version > 8: 3 × f32 (`+0x178`..`+0x180`) | |
| version > 9: f32 hardness centre (`+0x188`), half-width (`+0x18C`), noise UV scale (`+0x11C`), noise slot (u32 key `+0x114`, u32 enable `+0x118`), f32 noise strength (`+0x120`), offset (`+0x124`) | `f4_Specular` = (−1, c − w, c + w, noise scale); `f4_Alpha.xy` = (offset, strength); sampler 6, `USE_NOISE` (no shipped texture) |

Every shipped CrackDirt material reads exactly to its end (3 have a Scale modifier), so later layers can be read too. A slot is on when its key and enable flag are both set.

`crackDirt.fx` (`tech_CrackDirt_GM`) is a **G-buffer decal**, drawn after the opaque geometry. Blend = `f4_Alpha.w` × vertex alpha × 255/128 × saturate(fade) × diffuse alpha, then `smoothstep(f4_Specular.y, f4_Specular.z, blend)`. It blends three things: the albedo (diffuse × `f4_Diffuse` × vertex colour × 255/128), the light params (blend × specular map) and the normal. It leaves the precomputed lighting alone, so a decal is lit like the surface under it, and it draws nothing where there's no surface.

Vertex alpha is the artists' paint mask: large dirt and debris planes are painted in with it. For example, `LT_Floor01Etage01_dirt02` (a 19 × 23 m `debris_base_DA` plane) has vertex alpha 0–0.36 and belongs on the floor of the room outside the Safe House, in `MSafeHouse_Topo_LA`.

Blend states (`0x4EF9A0`): SrcAlpha/InvSrcAlpha, SrcAlpha/One (mode 5), Zero/SrcColor (mode 0xB). Only the targets the decal has textures for are written, RGB only.

**The write mask against the G-buffer's targets** [V exe and the PC cache, 2026-11-29, M015]. The mask is 16 bits, a nibble per render target as Direct3D 9's `COLORWRITEENABLE`, `1`, `2`, `3` (`0x5A1510`, `0x5A1820`: bits 0 to 3 RT0, 4 to 7 RT1, 8 to 11 RT2, 12 to 15 RT3); `0x4EF9A0` builds 96 states (3 blend modes x 32 variant bits) and the draw setup `0x4EFF50` picks the variant from three bits only (bit 0 a diffuse, bit 1 a specular map, bit 2 a bump map; bits 3 and 4 are never set): a bump map enables RGB of RT0 (`0x7`), a specular map RT1 (`0x70`), RT2 is always on (`0x700`) and a diffuse adds RT3 (`0x7000`). The four targets are named by the G-buffer pass `0x47FAF0` (its debug marks): RT0 "normal/position" (`oC0`: the world normal, the view depth in `.w`), RT1 "light properties", RT2 "albedo + fresnel" and RT3 "precomp lighting" (`basic.fx` writes them so: `oC0.xyz` the normal and `oC0.w` the depth, `oC1` the specular, `oC2` the albedo / 2 with the shadow and dynamic bits in `.w`, `oC3` the precomputed lighting); the engine's attachments are the same four in the order albedo, normal, precomputed lighting, light parameters (RT2, RT0, RT3, RT1). The 24 pixel shaders of `crackDirt.fx` in the cache (file 18) write `oC0` (the vertex normal, or the bump map's, `.w` the blend), `oC1` (the blend times the specular map, 0 without) and, only in the variants that sample the diffuse, `oC2` (the albedo), and never `oC3`. So where the shader writes, the mask matches what the engine does (the normal with a bump map, the light parameters with a specular map, the albedo with a diffuse, the precomputed lighting never, RGB only, so the depth in the normal's `.w` and the shadow bits in the albedo's `.w` stay); the two targets the mask enables that the shader leaves unwritten (RT2 for the nine materials with no diffuse, RT3 for every one with a diffuse) are Direct3D 9's undefined outputs, which the engine does not write: [known-bugs.md](../known-bugs.md) #268, retail check 3.22. Shipped combinations of the 219 materials (diffuse, specular, bump, blend): none 5, bump only 4, diffuse only 161 (155 alpha blended, one additive, five multiply), diffuse and bump 17, diffuse and specular 13, all three 19.

### Refraction class data (version 4 shipped, all 34)

`K3D_material_Refraction` ("Refractive Material"; vtable `0xC6D670`, 0x138 bytes, factory `0x4F4B50`): Load `0x4F4BC0`, defaults `0x4F47A0`, draw setup `0x4F48D0`, per-frame update `0x4F4FD0`, pass mask `0x4F4FB0`, shader handles `0x4F44B0` (`postprocess/refraction_3DPass.fx`, `tech_Refraction`). It never draws into the scene, only into the refraction post effect's perturbation texture ([postprocess.md](postprocess.md), Refraction). Read order:

| Field | Read when | Default | Use |
|---|---|---|---|
| u32 version | | | |
| u32 distortion map (`+0x100`) | v ≠ 0 | 0 | sampler 0 `samp_Bump` |
| u32 enable (`+0x108`) | v ≠ 0 | 1 | the draw setup clears it when there's no map; the pass mask is `+0x108 << 4 \| 0x80` |
| u32 alpha mask (`+0x110`) | v > 3 | 0 | `USE_DISTO_ALPHA_CHANNEL_MASK` (below) |
| f32 intensity (`+0x114`) | v ≠ 0 | 0.2 | `f4_BumpParams.x` (PS c0); script parameter `0x100001` sets it (`0x4F4650`) |
| 3 × f32 (`+0x118`, `+0x11C`, `+0x120`) | v ≠ 0 | 0.2, 0, 0 | unused |
| UV mapper (`+0x50`, `0x4ED1E0`) | v ≠ 0 | | the distortion map's UVs, `mat_UV1` |
| UV mapper (`+0xA8`), u32 mask (`+0x104`), u32 enable (`+0x10C`) | v > 1 | –, 0, 0 | the mask's UVs `mat_UV2`, sampler 1 `samp_Mask` |
| u32 flags (`+0x124`), f32 columns (`+0x128`), f32 speed (`+0x12C`) | v > 2 | 0, 16, 1 | 1 `USE_ANIMATED_TEXTURE`, 2 (with 1) `USE_ANIMATED_BLEND` |

Every shipped layer reads exactly to its end (all 34 are reached; `Glass.mta`'s BasicOpaque base layer is now decoded). Parser: `readRefraction` in `engine/src/LyN/K3D/Material.cpp`.

**Draw setup** (`0x4F48D0`):
- Sampler 0: the distortion map when it's set and enabled, else the renderer's default texture `Internal/White` (`view+0x5C`, made by `0x4818C0`: 2×2, every byte `0xFF`); `+0x108` becomes "map set and enabled".
- `USE_DISTO_ALPHA_CHANNEL_MASK` when `+0x110` is set, or the mask is enabled, is the same texture and neither mapper has a modifier; and the map is A8R8G8B8 or DXT5 (texture format 0 or `0xB`). No shipped layer has it.
- Sampler 1: the mask when it's set and enabled and the alpha mask is off, else `Internal/White` (mask 1).
- `USE_UV_TRANSFORM` when either mapper has a modifier or is planar (`0x4F4850` → `0x5A5190`). The mappers go to `mat_UV1` and `mat_UV2` (`0x4D4020`, on the UV clock).
- With `+0x124 & 1`: `USE_ANIMATED_TEXTURE` (and `USE_ANIMATED_BLEND` with `& 2`), and `f4_AtlasParams` (VS c16) = (columns, 1 / columns, –, speed × the accumulated time `DAT_00D93A58`), refreshed once a frame by `0x4F4FD0`.
- No blend state: the refraction list's own (state 0, opaque).

**Passes.** The pass mask (`0x4F4FB0`) is `0x10` (the refraction list, `view80+0x1244` in `0x4A93C0`) when the map is enabled, plus `0x80`, which no list in `0x4A93C0` takes. The class excludes pass 2 (vtable +0x2C `0x54A8B0` returns 2, applied by `0x499AA0`), so a Refraction layer never draws into the spot shadow maps, even when the `.mta`'s `+0x18` has bit 2 (`Nursery_Windows_DA/DABIS` and the `VFX_Rain_Environment_*` ones do). A material's other layers draw as usual: the fires' `VFX_Fire_Big/Small` are a SplashRabbids fire plus a Refraction heat haze, `Slim_Wall` a BasicRabbids wall plus a Refraction layer. The Nursery's windows split them over objects: `Nursery_Windows_vitre_*` (the SplashRabbids glass) and `Nursery_Windows_refract_*` (Refraction only), or two parts of one mesh.

**Shader** (`refraction_3DPass.fx`, file 43 of the cache; checked against the PC blobs). The cache holds the vertex shaders with and without `USE_UV_TRANSFORM` (and `USE_RLI1`, `USE_COMPRESSED_POS`) and one pixel shader, with none of the file's defines:
- vertex: position by `VS_Object_param` (c0–c3); UVs `(dot((u, v, 1), c47.xyw), dot(…, c48.xyw), dot(…, c49.xyw), dot(…, c50.xyw))` with `USE_UV_TRANSFORM`, else `uv.xyxy`; the vertex colour's alpha with `USE_RLI1` (raw: 0x80 is 0.5), else 1;
- pixel: `m = mask(uv.zw).a`, dropped under 0.001 (`texkill`), then `(bump(uv.xy).xy, m × vertex alpha, f4_BumpParams.x)`.

The animated variants aren't in the cache; after the shipped HLSL, `u = (u + floor(t × columns)) / columns` with `t = f4_AtlasParams.w`, and with blending `uv.zw` = (the next frame's u, `frac(t × columns)`), which also moves the mask lookup (known-bugs.md #18). Only two shipped layers animate: `SewerWaterTurnLeft` (32 columns at 0.5, with blending) and `refract.mta` (13.3 columns at 0.5, without). `refract.mta`'s distortion mapper is also planar with gizmo 2, which the engine doesn't project (it takes the mesh UVs); the cache has no `refraction_3DPass` variant with `USE_PLANAR1/2`, and `refract.mta` sits on an LD minimap helper (`LD_AI_MiniMap_Manager_Nursery2F.mat`) that the Nursery's Topo level states don't draw.

**Shipped** (34 `.mta`): 17 as the base layer (`Nursery_Windows_DA/DABIS`, `LD_Crystal`, `VFX_*_Distortion`, `VFX_*_Refraction`, `VFX_Rain_Environment_Lavabo`, `VFX_VanExplosion_ShockWave`, `refract`), 17 after other layers (`Glass`, `SewerWater*`, `Slim_Wall`, `VFX_Fire_Big/Small`, `VFX_Explosion_*`, `VFX_WaterWall`, …). Intensities 0.01–0.25, one 1.0 (`SewerWater_v2`, whose Refraction layer is inactive). The distortion maps are `vitre_refract_NM` (DXT1, the Nursery windows), `VFX_Distortion_Noise_01_NM` (BC5) and a few DXT1 noise maps.

### SkyMat class data (version 9 shipped, all 10)

`K3D_material_SkyMat` ("Sky material for Deferred Shading"): Load `0x4D7A00`, params reader `0x4D6EB0` (shared with the render settings' unused "Dynamic Sky" block), defaults `0x4D5F90`, constants `0x4D6740`, shader key `0x4D6C20`, shader `material/skyMat.fx`. Top-level colours are stored reversed (w, z, y, x).

| Read when | Field | Offset | Default |
|---|---|---|---|
| | `u32` class version | | |
| v > 2, [v > 5] `u32` params version `pv` | colour up, colour down, sun colour, halo colour (4 floats each) | `+0x50`, `+0x60`, `+0x80`, `+0x90` | (0.51, 0.56, 1.0), (0.9, 0.9, 0.9), (1, 0.95, 0.44), (1, 0.93, 0.65) |
| | sun power, halo power, sun intensity, halo intensity | `+0xA0..+0xAC` | 200, 3, 1, 0.28 |
| | gradient slope low, high; sun hardness | `+0xB0`, `+0xB4`, `+0xB8` | −0.3, 0.45, 0 |
| | back colour, back power | `+0x70`, `+0xBC` | (1, 1, 1, 1), 1 |
| pv ≥ 7: 4 layers, pv = 6: 2 | per layer: scroll speed u, v; two scales (unused); colour rgba | `+0xC0 + 0x20i` | 0, 0; 1, 1; (1, 1, 1, 1) |
| pv > 7 | `u32` sun and halo enable, `u32` back colour enable | `+0x164`, `+0x160` | 0, 0 |
| v > 5 | 4 × {`u32` texture, `u32` enable} | `+0x190`, `+0x180` | |
| v < 9 | layer 0 colour alpha forced to 0 | | |

The dome is unlit: a gradient `lerp(down, up, 1 − (1 − s²)³)` with `s = saturate(d.z · 1/(hi − lo) − lo/(hi − lo))` on the direction `d` of the object-space position, optionally tinted away from the sun (back colour), with a halo and a sun disc; texture layer 0, when on, replaces it with `tex.rgb × colour.rgb × vertex colour × (1 + tex.a × colour.a)`, and layers 1–3 blend over by their alpha. Vertex colour 0 isn't doubled here. The shipped skies use only the gradient (`Mat_CloudSky`, Gas Station) or layer 0; none enable the sun, halo, back colour or other layers, the scroll never advances (only the unused Dynamic Sky moves it), and the sun direction would come from the view's type-9 light. The sky renderer (`view+0x2F18`, pass bit `0x20000`) draws them after the deferred lights and the fog, before the transparent draws: opaque, depth test less-equal, no depth writes, packed like the scene. Depth stays cleared under the sky, so the bloom depth fog reads 0 there.

Shipped: `Wa_Overcast` (Brick Lane; on RavensFlat and FrontMissions the SkyMat layer is inactive and a SplashRabbids layer with the same texture is drawn), `Mat_CloudSkyFoggy` (Thames, Nursery, Buckingham, where a BasicRabbids layer 0 is inactive), `Mat_SkyNightBrightCloud` (Church), `Mat_CloudSky` (Gas Station), and two level-design test ones. The engine draws whichever layers are active, so those domes draw with their SplashRabbids layer in the forward pass.

An instance made by `MATANIM_CreateInstanceAnim` keeps a copy of these SkyMat fields. Render-list command 6 (`0x7D6C20` → `0x4EAEC0` → `0x4996D0`) calls the layer's `vt+0x74`; SkyMat's `0x4D61F0` sets its five top-level RGB fields for parameters `0x80001`, `0x80008`, `0x80009`, `0x80010`, `0x80012`, with the first three arguments stored in reverse order, and the four layer RGBA colours for `0x80015`–`0x80018` in argument order. The host's render-list message now changes the instance copy, and the Metal sky pass reads those animated colours per draw. The Front Gates init creates `CloudSkyFoggy`'s instance; the thunder rules use `0x80015` on that same instance. [V EXE/data]

### Projector class data (version 1 shipped, both)

`K3D_material_Projector` ("Projector"; vtable `0xC6E250`, 0x450 bytes, factory `0x4FE410`): Load `0x4FE480`, defaults `0x4FDCB0`, the draw setup `0x4FDDB0` (vt+`0x20`), the pass mask `0x4FE890` (vt+`0x28`), the per-frame update `0x4FE8D0` (vt+`0x1C`), AddProjDesc `0x4FD980` (vt+`0x8C`), GetInt `0x4FD740` (vt+`0x78`), the shader handles `0x4FD760` (`material/ProjectorMaterial.fx`, `tech_ProjMat`). Only the zombies' two library materials have one (`VFX_Zombies_Generic_Shaders_BloodLight.mta` `06D10084`, group 14, and `…_BloodHeavy.mta` `06D100B6`, group 15, both inactive); it draws nothing until a material animation instance's copy of it is given a projection (`MATANIM_AddProjDesc`, below; [../gameplay/gore.md](../gameplay/gore.md) 7.2). [V]

| Read when | Field | Offset | Default |
|---|---|---|---|
| | `u32` class version | | |
| | `u32` flags (bit 2 cleared) | `+0x50` | 0 |
| v ≠ 0 | 2 × {`u32` texture key, colour (4 floats), `u32` enable}: the diffuse, the normal map | `+0x54` / `+0x5C` / `+0x58`, `+0x70` / `+0x78` / `+0x74` | 0, (1, 1, 1, 1), 0 |
| | `f32` alpha threshold | `+0x8C` | 0.5 |
| | `u32` blend state | `+0x3E0` | `0x25` |
| | `f32` specular intensity, power | `+0x3E4`, `+0x3E8` | 0, 1 |
| | `f32` self-illumination | `+0x3F4` | 0 |
| | `f32` cube blur, cube intensity | `+0x3F0`, `+0x3EC` | 0.5, 1 |
| | the UV mapper (`0x4ED1E0`) | `+0x3F8` | |

Flags (the draw setup's defines): 1 `USE_DIST_FADE`, 2 `USE_ANGULAR_FADE`, 4 `FORCE_PROJECTION` (drawn without a projection; the loader clears it and nothing sets it), 8 `USE_ALPHATEST`, `0x10` `DO_DIFFUSE_LIGHTING`, `0x20` `DO_SPECULAR_LIGHTING`; without `0x40` the draw's `BOX_ENV0` / `BOX_ENV1` are masked out. Both shipped layers: flags `0x32`, blend state `0x25` (alpha), the diffuse `VFX_Liquid_Foam_1_DA` × (0.30, 0.0196, 0.0039, 1), the normal map `VFX_Distortion_Noise_01_NM` (BC5), specular 0.5 / 100, cube 0.5 / 1 (unused without `BOX_ENV`), no self-illumination, the UVs × 3.5 (`K3D_UVModifier_Scale`).

**Projections** (`+0x90` how many, `+0x94` the oldest; four slots of `0x90` bytes from `+0x98`: the texture `+0x98`, the depth-fade fraction `+0x9C`, the projector's matrix `+0xA0`, its box and bias `+0xE0`, the bone rank `+0x120`, the fade `+0x124`). AddProjDesc(desc, rank, attach) fills the next slot while fewer than four are used, else the oldest (`+0x94` then moves on, modulo 4), and returns the slot: the matrix is the description's as the projector manager makes it (the explicit one, or Z the direction, Y up, the roll, at the origin: `0xB63390`, `0xB63EA0`), the box the orthographic projection (`0xB63A40`) of (−w, −h, near)..(w, h, far) with the description's width, height, near and far (`+0x20`, `+0x24`, `+0x38`, `+0x2C`: the full width as a half-extent, where the manager halves it) times the bias u = 0.5x + 0.5, v = 0.5y + 0.5, w = 2z − 1 (`0x478AA0`); with attach and a render instance (the instance's `+0x10`, set at its creation, `0x4D0B30`) the matrix is taken into the space it follows by that space's inverse (`0x4B0A90`, `0x4B0EE0`): the bone `rank`'s (the skin binding's buffer `+0x58`[rank] times its matrix `+0x00`), or for a negative rank the render instance's matrix (`+0x20`). A projection has no lifetime: it stays until a fifth replaces it or the instance goes. GetInt `0xB0101` answers the count; SetInt and SetFloat are "changed" (`0x4FD970`, `0x4FD950`), GetFloat the base class's. The copy (vt+`0x4C` `0x4FE830` → vt+`0x50` `0x4FDC60`, a memcpy of the source) takes the source's slots: a library layer has none.

**The update** (`0x4FE8D0`, once a frame): without a projection and without `FORCE_PROJECTION`, nothing is drawn (vt+`0x24`); else, after the draw setup when the draw changed (`0x4EDA10`), each slot's world matrix W, its matrix times the bone's buffer matrix and then the binding's matrix (a negative rank: the render instance's), `f4_ProjDirection` = −W's Z axis and `mat_worldToTexture` = the columns 0..2 of inverse(W) (`0x4B0A90`) times the box and bias, uploaded as VS c17..c32 (`0x5B0490`). The draw setup (`0x4FDDB0`): `USE_PROJ2..4` for the slots past the first; the slots' textures on samplers 0..3 with the manager's clamped bilinear sampler (`+0x141C`), Internal/White for a missing one; the diffuse on 4 when it's set and enabled (`USE_DIFFUSE`), else white; the normal map on 5 when it's set and enabled and the layer is lit (`USE_BUMP_TEXTURE`; `USE_NORMALMAP_BC5` for format byte `0x20`), else the default; `USE_UV_TRANSFORM` from the mapper (`0x5A5190`); the blend state (`0x4AB7F0`); PS c5..c10: per slot (−1 / f, 1 / f), f its depth-fade fraction clamped to 0.01..1 (an unused slot's 0, so 0.01), the slots' fades, (threshold, self-illumination, 0, 0), slot 0's colour, (specular intensity, power, cube blur, cube intensity).

**Passes.** The pass mask (`0x4FE890`) is `0x808088` with a projection (or `FORCE_PROJECTION`), `0x20808088` when lit (flags `0x30`), else 0: the transparent list (8), sorted with the other forward draws; the class excludes pass 2 (vt+`0x2C` `0x54A8B0`), so it never casts.

**The shader** (PC cache file 26; every variant skinned, `USE_GEOM1`, lit, with the angular fade, the bump, the diffuse, BC5 and the UV transform: VS `0x012400000206301A` and `…246301A`, `…2C6301A`, `…3C6301A` for two to four projections, PS `0x081A` / `0x50000002E3`, `…6E3`, `…EE3`, `…1EE3`): each projection's texel at (x, y) of its texture coordinates, its alpha × saturate(1.5 × N·`f4_ProjDirection`) (the angular fade) × its fade (with `USE_DIST_FADE` also × saturate(|z| × (−1 / f) + 1 / f), only projector 1's |z| × 1.5); the projections blended in order (the RGB lerped by the later's alpha, a + a′ (1 − a)); × the diffuse × `f4_diffuseColor`; lit: × ((SH + the ambient / 4 + the self-illumination) + N·L × the vertex lights), + pow(saturate(L·R), power) × the vertex lights × the specular intensity; × 0.25 (PackColor), no fog. Two quirks the variants reproduce (known-bugs.md #76, #77): the precomputed lighting is the non-blended path's (SH on `mViewI` × the world normal, no × 4), and the tangent is the stream's raw `UBYTE4N`.

### Material layer classes (OT-0144)

Before 2026-11-13 the parser stopped at the first layer of a class it did not read, because class data has no length: 91 of the 3,945 materials, whose base layer was drawn as a white opaque stand-in and whose later layers were lost. `zd_dump --check-materials` names the classes; each is traced in the exe and read in full now, and the census is the check `tools/check_material_classes.py` (regress `material_classes`): **3,944 materials read to their last layer and end exactly**, the 3,945th (`PLoPuddle.mta`) has a layer the exe cannot make.

| Class | Layers | Materials | As base layer | After another | Followed by another | Loader (vt+0x64) | Vtable |
|---|---:|---:|---:|---:|---:|---|---|
| PostProcessMask | 68 | 68 | 3 | 65 | 1 | `0x4F3F70` | `0xC6D578` |
| SimpleSprite | 17 | 17 | 17 | 0 | 0 | `0x4D7FA0` | `0xC6C5F0` |
| LDRBloom | 4 | 4 | 1 | 3 | 1 | `0x4F15C0` | `0xC6D250` |
| PixelLitTransparency | 2 | 2 | 0 | 2 | 2 | `0x4F2D30` | `0xC6D368` |
| CastShadowOnly | 1 | 1 | 1 | 0 | 0 | `0x4FB050` | `0xC6DEA8` |

The 91 are the 90 materials that hold one of these classes (the table's 92 less `Glass.mta` and `LD_Crystal.mta`, which hold two) and `PLoPuddle.mta` (the layer below). `zd_dump --check-materials` prints the table; it finds each class by the layer's name field.

**The layer the exe cannot make.** `PLoPuddle.mta`'s second layer is named `SpecularEnvLight`. No such class is registered (the string is not in the exe), so the factory (`0xD9428C` vt+0x14) returns null for it and `zd_MTA_Load` (`0x54CAF0`) sets the layer count to the layer's index and returns: the material has its first layer (a CrackDirt) only. `k3d::Material::unregisteredClass` carries the name; the layer is not kept.

**PostProcessMask** ("Post Process Mask", `postprocess/LDRBloom_3DPass.fx` `tech_RenderMask`; the fx's second technique). Load `0x4F3F70`, defaults `0x4F3BC0`, draw setup `0x4F3C20`: `u32 version`, the mask texture (`+0xD8`), for version 2 four words that give the channel modes, else two (`+0x178`, `+0x174`), from version 4 a third (`+0x17C`), and the UV mapper (`+0xDC`, `0x4ED1E0`). All 68 shipped layers are version 4; 65 follow another layer, so the class had hidden `PLoPlateSewer_D.mta`'s third layer (the Safe House manhole plate's pickable glow, a SplashRabbids of group 51, blend 3). The shipped modes (x = `+0x178`, y = `+0x174`, z = `+0x17C`; `zd_dump --check-materials` lists them): 0 0 2 in 65 layers (62 of group 0, 59 of them active at load and 3 inactive; 3 of group 31), 0 0 1 in one (group 0), 0 0 4 in one (group 0), 2 0 2 in one (group 32). The layer's pass mask is `0x80000` (the constructor `0x4F3BC0`; `0x4F4280`, vt+`0x28`, keeps it, as `0x80080`, while the enable `+0x180` is set and clears it otherwise; the constructor sets `+0x180` to 1, the loader doesn't read it, `MATANIM_SetInt` parameter `0x1000001` sets it, `0x4F3B90`: `k3d::MatAnimLayer::setInt`): the view's list `+0x12E4` (`0x4A93C0`, count `+0x12EC`), drawn by pass class `0xC6C274` (`0x4CAF90`) into the post chain's mask texture, never the scene colour, so the scene's layer loop skips it. **The draw** (the mask pass: [postprocess.md](postprocess.md), PostProcessMask): the setup makes the constants `f4_PostProcessMaskParams` (c6) from the modes: x from `+0x178` and y from `+0x174` (1 gives 1.0, 2 gives 0.0, each marking its channel written, else 0.5); z and w from `+0x17C`: **1** with the layer enabled and active gives z = 1.0 (B written); **2** z = 0.0 (B written); **3** w = 1.0 (A written, B not); **4** x = y = 0.5, z = w = 0.0 with its own blend state (`+0x1C4`: DestColor / InvDestColor, over B only, `0x4F3E90`); any other value leaves z and w at 0.5 and writes none. The blend state is `+0x184 + bits x 4`, the 16 states `0x4F3E90` builds (no blending, the colour-write mask = the bits: 1 R, 2 G, 4 B, 8 A, in each of the four targets' nibbles). The shader (`PS_RenderMask`) clips on the mask's alpha (`clip(tex.a - 0.5)`; the texture is `+0xD8` when `+0x1C8`, which the loader never sets, is non-zero, else the default texture, white), writes the constants, and the vertex shader (`VS_RenderMask`) takes the instance position (skinned or not) and the mesh's first UVs, without the UV mapper (its state is set up, `0x4D4020`, and no shader line reads it). `k3d::MaterialLayer::maskDraw` mirrors the setup, `maskViewBits` the refresh (`0x4F42A0` -> `0x4F42C0`: vt+`0x1C`, which also rewrites the view's word `view80+8` from the modes, below), and the host's `PostProcessing.mm` the pass and the texture.

**SimpleSprite** ("Simple Sprite", `material/simpleSprite.fx`). Load `0x4D7FA0`, draw setup `0x4D8870`, pass mask `0x4D8330` (= 8, the transparency list): `u32 version` (7 shipped); nothing more below version 6; then texture 0 (`+0x1C0`, enabled by `+0x1C8`), the colour (the file stores `+0x1DC` first, so alpha first: `Editor_MenuBack.mta`'s 0.5 is its alpha), the intensity (`+0x1E0`), the UV mapper (`+0x168`), the blend state (`+0x1E4`, 1 shipped) and, from version 7, texture 1 (`+0x1C4`, enabled by `+0x1CC`). The draw's constant 0x10 is the colour times the intensity. All 17 are the HUD and font sprites of `FONTS.mat` (`CHAPTER_TITLE`, `DEBUG_01`, `MINIMAP`, `RETICLES`, `SELECT`, `PS3_PAD_BUTTONS`, ...): FONTS.mat is on `Fonts.PC.geo`, `_fonts.vii`, `_fonts.obj` of `_kit_fixe.wor`, hidden at load ([shader-audit.md](shader-audit.md)), and the STR text reads the first layer of each sub-material through `str::materialSources` (the texture is now the decoded slot, where it used to be read at `+0x70` of the file, and the colour the layer's, all 1 but the editor's). No visible scene part binds the class, so the scene's layer loop skips it instead of the old white stand-in (the exe draws it in the transparency list): deviations.md T351.

**LDRBloom** ("LDR Bloom Effect", `postprocess/LDRBloom_3DPass.fx` `tech_RenderBloom3D`). Load `0x4F15C0`, defaults `0x4F1390`, draw setup `0x4F1460`, pass mask `0x4F1830` = `0x100000`, version 2 shipped: `u32 version`, the texture (`+0xD8`), the colour (`+0x174..+0x180`, memory order), from version 1 the intensity (`+0x184`), the UV mapper (`+0xDC`, not used by the shader) and, from version 2, the use flag for the texture (`+0x188`). The draw's colour (`PS_BloomColor`, c7) is the colour times the intensity; the texture is `samp_Bloom` only when the flag is set and it has one, else the white default. Four layers: the Front Swamp and Thames shelters' lamp (`Shelter_BaladeuseAtelier.mta`: base layer, no texture, white; the BasicRabbids layer after it, the lamp's own look, was the one hidden) and three on the Brick Lane church's string lights (`STp_RopeLightAlpha*.mta`, after a SplashRabbids layer; the church at night, `MBrkLnCh_TopoNIGHT`). The layers draw in the bloom pass, not the scene: `0x4BAC30` makes a batch buffer (`po_TempBloomTex`, the view's size, cleared to 0) when the settings' bloom is on and the view's LDR bloom list (`view80+0x12D0`, the objects with render flag `0x100000`) has a visible item (`0x4BC8A0` sets `+0xA8`), draws the list into it over the scene's depth (pass class `0xC6C298`, begin `0x4CB1E0`: the transparency pass's depth states, blend state 5 = One / One), and adds it to the brightpass result before the blurs (tech_Copy of `postprocess_utils.fx`, blend state 5: "Bloom #2 (after brightpass copy)" then "bloom batchs buffer"). Each pixel is `samp_Bloom` times the layer's colour times `VS_Global.f4_bloomMul` (c6), which the pass's begin sets to `v^4` splatted (0 when it isn't above 0, `0x4CB390`), `v` the float at `+0x2D0` of the settings block the view hands the post chain (`0x480D30`; `0x607270` fills it with a `0x760`-byte copy, `0x480D50`, of the output block `mgr + view x 0x10C0` that `0x6A6940` blends; `0x480081` passes it to `0x4B8F70`). **That word is the bloom group's blend factor** (OT-1212): the group's blend (`0x6A40B0` -> `0x487A60`) writes `this + 0xB0 = factor`, `this` the output block + `0x220` (the post settings part), and `0x220 + 0xB0` is `0x2D0`. (The earlier note took it for the old vignette texture's handle: that word is `+0x2D0` of the post settings, `+0x4F0` of the block, written by `0x6A94F0` at `this+0xC`; `0x521DA0` and `0x521DF0` read it relative to the post settings, `DAT_00D95050`.) The factor is `t x lerp(from strength, to strength, t)` (`0x6A6940`; [postprocess.md](postprocess.md), Timed cross-fades): 1 once a world modifier has been showing the group (strength 1, `t` 1), `t` while a timed cross-fade runs, the volumes' coverage while their composite wins. So `v^4` is 1 in the steady state and **the batch adds its whole glow whenever the bloom runs**: the string lights of the Brick Lane church at night (`ldr_bloom_rope`), the Shelter lamp (`shelter_lamp`). The engine mirrors the pass (`AmbientOcclusionBloom.mm`, `postprocess/LDRBloom_3DPass.hlsl`) with the multiplier `ViewSettings::bloomBlend^4` (`settingsAt`, `Group::kBloom`).

**PixelLitTransparency** ("Pixel Lit Transparency", `material/pixelTransparency.fx`). Load `0x4F2D30`, draw setup `0x4F2600`, version 9 shipped (`Glass.mta`, `LD_Crystal.mta`: each after a Refraction and a VertexLitTransparency layer and before their PostProcessMask): below version 7 the loader reads nothing after the version; from 7 it reads six texture groups ({key, words}: `+0x22C` 6 words, `+0x248` 1, `+0x250` 1, `+0x258` 12, `+0x28C` 1, `+0x2A8` 1 flags word whose bits 0 and 1 go to `+0x2AC` and `+0x2B0`), four words (`+0x2A0..+0x294`), twelve (`+0x21C..+0x228`, `+0x2B4..+0x2D0`), three UV mappers, and `+0x208`, `+0x20C`, [v > 7] `+0x210`, `+0x214`, `+0x2D4`, [v > 8] `+0x218`. They are kept as the raw bits the loader reads (`MaterialLayer::PixelLit`). The two materials are on level-design parts (`LD_Material`, `LD_MaterialXYZ`, `LD_Surface`: 63 objects in 25 worlds, 575 meshes) which are hidden at load ([shader-audit.md](shader-audit.md); what can show a hidden visual: [visual.md](visual.md), Who can show the 506), so no visible part reaches the class, and its draw (the transparency list, `0x4F2600`) is not mirrored: deviations.md T351. (The earlier note that the exe's shader key for it was open stays open: nothing draws it.)

**CastShadowOnly** (vtable `0xC6DEA8`, 0x70 bytes). Load `0x4FB050` (the version is read and unused, 0 shipped), defaults `0x4FAEB0`, draw setup `0x4FAEF0`: `u32 version`, the texture (`+0x54`), its enable (`+0x58`), five floats (`+0x5C..+0x6C`, default 1) and the flags (`+0x50`, read last). The one layer is the whole of `VFX_Nurse_Generic_Shaders_Invisible_CINE.mta` (no texture, five 1s, flags 0): the material of three nurse cinematic parts (`ChGen_Nrs_Z_F_Reg_UpBody00_CINE_1`, `LoBody00_CINE_1`, `ChGen_Nak_H_F_Reg_Head00_skA_CINE_1`), which no world lists: `CINE_Nurse.grp` holds them and the `CINENurse_*.tbl` appearance tables name the group. **What it draws, traced (OT-1211).** The draw setup `0x4FAEF0` makes a state block of 6 texture slots, no constants and the key `{0, 0}` (`0x5AFD60` -> `0x5AEF40`: the counts, then `+0x58` the shader file byte and `+0x59` the technique byte, which other classes copy from their file's registration (`DAT_00D94804`, `DAT_00D94808` for LDRBloom): here `+0x58` is `0xFE`, a file the cache doesn't have (the cache's 52 files are 0 to 51; the key keeps 7 bits, 126), so a colour pass would draw it with the cache's miss fallback, `system/default.fx` `tech_DefaultShader` (magenta; `0x5B5100`, `0x5B17E0`); nothing reaches that, as the pass masks below show), and it hands that one block to both draw slots (`+0x30`, `+0x34`: `0x4ED7B0`). The earlier reading took `0x4FB020` for the pass mask: it is the **draw count** (vt+`0x14`: 2 when both slots are set, else 0). The pass masks: the layer's own mask is `0x4FB2E0` (vt+`0x28`): **2 with the flags not 1, 3 with them 1** (bit 1 is the z pre-pass, `core/zPrepass.fx`, which the shipped flags 0 never reach); `0x40A5E0` (vt+`0x2C`) excludes 8; `0x499AA0` makes `~8 & (own | the .mta's +0x18 & 2)` = 2, and the two draws (`0x4FAFA0`, vt+`0x18`) are `mask & ~0x20` and `mask & ~0x48`, both 2. So the layer is in the spot shadow maps' lists (pass 2, `0x5A6580`) and no other pass: never the scene colour, and the two draws put the same depth twice (the engine draws it once). In the shadow pass the technique is the pass's, not the layer's file's: `0x5A8A00` takes `shadowMap.fx` `tech_ShadowMapDB` (`tech_ShadowMap` or `tech_ShadowMapVSM` by the pass's flags) from the pass's own table (`0x5A8250`), with `USE_MASK` only when the state block has a mask texture, which `0x4D3DE0` takes from the class's vt+`0x34` (`0x4FADE0`): the texture `+0x54` **only when the flags (`+0x50`) are exactly 1** (the enable `+0x58` isn't read), with the threshold 0.5, the mask scale 1 (`0x4D3F80`) and no UV transform. The shipped layer (flags 0, no texture) casts solid, exactly as a BasicRabbids layer without alpha test does. The engine routes it that way, for the instances whose `.vii` casts (`0x400000`; `Resources.mm`, `Scene.cpp`, `VisualItems.mm`). The scene check `check_cast_shadow_only.py` (regress `cast_shadow_only`) shows the nurse's three parts casting into a spot light's map.

### Alpha, from the shader-key builders

| Class | Alpha test (`USE_ALPHATEST`) | Alpha blend (`USE_ALPHABLEND`) |
|---|---|---|
| BasicRabbids (`0x4FFDC0`) | flags & `0x40`; adds `DXT1_ALPHATEST` when the diffuse is DXT1 | transparency field (+0x58) ≠ 0: forward pass instead of the G-buffer |
| SplashRabbids (`0x503250`, `0x5017C0`) | flags & `0x40` | blend mode ≠ 0; blend 0 is the G-buffer pass |
| CrackDirt (`crackDirt.fx`) | no | always (decal) |

The alpha test threshold is `f4_AlphaThreshold` in the shader. The engine reads it from the BasicRabbids material's `+0x60` (class version above 0x12, `readBasicRabbids`); the exporter script uses 0.5.

A blended layer writes no depth: the transparent list draws with depth state 1 (`0x4C96C0` → `0x4AC8F0(1, 0)`; `0x4ABA00` builds it as `0x3011`, depth on, write bit `0x2` clear) and sorts per draw, not per triangle (engine.md, The forward pass). A mesh of blended cards therefore shows a card it draws later over a nearer one. The Front Gates' background tree line is one: `BUCK_Background01` (world `MBukPaOut_A_Topo_LA_Background`) uses `BUCK_Backgrd_TreesA.mat` → `BUCK_Background_Trees_DAT.mta` `7BD00A15`, BasicRabbids with transparency 1 (blend state `0x25`), flags `0xC8C` (lit, fog, no alpha test), and the PC cache has its forward variant (file 45, technique 1, PS mask `0x1006000000011`: `DO_DIFFUSE_LIGHTING`, `USE_ALPHABLEND`, `USE_LIGHTMAP`, `USE_RGB10A2`, `USE_FOG`). Its namesake `0E00DF14` (`BUCK_Backgrd_TreesCOPY.mat`, another world) alpha-tests instead. Seen from a free camera above the south edge (`--wog M04M05_FrontGatestoFrontGatesSASshelter --camera -57.9,-5.8,14.4,172,-6`) the farther trees show through the nearer ones, and below the horizon the cards' lower parts stand against the settings' background colour, since nothing is modelled there. Retail check: from the highest point the player reaches at the Front Gates, look south at the tree line beyond the fence; overlapping trees should blend into each other the same way (farther branches visible through nearer trunks).

### Material animation instances

A render instance's own copy of one of its materials, which the gamecode drives layer by layer ("levels") through the `MATANIM_*` natives: the blood, putrefaction, burning and rain on the characters and the weapons ([../gameplay/gore.md](../gameplay/gore.md) 7, 8). [V] unless marked.

**Making one.** `MATANIM_CreateInstanceAnim(visual, sub)` (620, `0x7D5460`: the visual modifier's render instance, vt+`0x58`, then `0x4D0B30`): unless an element of the instance's geometry (`+0x98`'s vt+`0x24`: its elements, `+0x68` / `+0x6C`, 0x1C bytes each) takes entry `sub` of its `.mat` (the element's `+4`, clamped to the `.mat`'s last; the `.mat` is the `.vii`'s own, `+0x94`, else the visual's, `+0x98`'s `+0x14`), nothing (0). The instance already registered for that entry is returned (`0x4EB170` on the container `+0xD4`, made at the first call, `0x4EAD20`); else a new one, `0x4EB000(mat, sub)`: none when the entry is past the last, empty, or its `.mta` has no layer (`0x4EA700`); the instance (`0x499DF0`, 0x24 bytes) takes the `.mta`'s header and a copy of each of its layers (`0x499B30`: each layer's vt+`0x4C`, which for SplashRabbids is a new object filled with the source's bytes, `0x5031F0` → `0x501420` → `0x4ED7E0`'s `memcpy`, so its flags, group and run-time values come along); then, **for each of the `.mta`'s layers that names a sub-material** (`+0x20`), every layer of every `.mta` of that `.mat` copied and appended, in order (`0x4EA9F0` with −1). The libraries' layers are all inactive, and their group is the channel the gamecode looks them up by. The new instance's registration with its render instance goes through the render list (command 1, `0x4D1180`: the pair (instance, entry) appended, `0x4EAFC0`, and the render instance's flag `0x80000000`), so a second call for the same entry before the next render makes a second instance; once both are registered the first is the one drawn.

**The render list** (`0x477AF0` → `0xB60BA0` posts to `DAT_00D93CB0`'s buffer, aimed at `[0xD304BC]`, the object at `0xD945E8`, vtable `0xC6CEF0`; `0xB60CF0` runs the buffer at the render's start, up to its end as it was when it started, each message's target's vt+`0x8`; `0x4EB250` dispatches by command): 1 registration, 4 `SetFloat` (`0x4EAF10` → `0x4997B0`), 7 `SetInt` (`0x4EAF40` → `0x499850`), 12 `MATANIM_AddProjDesc` (`0x4EAF80`, the Projector class's, gore.md 7.2), 0, 2, 3, 5, 6, 10, 13 others. The sets run at the next render's start, before the views, so in the frame that made them; the gets read the instance at once, so a set and a get in the same frame read the value from before the set.

**The natives** (argument types as the DLL pushes them: `0x1027B5E7`, `0x1027B490`, `0x1027AB70`, `0x1027A4B0`, `0x10010E20`):

| Index | Native | Arguments | What |
|---|---|---|---|
| 620 | `MATANIM_CreateInstanceAnim` `0x7D5460` | `(visual, i64 sub)` | above; the instance as an i64 (its address), 0 none |
| 621 | `MATANIM_GetFloat` `0x7D5A60` → `0x499C30` | `(i64 inst, i64 level, i64 param)` | the level's low 16 bits, clamped to the last layer; the layer class's vt+`0x68`; −1 without an instance or layers |
| 622 | `MATANIM_GetInt` `0x7D5BC0` → `0x499D00` | `(i64 inst, i64 level, i64 param)` | the same level; `0x10000001` the layer active (1) or not (0, flags bit 0), `0x10000002` the layer count, else vt+`0x78`; −1 without |
| 625 | `MATANIM_SetFloat` `0x7D6E30` | `(i64 inst, i64 level, i64 param, f32 value)` | command 4 → `0x4997B0`: level −1 every layer, else its low 16 bits clamped; vt+`0x6C`, then vt+`0x44` when it answers non-zero |
| 628 | `MATANIM_SetInt` `0x7D7000` | `(i64 inst, i32 level, i64 param, i32 value)` | command 7 → `0x499850`: the same levels; `0x10000001` switches the layer (value 0 sets flags bit 0, inactive; else clears it), else vt+`0x7C`; on an activity change the instance's pass mask again (`0x499AA0`), its render instance's vt+`0x10` and its container's opaque mask (`0x4EABD0`) |
| 649 | `MAT_SubCountGet` `0x7D7620` | `(mat)` | the `.mat`'s entry count (`+0xA`) |
| 2485 | `MATANIM_AddHole` `0x829D80` | `(i64 inst, i64 level, i32, vec3* direction, vec3* position, f32 size, i64, i64, i32)` | nothing: on PC an empty function (EVE_Skip's); its script entry `0x7D4AD0` reads the nine arguments the DLL's one call pushes (`Shape_Manager` `0x10274020`, the holes' flush: its `+0x1C`, a world direction and position, the size, 0, `0xB0008`, 0) |
| 1758 | `VIS_MaterialGet` `0x7DB960` | `(visual)` | the `.mat` above (`abi_map.csv` has no native for it: the registration at `0x7D7BF3`) |
| 2699 | `MATANIM_CustomBitsGet` `0x7D5880` → `0x4D2610` | `(visual, i64 sub, i64 level)` | the group of the level the entry's instance would have, from the `.mta` and its libraries without making one (past the `.mta`'s own layers, the level runs on through each library `.mta`'s, in the instance's order); 0 for none (`abi_map.csv` has no native for it: the registration at `0x7D8D28`) |
| 2706 | `MATANIM_AddProjDesc` `0x7D4EA0` | `(i64 inst, i64 level, desc*, i64 rank, u64 attach)` | command 12 (`0x7D4910`: the description copied, `0x76D8C0`, the rank and attach as 32-bit at its `+0x88` / `+0x8C`) → `0x4EAF80`: a level from 0 to the last (else nothing) → `0x499A30`: its low 16 bits, the layer's vt+`0x8C` (the Projector's AddProjDesc, below; the base class's `0x4ED7D0` answers −1), then the instance's pass mask again (`0x499AA0`) and its render instance's vt+`0x10` |
| 2720 | `MATANIM_CustomBitsGetInst` `0x7D5840` → `0x4D2710` | `(visual, i64 inst, i64 level)` | the group (`+0x14`) of the instance's level, 0 past the last (the native asks the modifier for its render instance and doesn't use it) |

**The layer classes' parameters.** The base class (`K3D_material`, vtable `0xC6D048`) answers GetFloat −1 (`0x4ED740`), GetInt −1 (`0x4ED770`), SetFloat and SetInt "changed" (`0x5F7880`). SplashRabbids (vtable `0xC6E548`): GetFloat `0x500CA0`, SetFloat `0x501310`, on `0x1C` the material clock (`+0x50`; set to 0 to restart the curves), `0x1D` the threshold (set: its value `+0xF8`; get: its curve `+0xF4` at the clock, else the value, `0x500BA0`), `0x1E` the opacity (`+0x100` / `+0xFC`, `0x500BE0`), `0x1F` / `0x20` the U / V scroll (`+0x108` / `+0x110`, get: the curve at the clock, else speed × clock, `0x500C20` / `0x500C60`), `0x10006` slot 0's colour alpha (`+0x7C`, `f4_Color.w`); other parameters go to its UV mapper (`0x4ECB50` / `0x4EC900` on `+0x160`: a modifier's scale, translation or rotation, made when missing, `0x4ED130`), then the base class; its GetInt and SetInt are the base class's. BasicRabbids has a GetFloat and a SetFloat of its own (`0x4FF5E0`, `0x4FFA20`). The Projector's GetInt answers `0xB0101`, its projection count (`0x4FD740`), and only it has an AddProjDesc (Projector class data above).

**Drawing and the clock.** A part looks its material up through `0x4EAAA0`: with the render instance's flag `0x80000000`, the instance registered for its entry (clamped to the `.mat`'s last), else the `.mta`; a material without layers draws as the default (`0x478EE0`). Every active layer of what it finds draws, as a material's do (the layer loop `0x5A6EA0`). The render collection of a render instance (`0x529FF0` → `0x52A470`) runs the update (vt+`0x1C`, `0x499E80`) of each part's instance or material once a frame; SplashRabbids' (`0x503580`, its `+0x5C` the frame it last ran) advances the clock by the frame's dt (`DAT_00D93A64`) when the layer is active and its flag `0x10` is set, wraps it at 256 s (or the period with `0x20`), and makes `f4_Curves` from it. A library layer's copy starts with the library's clock, which never ran (its layer is inactive). An instance's layers take their spot shadow pass from the instance's `+0x18` bit 2 (the base material's flag, `0x499AA0`), not their own `.mta`'s.

**The gamecode's helpers.** `0x1005C470(object, index, group, calls, first)` walks the object's visual modifier `index` (−1: each from the first, `OBJ_MDFGet` class 3, until there's none), each entry of its `.mat` (`VIS_MaterialGet`, `MAT_SubCountGet`): its instance (`MATANIM_CreateInstanceAnim`) and each of its levels (`MATANIM_GetInt 0x10000002`) whose group the `.mat` gives as `group` (`MATANIM_CustomBitsGet`), on which it runs the list of calls (vtable `0x103207B4`, vt+4 `0x1005CC60`: each functor's vt+0, `MATANIM_SetInt` `0x1005CC30` or `MATANIM_SetFloat` `0x1005CBF0`); `first` stops at the first match; it returns how many levels matched. `0x10010E20` is the same walk with `MATANIM_SetInt(0x10000001, on)` in place of the calls. The player's close headshot (`0x100DC660`) switches the weapon in hand's blood channel `0xE` off with `0x10010E20` when it's already bloody, then on with its clock at 0 with `0x1005C470` (visual 0 of the weapon puppet's object). The zombies' `Shape_Manager` keeps a map of its parts' instances by channel instead (`0x1027A4B0`: the table's shape objects, the head and the accessory, visual 0 of each; gore.md 7.1).

**The libraries** in the data: the zombies' `VFX_Zombies_Generic_Shaders.mat` and `…_SKIN_Shaders.mat`, the survivors' arms' `VFX_Survivors_Generic_SKIN_Shaders.mat`, the weapons' `VFX_Weapons_Generic_Shaders.mat` (gore.md 7.1, 8.1). Every layer of the zombies', survivors' and weapons' materials and libraries reads to its end, so the copies are complete. The two layers the checks below use: the putrefaction (`VFX_Zombies_Generic_Shaders_Putrefaction.mta`, group 11): SplashRabbids, blend 1, flags `0xC5C` (clock, alpha test, animated texture and blend, fog, smog), unlit (self-illumination 0.6), `VFX_Insect_Anim_02_18x1_DA` (18 columns) × (0.69, 0.71, 0.69, 1.5), UVs × 2.5, threshold `c_Desint_Threshold.crv` and opacity `c_Desint_Alpha.crv` over 7 s (the opacity reaches 1 at 2.97 s while the threshold falls to 0 at 2.98 s, both hold to 3.5 s, then the threshold climbs back to 1 at 7 s and the opacity falls to 0); the weapons' light blood (`VFX_Weapons_Generic_Shaders_BloodLight.mta`, group 14): SplashRabbids, blend 1, flags `0x1DC` (lit diffuse and specular, alpha test, clock, fog, smog), `VFX_Blood_Weapon_01_DA` × 0.5 with `VFX_Distortion_Noise_01_NM` (BC5), specular 0.5 / 100, UVs × 2, threshold `c_blood_on_hands_threshold.crv` (1 to 0 in 0.15 s, then back up to 0.13 at 10 s) and opacity `c_blood_on_hands_opacity.crv` (0.6 at 0.15 s, 1 at 2.5 s, 0 at 10 s).

**Shaders.** On a skinned mesh a SplashRabbids layer draws with `SfxMat.fx`'s vertex shader with `USE_GEOM1` (the PC cache's forward variants with it, e.g. VS `0x01240200014800AE`, the putrefaction's define set, and `0x01240200020860AE`, the lit blood's: the position through the blend of the bones' matrices on the decompressed position, then `VS_Object_param`; the normal skinned and normalised, then through the world matrix and normalised again); the rest is the mesh variant's. The pixel shaders are the ones the scene uses (the putrefaction's, PS `0x…08AE` / `0x0000004000001580`: the two sheet frames blended, the alpha tested against the threshold, × `f4_Color`, × the self-illumination).

**The engine** (`K3D/MaterialAnimation/MaterialAnimation.h`: the instance and `0x4D2610`'s walk; `K3D/MaterialAnimation/MaterialAnimation.h`: a copied layer and its SplashRabbids values and update; `K3D/MaterialAnimation/MaterialAnimationProjector.h`: a Projector layer's projections and update; the renderer's `Projectors.mm` and `shaders/material/ProjectorMaterial.hlsl`; `K3D/MaterialAnimation/MaterialAnimation.h`: the render list's messages, run by `wor::Objects::renderUpdate` before the items' updates; `K3D/Visual/VisualModifier.cpp`: the render instance's container, `0x4D0B30`, the update, and the `VIS_MaterialGet` / `MAT_SubCountGet` natives with their stack wrappers (`visScrRegister`: `0x000D0003`, `0x00290003`); `K3D/MaterialAnimation/MaterialAnimationProjector.h`; the renderer's `VisualItems.mm` and `Forward.mm`; the gamecode's helpers `Rabbids/Effects/SFXManager.h`). What isn't the game's yet: [../deviations.md](../deviations.md) T44. Checked: `ZOMBI --headless --matanim zombie,0xB,1,1.5` on the Safe House subway's roaming zombie matches 10 levels (its outfit's, head's and accessory's entries); over 510 frames the clock is the frames since the switch × 1/60 and the threshold and opacity are the curves at that clock, evaluated independently of the engine, within the rows' four decimals; `--matanim weapon,0xE,1,1.5` with the cricket bat in hand matches its one level, over 815 frames the same; `--matanim arms,0xE,1,1.5` on the first-person arms matches their two levels (the jacket's sleeves and the skin, each its library's blood light), over 810 frames the same. The skinned arms draw their layers through `FW_vs_Main_Skinning` (render `bat_arms_blood`). The switch's frame reads its clock at 1/60 (the set runs at the render's start, then the update).

### The PC shader cache (`Cache/fxlist_PC.fxl`)

The compiled D3D9 shaders the game ships, keyed the way the key builders above build them; it tells which define combinations the game used, and gives the exact maths of each.

- `FxDescription_PC.fxd` lists the 52 `.fx` files in order (the index is the file's id: `rabbids\sfxmat.fx` is 46 = `0x2E`, `rabbids\basic.fx` 45), each with its techniques and its own defines. A file's define *i* is mask bit *i* (`0x5BA500`); SfxMat.fx has 30, sorted by name (`DONT_USE_VERTEX_COLOR_RGB` = bit 0 … `USE_UV_TRANSFORM` = bit 29). The defines common to all files come from `Shaders/VS_defines.txt` and `PS_defines.txt` (`0x5A42E0`), which give their bits: `USE_FOG` `1 << 48`, `BOX_ENV0` / `1` `1 << 50` / `49`, `USE_SMOG` `1 << 44`, `USE_RGB10A2` `1 << 38`, `USE_LIGHTMAP` `1 << 37`, `USE_SH` `1 << 36` (PS), `USE_RLI1` `1 << 44`, `USE_COMPRESSED_POS` `1 << 38` (VS).
- `fxlist_PC.fxl`: a 6-byte header, then entries of a 16-byte key, `u32` hash, `u32` size, `u32` hash and the bytecode. A size of −2 marks a copy: the entry is 44 bytes and ends with the key of the identical shader.
- Key: the low `u64` holds the file (bits 0–6), the technique's index in the file (bits 7–10) and `0x800` for a pixel shader. A vertex shader's define mask sits above bit 12 of the low `u64`; a pixel shader's is the high `u64`.

For example the swamp and river surfaces' forward pixel shader with both box environment lights and fog is key `0x8AE`, mask `0x0007004001407C86`.

`tools/zombi/shadercache.py` reads the cache (entries with their copies resolved), disassembles the shader-model 2/3 bytecode (`disassemble`) and runs its plain float subset on one pixel (`Interpreter`); `tools/check_forward_smog.py` uses it to compare the USE_SMOG variants with their twins and with the engine's formula ([lighting.md](lighting.md), Fog and smog). `tools/check_rnm_lightmap.py` uses it for the ten `USE_RNM` shaders (OT-0132).

The corresponding water surface audit, including the forward environment factor correction,
is in [gameplay/water.md §8](../gameplay/water.md#8-surface-rendering-audit-2026-10-20).
Forward BasicRabbids and SplashRabbids multiply their box attenuation by 4, without the
view's deferred environment-intensity factor (`0x4CEA10` and the cited PC VS entries).

## .tex (tag `TEX_`, v19)

Loader: `zd_TEX_Load` (`0x54E8E0`) + `zd_TEX_LoadImageDesc` (`0x54E730`).

`u32 flags, u8, u8, u16 width, u16 height, u8 format, u8, 2 skipped bytes, u8, u8, u32 optional key, u32, u16`, 20 skipped bytes (16 in version 16: the fifth u32 comes with version 17; version 16 ships too, `FONTS.mat`'s `RGH` page `HUD_Scan_DA.tex`, STR's font 8 whose `C` the minimap's sonar dots draw), optional blocks by flag (bit `0x1`: 5 bytes, bit `0x8`: animated texture, bit `0x1000000`: 8 bytes), `m_colorScaleAndOffset[0..1]` (16 bytes each), then **`u32 .tdt key`** (+0x10). The pixels are streamed in later.

**The address bytes** [V]: the last two u8 before the optional key (file bytes 14 and 15 of the data: `+0x4E` U, `+0x4F` V of the texture object) are the texture's address modes, which `0x54D430` hands to the sampler state's builder `0x54D970` (a cube map's are forced to 0): 0 clamp, 1 wrap, 2 mirror, 3 mirror once, 4 border. 25,475 of the 25,482 textures (version 16 and up) say 1, 1; the exceptions are `VFX_Blood_Splatter_03_DA`, `VFX_Flesh_Pendulum4_DA`, `VFX_Distortion_LiquidDrips_1_DA` and `Tire_Stack_01_D` (0, 0), `water_D` and `VFX_Fire_GazFlameHalo_01_DA` (2, 2: the burner's halo, [vfx.md](vfx.md), The burner's ring) and `Pr_Vg_Par_KitGrassTall_DA` (1, 0). The engine gives a layer's draw the sampler of its diffuse's modes ([../deviations.md](../deviations.md) T310).

**The filter bits** [V, 2026-11-24, M014]: the first of the two bytes after the flags (version 16 and up; `+0xC` of the texture object, the second, `+0xD`, is 3 for a cube map: 151) is the filter. `0x54D970` makes the sampler key's filter code from it and the texture's `+0x4A` (a render target's mip flag; nothing found sets it on a file texture, so `!= 1` holds): bit 0 clear is code 1; bit 0 alone code 4 (3 when `+0x4A` is 1); bits 0 and 2 code 5; bits 0 and 1 code 6; bits 0, 1 and 2 code 7. `0x5BDA90` turns the codes into Direct3D 9's states (`0x5A2320` sets them: stage `+0x101`, MAGFILTER 5, MINFILTER 6, MIPFILTER 7, MIPMAPLODBIAS 8, MAXMIPLEVEL 9, MAXANISOTROPY 10): 1 all point; 3 linear, linear, no mips; 4 linear, linear, **point mip**; 5 mag linear, min anisotropic, point mip; 6 linear, linear, linear mip; 7 mag linear, min anisotropic, linear mip. The anisotropy is `K3D_core_AnisotropopyLevel` (9, `default.cfg`; 7 without the key, `0x600630`), the LOD bias `K3D_TextureLodBias` (`DAT_00D9726C`, read at `0x600843` only when the config has the key: it hasn't, so 0). Census of the 25,482 textures (`.tex` versions 16 to 19; a scratch census over the archives, 2026-11-24): the byte is 1 in 25,053 (code 4: bilinear with the nearest mip, no anisotropy), 5 in 260, 3 in 110, 7 in 52, 2 in 4, 0 in 2, 4 in 1 (the 7 with bit 0 clear: code 1, all point; e.g. `brouillage_NM.tex`, `Grid_Fence_DA.tex`). The engine's default sampler is code 4 on wrap since 2026-11-24 (it was trilinear with anisotropy 8), and a texture with another filter or address has its own (`textureSampler`).

## .tdt (tag `TDT_`)

Layout worked out from all 25,306 files; it matches the `.tex` descriptions:

As the exe reads it (`FUN_0054ECD0`, called through `0x54F310` from the load callback `0x54F2F0`) [V 2026-11-18]:

`u32 version (2 in every file), u8 format, u8 mip count, u8 flags, u8 (kept at +3, read by nothing found), 1 skipped byte, u8 face count`, then for each face and each level `u16 width, u16 height, pixels`.

- **Flags** (+2): bit `0x1` gives six faces when the version is 1 (the face count byte replaces it from version 2); bit `0x8` sends the whole file down another path, `FUN_0054E6C0`, which takes the pixels as one block. Every PC file has 0 here and in the byte after it. The Wii U's `.tdt` files have `0x08`: their pixels are one GX2 surface.
- **The skipped byte** holds the format again in every file.
- **The face count** is read when the version is above 1, and 0 means 1: 1 for a 2D texture, 6 for a cube map.
- **The first level's size** is that level's own `u16 width, u16 height` prefix, as every other level has.
- **Held-back levels.** The level loop skips the levels a `skipmips` start drops (its third argument: their prefixes are read, their pixels skipped) and offers the first kept level of each face to `FUN_0054EC00` for holding back (section 4 of [../after-finishing/data-optimiser.md](../after-finishing/data-optimiser.md); off on PC).

This document said `u16 0, u8 format, u8 kind, u16 width, u16 height` before 2026-11-18: the same bytes, read as the exe reads them now.

Formats (`zd_K3D_FormatToD3D`, `0x5BAA60`):

| Code | Direct3D 9 | Files |
|---|---|---|
| 0 | A8R8G8B8 | 4 |
| 9 | DXT1 | 22,634 |
| 10 | DXT3 | 2 |
| 11 | DXT5 | 2,043 |
| 18 | L8 | 3 |
| 19 | A8L8 | 2 |
| 31 | DXT1, or ATI1 (BC4) when supported | 25 |
| 32 | DXT5, or ATI2 (BC5) when supported; normal maps (`USE_NORMALMAP_BC5`) | 440 |

`0x5A09C8` picks the caps-dependent formats: it defaults to DXT1/DXT5, checks the GPU vendor (AMD `0x1002`, NVIDIA `0x10DE`, Intel `0x8086`) and calls `CheckDeviceFormat` for ATI1/ATI2.

25,153 textures parse exactly. The 151 cube maps (kind 6) read their six faces (`K3D/Textures.cpp`).
