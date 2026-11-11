# Lighting

Status: decoded end to end for the Safe House. Lightmaps, light files, the SH probe cloud and the world's lighting and HDR settings all load, and the engine renders them with the game's formulas. Open items are at the bottom.

## How a level is lit

The G-buffer pass writes each pixel's *precomputed lighting*, and then the deferred pass adds the live lights:

```
final = albedo × precomp + Σ live lights (diffuse and specular)          (then HDR tone mapping)
precomp = lightmap × PS_LMScale + PS_LMOffset                            lightmapped objects
        = saturate(SH(normal)) + ambient                                 everything else (USE_SH)
```

Safe House room (`_LA` + `_LGT` worlds):

- **Lightmaps**: 684 of 719 instances, walls and floors included. Lightmaps already include the ambient term, and they carry the light of the many baking-only lights (the office's 3×6 grid of ceiling spots, for example).
- **SH probe cloud**: one `PointCloud` light with 403 probes, for dynamic objects without a lightmap (see SH probe cloud below).
- **Live lights**: 35 of 180. The other 145 are baking-only (`AreaLight`s, every light in the `_LA` world, and more). Of the 35, 29 are spots, 4 omnis and 2 box environment lights. Many are specular-only (flag `0x1000000`, the `Spec_spot` objects and others), so in this level the runtime lights mostly add highlights.
- **Ambient**: world colour `(16, 16, 16)`, but the Safe House's render-parameter volume sets it to black and adds the colour grade ([postprocess.md](postprocess.md)).

## Light files (`.lig`)

Parsers: [tools/zombi/light.py](../../tools/zombi/light.py), `engine/src/engine/graphics/k3d/light.cpp`. All 3,792 lights in the game parse exactly (every file is version 35). `zd_dump <Data> --check-lights` re-checks them.

A light is a component: an object references its `.lig` with role 9 (component class 9, constructor `0x7591D0`, vtable `0xCA43E0`). The load callback (`0x7E7530`) reads the modifier header and then the light (`0x507600`):

| Field | Engine offset | Notes |
|---|---|---|
| modifier header | | `u32 0xC0DEC0DE, u16 mu16_MDF_Version, u32 mu32_Flags, u16 u16Type, u16 mu16_ID, u32 ref` (`0x6ECC80`; the same 18 bytes start `.lml` and other modifiers) |
| `u32 0x56000000 \| version`, `u8 type` | `+0x90` type | an unversioned file stores the type in the low byte instead |
| `u8`, `u8` | `+0x91`, `+0xAC` | `+0xAC` is JD4's `u16_LightMask` |
| `u32 flags` | `+0xA4` | see below |
| `u32 colour` | `+0xA8` | bytes R, G, B, A; converted by `0xB60270` (÷255, no gamma) |
| `f32 multiplier` | `+0xB0` | JD4 `f32_MulFactor`. Negative values give a subtractive light (blend mode 6) |
| `u8 u8 u8` | `+0xAD +0x92 +0x94` | |
| `f32 mt_Params.m_normalAttFactor` | `+0xB4` | |
| `f32 mf_ShadowLodDist` | `+0xC4` | |
| `u32 mu32_EditableRenderMask` | `+0xC0` | |
| `u32 m_viewportVisibilityInitValue` | `+0x88` | |
| `f32 m_vsmEpsilon, m_vsmLightBleedingScale` | `+0xC8` | only if flags `& 0x400000` |
| 2 × texture ref | `+0xD4`, `+0xD8` | |
| type data | `*(+0xB8)` | by type, below |
| `f32, f32` | `+0x9C`, `+0xA0` | only if flags `& 0x40`: spot shadow blur (`f4_LightPos.w`), shadow distance attenuation power (`f4_SpotDir.w`) |
| influence block | | `0x514C20`: `u32 version (10)`, `u32` flags, 5 × `u32`, `u32`, `u32 n` + n × 16 bytes, `u32`, `vec3 m_boxHalfSize`, [point cloud], 3 × `u32` |

Type data, with the renderer that draws each type (`0x4AEF60`):

| Type | Name (serializer labels) | Data | Drawn by |
|---|---|---|---|
| 0 | `pt_Omni` | `t_Near.f32_Radius, t_Far.f32_Radius` | `tech_OmniLighting2D` (`0x4AF640`) |
| 3 | `pt_Direct` | same | |
| 4 | `pt_Spot` | radii, `f_LittleAlpha, f_BigAlpha` (half-angles, radians), `f_ShaftScaleModulator, f_ShaftSpeedModulator, f_ShaftIntensity` | `tech_SpotLighting2D` (`0x4AFD20`) |
| 5 | `pt_BoxDir` | `vec3 t_Near, t_Far`, shaft ×3 | `tech_BoxLightDir2D` (`0x4AE5A0`) |
| 6, 7, 8 | box / spheric / infinite environment | (6: `vec3 t_Near, t_Far` at `+0x38`, `+0x44`; 7: near `+0x44`, far `+0x54`), then the environment data below | `tech_BoxEnvLight`, `tech_SphericEnvLight`, `tech_InfiniEnvLight` (`0x4B1490`, `0x4B30E0`, `0x4B1AB0`) |
| 9 | `pt_Sun` | `f_MaxShadowDist, f_CascadeFactor`, 4 × `u8`, `t_SunVolumMin/Max`, `f_ThresholdFarCulling`, 4 × `vec4` shadow biases (The sun (type 9)) | `tech_SunLight2D` (`0x4B0330`) |
| 10 | ? | 7 floats | not drawn |
| 12 | SH point cloud | the probes, in the influence block | feeds `PS_SHData` |
| 13, 14 | ?, area light | none | never drawn (baking only) |

Flags (`+0xA4`), from the shader-define toggles in `0x4AEF60` and the activation test:

| Bit | Meaning |
|---|---|
| `0x1` | enabled |
| `0x4` | baking only: never live |
| `0x8` | intensity × the world's light factor |
| `0x10` | `SHADOW_USE_DIST_ATTENUATION` |
| `0x40` | casts shadows (with `0x200`, spots and boxes also get a volumetric shaft) |
| `0x80000` | no specular (clears `USE_SPECULAR`) |
| `0x800000` | shadow related (forced on below version 0x1F) |
| `0x1000000` | no diffuse (clears `USE_DIFFUSE`): specular-only light |
| `0x2000000`, `0x4000000` | clear `USE_AMBIANT_OCCLUSION`, `USE_SELFILLUM` |
| `0x8000000` | lights only non-lightmapped pixels (the light volume stencil runs with `EXCLUDE_LIGHTMAPPED_OBJECTS`) |

A light is **live** when (`0x759340`, `0x507140`) it's enabled and either it's the point cloud or (`flags & 4) == 0` and `+0x91 != 1`.

The light's position is the object's translation; spots and box lights point along the object's **Y axis** (the second row of the transform). In the Safe House every ceiling spot has Y = (0, 0, −1).

### Light maths (CPU side of the deferred passes)

```
intensity = |multiplier| (× world light factor if flags & 8)
f4_Color.rgb = colour.rgb × intensity
far' = max(near + 0.0001, far)
f4_LightInfo.xy = (−1 / (far' − near), far' / (far' − near))       → saturate(d·x + y): 1 inside near, 0 at far
little' = min(little, big − 0.001)
f4_LightInfo.zw = (1 / (cos little' − cos big), −cos big / (cos little' − cos big))   spots only
normal attenuation: m_normalAttFactor ≤ 0 → DISABLE_NORMAL_ATTENUATION; < 1 → NORMAL_ATTENUATION_INTENSITY
```

## Spinning lights

A light object can be turned by its event track (`.eve` → `.tre`, [world.md](world.md#event-tracks-eve-and-tre)). The two Ravens Flat disco lights each loop a one-frame track (m_FrameDelay 1/60 s) whose event calls `OBJ_RotateLocal(me, (0, 0.007, 0))` (`SPOT($7DD)`) or `(0, 0.005, 0)` (`SPOT($7DD)_5`): 0.42 and 0.30 rad/s about the light's own Y axis, its direction, so the projected squares and the shaft's rays turn around the beam. The rotation (`0x6D1670` → `0x6D1A00`) turns the object's rows about its local X, then Y, then Z (`0x6D7D30`, `0x6D7E60`, `0x6D7F90`), scaled by the part of the event the frame covers (`DAT_00DAD3BC`). At 60 fps or less every run turns by the full step; above 60 fps the step shrinks and, reading the code, the spin slows down (not measured, and not modelled). The engine turns the light, its shadow camera and its shaft by whole events from the start of the level (`Renderer::updateSpinningLights`); whether the game starts the track at load or from a script isn't traced.

## The player's torch

The torch lights sit with the player's data (`Wor_F6000AA9`), as the seven light components of one object, `PC_SpotLight.obj` (`44D0529D`); how the gamecode places and drives them (the head joint, battery, curves, input, sounds) is in [player.md](../player.md), Flashlight. Each mode is a spot light plus a small warm omni fill around the player:

| File | Type | Colour × intensity | Near → far (m) | Cone (rad) | Notes |
|---|---|---|---|---|---|
| `PC_SpotLight_Low.lig` | spot | (0.99, 1.00, 0.87) × 0.9 | 1.5 → 16 | 0.10 – 0.45 | normal torch; normal attenuation 0.45 |
| `PC_SpotLight.lig` | spot | (0.99, 1.00, 0.87) × 1.2 | 1.5 → 20 | 0.10 – 0.525 | high beam; normal attenuation 0.5 |
| `PC_SpotLight_FPS_Low.lig` / `PC_SpotLight_FPS.lig` | omni | (1.00, 0.96, 0.80) × 0.32 / 0.42 | 0.45 → 2.0 / 2.2 | | fill, no specular |
| `PC_SpotLight_Third.lig`, `PC_SpotLight_Spec.lig` | omni | | | | third-person fill, specular-only |

The spots cast the ordinary spot shadow (flag `0x40`, level `+0x92` = 2: a 1024² map; not VSM, since flag `0x400000` isn't set) and project `FlashLight_DA.tex` (BC4, 1024², a soft ring pattern peaking at 116/255) through the shadow mask (`USE_SHADOW_MASK`). The shadow pass stores `shadow × 0.5` so the mask can brighten, multiplies by `mask × 2` (neutral 0.5), and the light doubles it back (`shadowFiltering.fx`, `deferredLight.fx`): the beam gets `shadow × mask × 2`. All torch lights but the two third-person fills (flags `0x800001`) have flag 8, so they follow the world light factor, which some areas set as low as 0.25. The many `RDP_FlashLight_*` render-parameter volumes may raise it while the torch is on; that isn't traced. The flicker and fade curves (`c_flashlight_*.crv`, `FlashLight_VolFIntensity.crv`) are also here.

The torch lights have render mask `0xC000` (both lists) and light mask 1, so transparent draws (water, glass) get them as forward lights. The engine draws them as the lights of a run-time object (below).

## Lights of run-time objects

An object the game makes at run time (the player's torch, `PC_SpotLight.obj`'s copy) isn't in the level's static list: its lights reach the view the way every object's do [V]:
- **The light modifier** (component class 9, constructor `0x7591D0`, vtable `0xCA43E0`) holds its own copy of the light at `+0x30`, so the `.lig`'s `+0xA4` flags are the modifier's `+0xD4` and its `+0xB0` multiplier `+0xE0`. The gamecode reads and sets them through `MDF_Getf` / `MDF_Setf` / `MDF_Seti` (the modifier's vt+`0x8C` / +`0x80` / +`0x7C` with the key `param | index << 16`): `MDF_Getf` 1 reads the multiplier (`0x7E7730`); `MDF_Setf` 1 queues the new multiplier to the render side (`0x7E8750` → `0x505220`, field `0x8B`), which has it before the frame draws; `MDF_Seti` 2 / 3 set / clear the enabled bit (`0x7E9060`) and, when it changes, run the object's `0x63DB30(1)`.
- **Registration.** `0x63DB30(flags)` hands every component of an object the change flags (vt+`0x40`); with flag 1 it first sets the object's lights bit (`+0x18` `0x1000`) when the object asks to render (run-time control bit `0x20`, which vt+`0x74` / `OBJ_ControlRenderSet` set; a change of the effective bit `0x40` runs `0x63DB30(1)` at once, `0x632D10` → `0x630B40`) and nothing hides it ([world.md](world.md), Rendered from load). A light's handler (`0x759340`) marks it active when it's enabled and live (`0x507140`), then `0x63F550`: flag 2 gives the light its object's matrix (`0x50A4D0`), flag 1 registers its item with the visibility manager in the object's sectors (vt+`0x48` of `DAT_00D93DCC`) while the object's lights bit is set and the light is active, or takes it out.
- **Moving.** Setting an object's matrix (vt+`0x40` → `0x62F880`) only notes change flag 2 and queues the object (`+0x6C`, `0x62F3F0`); before the frame renders (`0x63BC00` → `0x610AE0`) each queued object hands its components the changes (flag 2: the lights take the new matrix), is placed in its sectors again (`0x63E1E0`) and hands them flag 1 (registered again in the new sectors).
- **Collection.** The view collects a registered item like the level's lights (`0x4A93C0`): the render mask and the luminance test decide it each frame, so a light the gamecode drives to 0 is dropped, shadow map included [I: that the pool only serves collected lights].

The engine: `k3d::LightModifier` (`k3d/light_modifier.h`) on `obj::GameObject`s (`wor::Objects`), with the render state (`zd_ControlRenderSet`), `stateChange` (`0x63DB30`) and the flush (`wor::Objects::flush`). `wor::Objects::lightItems` lists the registered items (`k3d::LightItem`: the light placed at its object, with its multiplier and flags now), which the tools hand the renderer each frame (`Renderer::setLightItems`). The renderer appends them after the scene's lights every frame (`collectLightItems`, `render/metal/lights.mm`) through the same path as the scene's (`addLight`): the luminance test, the GpuLight, and for a shadowed spot its shadow map (drawn every frame, since it moves with its object; the map array grows when needed), projected texture and shaft; then the sectors, the tiles and the forward list treat them like any light. [I] They come after the scene's lights in the forward list; the game collects items sector by sector (`0x4A2230`), sector 0 (where the torch is: its secto mask is 0) last. Only omni and spot items are drawn. Level lights that are on at load stay in the scene's static list; those hidden at load need the live item path when a script reveals them. A level light the gamecode drives keeps its place in the static list, as in the exe (the modifier's `MDF_Setf` 1 reaches the light the list holds, `0x505220`): its object's placement carries its light modifiers' multipliers by `.lig` (`k3d::ObjectPlacement::lightMultipliers`), and the renderer redraws the light with it (`setObjectPlacements` → `staticLightMultiplierSet`: the colour × the multiplier's magnitude, the subtractive bit, a shaft's colour) and collects it only while the luminance test passes. The users are `rabbids::SynchronizedBlink`'s lights ([../gameplay/scanner.md](../gameplay/scanner.md) 5): the supermarket freezer's `LGT_OMNI_9($E0)` (1.8 in its `.lig`) dips to 1.15 at frame 48 (render `freezer_light_flicker`). A level light too dark at load to be collected stays in the renderer's list with its mask off, as in the exe's (whose collection tests every light each frame), and is collected when a placement raises its multiplier (`setLights`, `setObjectPlacements`; a sun is collected every frame, The sun (type 9)); an environment light's capture is multiplied by its live multiplier and made again when it changes (deviation T167). Counts at load, all with multiplier 0: the Safe House 1 (`ENVLIGHT_SFH_Generator_red`), the Front Gates 2 (`VFX_LCD_Flicking*`), the park and the nursery 12 each (door card, code pad and Prepper lock lamps), the Circus 4, Ravens Flat 4, the bunker 24 (`ZD_LOG_LIGHT_KINDS=1` lists them); no shipped script raises one in the runs made (`SynchronizedBlink` scales the value it read at its start).

**Nursery basement Jammer light** [V EXE, DLL, data]. `SCR_Mission01_B2.eru`'s `Door_B2` and `Door_B2_Rebirth` rules wait on `LD_Zombi_JammerDeathIsFinsihed` for `SPW_Zombie_Nurse.obj` (`AFD05102`), then call `LD_OBJ_Render` on `LGT_Omni_B2_Flick.obj` (`0804AA58`) and `LGT_Spot_B2_Flicte.obj` (`AFD080F3`) as well as the neon visual. The DLL's `LD_OBJ_Render` reaches `OBJ_ControlRenderSet`; EXE `0x630B40` → `0x63DB30` → light handler `0x759340` registers the item. Both level lights have `kControlRenderInit` clear and so do not enter the scene's initial static light list. The host formerly skipped every level object's live light; it now takes only the hidden-at-load lights that become registered. The first placement gives the light item's `0x50A4D0` matrix setter its owner's transform (`0x63F550`, flag 2); host initial entry now seeds that same matrix. A headless Jammer kill logs the omni at `(34.044, 178.514, -18.768)` and multiplier 1, rather than a missing item or one at the origin. Paired `ZD_DEBUG_VIEW=2` renders from the same door camera differ on 864,277 of 921,600 pixels by more than 2 RGB after the kill. `tools/check_nursery_followups.py` checks that the light is absent before death and registered afterward; `nursery_jammer_light_off` and `nursery_jammer_light` are the render cases.

## The background (FillHole)

After the G-buffer, `0x4BCA80` ("FillHole", `core/utils.fx tech_FillZPos`; enabled by settings `+0x200`, on in all 965 settings blocks) draws a quad at the far depth that only reaches pixels where nothing opaque was drawn: it writes the G-buffer depth (`.w` of the normal target, what `GBufferZRead` returns) as **10000** (hard-coded on PC) and the scene as the settings' `+0x9C` colour. So everything that reads the scene depth sees 10000 at the background (bloom depth fog, DOF, SplashRabbids depth transparency, smog, shafts), and the background shows the `+0x9C` colour until skies (SkyMat after the fog pass; SplashRabbids domes at ZList 0 in the transparent list) cover it. The fog pass doesn't touch it (it only covers the pixels the G-buffer marked in the stencil). The engine: `kBackgroundDepth`, `FrameUniforms.fillColor`.

## Which lights draw where

A light's render mask (`mu32_EditableRenderMask`, `+0xC0`; the loader ORs `0x4000` below version `0x1D`) puts it in the view's lists (`0x505630`, collection `0x4A93C0`): `0x4000` the deferred list (drawn by `0x4AEF60`), `0x8000` the forward list (the forward lights of transparent draws). Either needs the colour's luminance (0.299, 0.587, 0.114) × |multiplier| ≥ 1/255 (`0x506EB0`). Shipped: the `LGT_trsp_*` lights are forward only, `LGT_spc/spec/kick/dyn` deferred only, environment lights and most spots both. The forward pick is in engine.md. Which draws cast into the spot shadow maps is under Spot shadow maps, Casters. Before the lists, the view's collection (`0x47D820`) tests the light like any item of its sectors: its viewport bits (`+0x1C`, the `.lig`'s `m_viewportVisibilityInitValue`, `+0x88`, copied at its reset `0x505910`) against the view's displays ([visual.md](visual.md), Viewport visibility). Every light of the data has 0xFFFF, so every TV view takes them and the minimap's picture in picture (0x100000) none; the engine marks a light the view's masks leave out as not collected (`lightHidden`, `updateSectors`; the sun's pick too).

## Spot shadow maps

Shadowed spots (flag `0x40`) get their map from a pool (`0x49CF40`, `0x4A0500`: 24 maps at level 0, 6 at level 1, 1 at level 2), set up by `0x49D6C0` and drawn by `0x4B4570` / `0x4B4720`:
- **Casters** (`0x4B4720` → `0x5A5B80` → `0x5A6580`, pass mask 2, set by the pass's constructor `0x4CAB10`). The instances collected for the map are those whose `.vii` draw mask has `0x400000` (the collector `0x4A9850`), collected like a view's items with the shadow camera as the view (`0x4B3F30` → `0x4B3A90`, which sets the camera from `0x4B4290`, → `0x4B4150` → `0x47DDD0`): the visibility flags pushed to `0x11` (sectors on), the view's `+0x358` set to 100000 and the face's `+0x11C` stored at `visMgr+0x2D4` (neither use traced), so the sectors are traversed with the map's frustum ([world.md](world.md#sectors)) and a caster is kept only when one of its sectors is reached with its sphere inside that volume. The traversal starts at the light, not at the player's camera. `0x47D990`, for a view whose flags lack 2 (`0x47C630` makes them `(flags & 0) | 0x11`), copies `DAT_00D93CB0 + 0x150` into the visibility manager's `+0x234`, which the starting sectors' query and the portals' clipping (`0x50B800`, `0x50C0C0`) read. `DAT_00D93CB0` is the device object itself (`0x477BA0` stores the same pointer in it and in `DAT_00D93CA0`), and `+0x150` is the translation of its `+0x120`, the rigid inverse (`0x478360`) of the view at `+0xE0` that `0x482F90` writes. `0x4B3A90` pushes the shadow face's view (`0x4B4290`: the face's `+0x00`, `0x47B900`) and applies it (`0x47B460` → `0x482F90`), and `0x47DDD0` applies it again (`0x47B460` with `DAT_00D93CB0`) before `0x47C7B0` builds the frustum from `+0xE0` and `+0x220` (`0x47C890`, which writes only the visibility manager's frustum) and before `0x47D990`. The face's view is the inverse of the light's rows X, Z, Y and its position (`0x49D6C0`: `0x506E10`, then `0x478360`), so the start is the light's position, which the engine uses (`Renderer::updateShadowCasters`). (From 2026-09-30 to 2026-10-07 the engine started at the player's camera, reading `DAT_00D93CB0` as a camera the shadow pass doesn't touch; that was wrong, and it dropped the crypt's slab and Ravens Flat's wall from their lights' maps.) With no starting sector `0x47E0A0` gives every registered sector the view's frustum (the sectors' `vt+0x40`, `0x4A1FC0` → `0x47C540`, records the pair without following portals), and `0x47D820` still culls the casters outside it. The engine traverses each map's sectors every frame and redraws a map when its kept casters change; the game redraws every map every frame. Each instance then draws only:
  - its mesh's **depth batch**, when the `.geo` has one (formats/visual.md) and the instance's `+0x58 & 8` is set (`0x5AE200` sets it; `0x5297C0` replaces it with `0x4D2010`, which compares the pass masks of a `.vii`'s own material list with the mesh's). The batch is the mesh's first N groups, drawn as one range without any material: no alpha test, and culled by the draw mask alone, the double-sided flag being forced off (`0x5A8540(mask, 0, parity)`);
  - then each remaining part through each of its layers' techniques whose pass mask has 2 and whose `+0xF & 1` (enabled; off for inactive layers, `0x4D3DE0`) is set. These are culled by the usual rule (`0x5A8540` with the part's double-sided flag; a technique's `+0xF & 4` flips the parity) and use the layer's own alpha test.

  A layer's pass mask is `~excluded & (own | .mta +0x18 & 2)` (`0x499AA0`). No common class has pass 2 of its own: BasicRabbids is `0x60` in the G-buffer, `8` (or `0x20000008`) forward, `| 1` with alpha test (`0x500A50`); SplashRabbids the same plus `0x10000001` for alpha test or noise (`0x5034B0`); BasicOpaque `0x60`/`0x61` (`0x49BF00`); CrackDirt excludes 2 (`0x54A8B0`). Only `CastShadowOnly` has it (2, or 3; one cinematic material). So a part casts when it's in its mesh's depth batch or when its `.mta`'s `+0x18` has bit 2, which 2,534 of the 2,734 BasicRabbids materials have and glass, for instance, lacks. Single-group meshes never have a depth batch (7,211 of the 10,843 meshes), so they cast by their material alone. The Ravens Flat disco globe is one: single group, `Gl_Pr_Pl_BrL_LightGlobes01.mta` with `+0x18` = 0, so it never reaches the disco lights' maps, although both lights sit inside it. The crypt's `Swamp_Sewer_lightCach` slab is another, with `+0x18` = 2, so it casts.

  **Which shader** (`0x5A8A00`, per layer technique): a layer's shadow mask comes from its class (virtual `+0x34`, read by `0x4D3DE0` → `0x4D3F80`): BasicRabbids (`0x4FF6A0`) and SplashRabbids (`0x500D50`) give their diffuse when the layer alpha-tests (flag `0x40`) and has one, with the layer's threshold (SplashRabbids: the threshold curve's value); every other layer has none. Then:
  - a SplashRabbids G-buffer layer with alpha test or vertex noise (its pass mask's `0x10000000`, `0x5034B0`, and the instance's `+0x74`) draws with its own shader (`0x5A7E40`): `SfxMat.fx` `tech_ZOnly` with `SHADOW_MAP` (PC cache: VS keys `…030008` noise X/Y, `…070008` X/Y/Z, `…024…008` skinned; PS `0x108` with `USE_ALPHATEST`, `0x8` without). The vertex shader moves the vertices by the same noise as the scene draw, takes the UVs with the curves' scroll only (no UV mapper, no sheet), and pushes the caster away from the light like `vs_Main_ShadowMapDB`; the pixel shader kills the texel when diffuse alpha × vertex alpha × 2 × opacity < threshold (`texkill`);
  - any other layer draws with `shadowMap.fx` `tech_ShadowMapDB` (`0x5A8250` looks it up): with a mask, `USE_MASK` (PS `0x4`: `texkill(mask.a − PS_Shadow_ElemConst.x)`, the threshold, with the mask bound by `0x5AFAF0`; the diffuse multiplier doesn't enter), plus `USE_UV_TRANSFORM` when the technique has a UV transform (VS: `(u, v, 1)` through `VS_UVConst` c47, c48) and `USE_ATLAS` for a mask scale other than 1; without one, depth only.

  So forward (blended) layers with the flag cast like the others: a BasicRabbids one solid unless it also alpha-tests, a SplashRabbids one solid or masked, without its noise. Of the flagged materials' layers, 2,016 BasicRabbids G-buffer layers cast solid and 393 alpha-tested, 119 forward BasicRabbids layers solid and 17 masked (glass jars, lamp glass, vending machine glass, eyes, hair cards), 13 SplashRabbids G-buffer layers with their own shader (the Nursery's party flags and covers with noise, flesh pendulums, T-shirts), 1 G-buffer SplashRabbids layer solid, and 61 forward SplashRabbids layers (crate and screen overlays, neon glass, sewer water and river foam, flames, lightning clouds) solid or masked (`zd_dump --check-materials`; `ZD_LIST_SHADOW_LAYERS=1` lists them).
- **Level and fade, every frame** (`0x506AC0`, from the camera position): with `d` the camera's distance to the light and `L` its `mf_ShadowLodDist` (`+0xC4`), `f = (2L − d) / L`. At `f ≥ 1` the fade `+0x98` is 1 and the level `+0x93` is `+0x92`; for `0 ≤ f < 1` the fade is `f` and the level one lower (unless it's 0); below 0 the fade is 0 and the light has no map (`+0x93 = −1`), which draws it unshadowed (`0x4AFD20`) and its shaft black. A level's map is 256 << level texels (`0x49D6C0`; twice that with `view+0x3D0`, which only the constructor writes, to 0). The crypt beam (`+0x92` = 1, `L` = 15) has a 512² map within 15 m and none beyond 30 m.
- **Camera**: the light's X, Z and Y axes as its rows (`0x506E10`), so it looks down the light's Y axis with its Z axis up; a square perspective of fov 2 × bigAlpha (`0xB63BA0`) from far / 100 to far (the raw `+0x1C`, not far').
- **Bias** (`0x4B4290` → `0x5A8770`, `shadowMap.fx` `vs_Main_ShadowMapDB`): `+0xD4` = `+0xD8` = `+0xAD` / 64 × tan(bigAlpha) / resolution, `+0xDC` = 1e-4. The casters move away from the light by `max(15 × +0xD4, 2e-5 × their view depth from the player's camera)` of their distance to it (`c9` = (`+0xD4` × 5 × 3, 0, 1, `+0xDC` × 0.2)), and draw with a slope-scaled depth bias of `+0xD8` (with hardware shadow maps, `view+0x1378`). Both are scaled by a per-draw factor (`0x5A6580`: the element's times the instance's; not traced). The lookups compare at their own depth, without a bias.
- **Lookups**: sampler state 13 (bilinear, clamp, compare; `0x484060`, when the device reports hardware shadow maps), so outside the map a lookup repeats its edge. The lighting (`USE_SHADOW_FORWARD`, flag `0x800000`, which all shipped shadowed spots have) takes `f_ShadowFilteringMediumDB`: four compared bilinear taps a texel apart on a 2 × 2 grid shifted by the pixel's parity (`f4_ShadowFetchConst` = (2/S, 0, −1/S, 0), `0x4B39B0`), averaged, then `lerp(1, shadow, +0x98)` (`c1.w`, `0x4AFD20`). The shaft takes one tap.
- **Distance blur** (`SHADOW_USE_DIST_ATTENUATION`, flag `0x10`): the tap grid widens with the lookup's w, `J += J × w × f4_LightPos.w` (the spot shadow blur `+0x9C`), and the fade becomes `+0x98 × distAtt^+0xA0`.
- **Projected texture** (`USE_SHADOW_MASK`, flag `0x400` with a first texture `+0xD4`; `0x4B5060` binds it to stage 9 with sampler state 1, bilinear clamp): the averaged shadow is multiplied by `mask.r × 2` read at the lookup's own UV, before the lerp by the fade (PC cache blob 126650: `avg × 0.5 × mask × 4`, neutral grey 0.5). Flag `0x400` without a texture changes nothing. It's part of the shadow term, so only a shadowed spot projects a texture, and the forward lighting (`forwardLighting.fxh`, the forward lights of transparent draws) has no spot shadows and no mask. The Ravens Flat disco lights project `disco_D.tex` (squares), the player's torch `FlashLight_DA.tex`.

The engine does all of this (SplashRabbids casters: `rabbids/SfxMat.metal` `ZOnly_vs_Main`; skinned casters, the run-time objects' skinned visuals with `0x400000` such as the first-person lower body when it's shown and the zombies' outfits, heads and hair: `vs_Main_ShadowMapDB_Skinning` and `_Mask_Skinning`, `USE_GEOM1`, with this frame's palettes, kept by their instance's volume, [visual.md](visual.md#skinned-meshes)) except the pools, the camera-dependent bias term (it only wins beyond ~200 m), the per-draw factor (1), SplashRabbids' skinned variant, `USE_ATLAS` (no shipped mask has a scale) and BasicRabbids' UV transform in the mask (the engine's BasicRabbids draws have no UV modifiers anywhere). It takes the instance bit 8 as always set, and draws the batch from the ordinary index buffer (the original binds the mesh's second one, `elem+0x34`), as each of its groups' ranges, which together are the batch's. (Until 2026-10-01 a run-time visual cast only its batch's first group: every group of a zombie's lower and upper body is in its mesh's batch (the subway Trader's lower body: skirt, shirt, skin; upper body: jacket, skin), so the legs and arms, the skin groups, were missing from every map: holes in a shadow that otherwise followed the pose; `ZD_SHADOW_DUMP` shows them.) Each map is drawn into its resolution's corner of a 1024² slice and the lookups clamp to that corner. Maps are redrawn when a light changes level or turns, when a caster's LOD level changes, and every frame when the scene has SplashRabbids casters (their clocks run) or a run-time object's visual casts, as the original always does. Every frame `Renderer::updateShadowCasters` collects each map's casters through the sectors from its light and redraws a map whose kept casters change; the items' culling threshold (`+0x11C`, `visMgr+0x2D4`) is set to 0 by the map's setup (`0x49D6C0`; no other writer traced), and the per-face frustum list (`+0x60`, `visMgr+0x230`, which overrides the frustum when set) isn't traced, so the map's own frustum is used. In the views checked (gas station, crypt, Ravens Flat disco room, Nursery) the frames come out the same as without it. Up to 8 projected textures a frame (`kMaxSpotMasks`). `ZD_SHADOW_DUMP=prefix[:text]` (with `--screenshot`) writes each spot shadow map the last frame had, of the lights whose object's name contains the text, as a grey image (`<prefix><light>_<slot>.png`: the depths stretched over the map's range, white where nothing was drawn).

## Volumetric shafts

A spot light with flags `0x240` (shadows and shaft) in the deferred list, with a shadow map, also draws a shaft (`lighting/lightShaft.fx`; gate in `0x4AEF60`, before the lights; draw `0x4C8510`): the `K3D_ShaftVisual` mesh (`0x4C6190`: 20 planes through the apex at x = −1..1, 20 at z = −1..1, 40 squares across the axis at y = 0.025..1, in light space with the axis +Y; normals from the triangles, `0x525D40`, decoded × 2 − 1 by the shader) scaled by the light's X and Z axes × tan(1.05 × bigAlpha) × 1.05 × far and its direction × 1.05 × far (`0x5063D0`). Each slice adds `shadow × |N·V| × distance attenuation × f4_Color` (PC cache blobs 57570 / 58546), with the slice normal through the inverse transpose of the world matrix (`mat_WIT`: `0x4C8510` uploads the world matrix transposed and its inverse, `0xB69630`, as is; the mesh is scaled unevenly, so the plain world matrix would tilt the normals toward the axis and dim the slices seen across the beam), the distance attenuation `saturate(d × −1/(far' − near) + far'/(far' − near))`, and `f4_Color` = colour × luminance × |multiplier| × the shadow distance fade (`+0x98`) × `f_ShaftIntensity` × 0.05. The shadow is one compared bilinear tap at the slice's own depth (`fFetchShadowMapLod`, no bias; `mat_LightProj` = world × the shadow camera × its texture matrix). The mesh reaches past the shadow map's frustum (1.05 × bigAlpha, and the pyramid's corners), where the clamp sampler repeats the map's edge. The slices are screen-blended (blend `0x10`: INVDESTCOLOR / ONE, `0x5AB610`) into a quarter-size A2R10G10B10 target cleared to black, depth-tested (LESSEQUAL, no writes; the depth mode's function enum is GL-ordered, `0x5BA9F0`) against a reduced depth buffer (`0x4C82F0`: `tech_ZBufResize` turns the G-buffer's view depth back into projected depth with the camera's `_33`, `_43`), no culling. The target is blurred (`0x4C80D0`: the mean of 3 taps at 0 and ±1.5 texels, horizontally into an A8R8G8B8 temp, then vertically; both passes step 1.5 / width, known-bugs.md #17), and a render instance appended after the transparent list's sort (`0x4C8DC0`, so it draws last) screen-blends it × 0.25 onto the packed scene (`0x4C7FA0`, `tech_MulConst`, blend `0x10`, no depth test): in real units `scene + shaft × (1 − scene / 4)`, before the post chain. The Front Swamp crypt's blue light from the grate is `LGT_natural_beam`'s shaft.

Two textures can change the variant: the light's first texture (`+0xD4`) is `samp_Attenuation`, projected over the light's frustum (`tex2Dproj`, `mat_ShapeProj` = world × the shadow camera × (0.5, −0.5) texture matrix), and its second (`+0xD8`) is `samp_ShaftMod`, whose red channel multiplies the shadow (blobs 845070 / 847714; with both textures 474970 / 474366). All four variants are in the PC cache. Of the 56 live shaft lights (107 `.lig` with flags `0x240`), the two Ravens Flat disco lights (`SPOT($7DD)`, `SPOT($7DD)_5`) have a shape texture, `disco_D.tex`, and the Nursery's `SPOT_9($E0)_0` a modulation texture, `VFX_Smoke_Fog_03_DA.tex` (among the others, ten baking-only Palace spots have `VFX_Smoke_Fog_05_DA.tex` and one has `light_shape_box_D.tex`).

**The modulation coordinates** are `UV0 × c24.y + UV1 × c24.x` (`f4_ModParam`: `mul r0.xy, c24.x, v3; mad o3.xy, v2, c24.y, r0`), with `f4_ModParam` = (clock × `f_ShaftSpeedModulator` (`+0x2C`), `f_ShaftScaleModulator` (`+0x28`) × 4) (`0x4C8510`). The two UV sets are in the shaft mesh (`0x4C6190`):
- UV1 is a scroll direction per slice, cycling through (2, 0), (−1, 2), (−1, −2) over the 20 + 20 planes and the 40 squares in order, so neighbouring slices drift three ways.
- UV0 is a fixed pattern per slice (a plane: apex (0.5, 0), middle (0.125, 0.5) and (0.375, 0.5), far end (0.25, 1) and (0.75, 1); a square of half-size a: 0.5 ∓ a/2 in both) plus a random walk: after each slice it moves by `(r × 2 − 1) × 0.025` in u and in v, r two consecutive entries of the engine's random table.
- The random table (`DAT_00DB9360`, 2,048 floats) is made once at start (`0xB75A30`, the last step of `0xB89390`, the first call of the early init `0x6073D0`) from a 17-bit generator whose state (`DAT_00D91CC0`) is 42 in `.data`: `s = (s × 0xF25 + 0x7385) & 0x1FFFF`, value `((s >> 8) ^ s) / 131071`. Nothing else writes the table, so it is the same on every run. Readers take the entry at a shared cursor (`DAT_00DBB360`, in `.bss`, so 0 at start; masked with `0x7FF`) and move it on: particles, the film grain, sounds, the shaft mesh and others. The mesh is built once, when the renderer starts (`0x484060`, from `0x4832C0`); the other readers run in game, so the cursor is presumably still 0 and the mesh reads entries 0 to 159 (not checked at run time). A device reset that rebuilt the mesh later would get other entries.
- The clock (`DAT_00D944C8`) advances by TIME's dt × 0.1 on each frame that draws a shaft, before the first one (the block that allocates `RenderTargetID_Shaft`), and loses 100 when it passes 100. Frames without a shaft (none in view with a shadow map) don't move it. At the wrap the scroll jumps by `100 × speed × UV1`; for the Nursery light (speed 0.5, scale 3) that is a whole number of texture repeats, so nothing shows. Its coordinates drift 0.1 per second along (2, 0).
- The sampler is the texture's own state (`0x4ACCB0`: the GPU texture's `+0x54`, not traced); the coordinates run far outside 0..1, so it has to wrap.

The engine: `lighting/lightShaft.metal` (`ZD_NO_SHAFTS=1` switches them off), with the shape texture (sampled with clamp; the original uses the texture's own sampler state). The disco lights' shape and projected texture are the same `disco_D.tex`: the slices only pass light through its squares, which is what makes the dotted rays. The globe the lights sit in doesn't cast (Spot shadow maps, Casters), so the rays leave it as in retail. The modulation is done as above, with the table and generator in `core/random.h` and the mesh's UV sets from `buildShaftMesh`, taking the cursor as 0; the texture is sampled with wrap. The engine has no view culling of the deferred list, so its shaft clock runs on every frame that draws any shaft with a shadow map; `--screenshot`'s run-up doesn't draw, so a screenshot's clock only counts its `--frames`. Modulated, the Nursery light's beams (`--wog MBrkLnNur_TopoNIGHT --camera 44,203,-13.5,-20,8`) take about 0.68 of their unmodulated brightness, the smoke texture's mean red, broken into drifting patches. Shafts of box lights (type 5) aren't drawn.

What dims a shaft is mostly its shadow map. In the crypt, `Swamp_Sewer_lightCach` (a concrete slab with a hole the size of the grate, invisible from inside) is a caster: without it the shaft buffer at the grate view is 5.7× brighter and the whole crypt fills with haze. That was first measured in the Topo group `MBukPaBFS_TopoNIGHT`, which has no sector world. In the mission state `M04M05_FrontSwamptoFrontGates`, the crypt camera (`--camera -89.737,-45.829,-1.144,311.6,-3.6`) sits in `SwampTunnelRoom02` (14), whose portals lead only to 10 and 13. Starting the shadow map's sector traversal from that *player* sector, as the engine previously did, dropped the slab and the outdoor art from `LGT_natural_beam`'s map; the shaft filled the room. The light-camera traversal puts the slab back. The light is outside the sector boxes, so `0x47E0A0` visits every sector with the shadow frustum; the engine now does the same rather than keeping off-frustum casters. This state also loads `MBukPaOut_A_Topo_LA`, whose military containers and camouflage nets sit above the grate and cast into the beam. Thus the corrected shaft is very dim at this camera. The adjacent `M04M05_FrontSwamptoFrontSwampSAS2` state omits that Front Gates art, and the same camera shows distinct rays through the grate. The game's loading manager changes states at door zones and unloads worlds absent from the new state's keep list ([../levels.md](../levels.md#streaming-rooms-behind-doors)); play mode now streams these states, while an inspection render shows the selected state's slot-0 worlds. Both states have regression views. The same wrong player-sector start dropped Ravens Flat's apartment wall from the two disco lights' maps when the player stood outside (`--camera 112.160,22.437,6.271,68.9,23.4`), so their projected squares and shafts escaped the wall. The disco globe itself has no caster pass and remains noncasting. Where a light's frustum has no casters at all, every slice is lit: in the Front Underground sewer, `spot_projection($7DD)_0` (0.8 rad cone, 2.6 ×) sits above a ceiling slab that ends at y = 49.1, and the part of its pyramid beyond it, in unmodelled space, shows through an opening as a bright triangle.

## The sun (type 9)

A sun is a directional light over the whole screen, with cascaded shadows. Eleven `.lig` files are suns, three of them live; only `SUN_Thunder.lig` (`5F10BEE1`, Front Gates) ever renders: `VFX_SunMenu.lig` (`09_Test_Menu.wor`) and the gas station's `SUN_0.lig` (`6804E754`, `BrkLnGS_Topo_A_LGT_Day.wor`) have modifier header flags `0x1` without the render bit `0x4`, so they never register (Lights of run-time objects), and nothing renders them. `SUN_Thunder`'s object (`5F10BC89`) isn't rendered from load either: the thunder script renders it during a strike and drives its multiplier ([../gameplay/weather.md](../gameplay/weather.md) 6). [V exe, data]

**The type data** (`pt_Sun`, `0x507600` case 9, version 35): `+4` f_MaxShadowDist, `+8` f_CascadeFactor, then the bytes `+2` (the shadow past the last cascade × 255), `+0` (the cascades, at most 4), `+1` (how many of them are redrawn every frame, at most 4), `+3` (1: a sun without cascades), t_SunVolumMin/Max (`+0x10`, `+0x1C`), f_ThresholdFarCulling (`+0xC`), and four floats each of f_ShwBiasBaseVP, f_ShwBiasSlopeVP, f_ShwBiasDistVP, f_CascadeVP (`+0x28`, `+0x38`, `+0x48`, `+0x58`). `SUN_Thunder`: 300 m, 0.333, 255, 4 cascades, 4 every frame, mode 0, volume ±500 × ±500 × ±200, 1, every factor 1; colour (76, 88, 102), multiplier 0, flags `0x02800043` (enabled, flag 2, shadows, `0x800000`, no AO), render mask `0x4000`, light mask 1, `+0xAD` 32, `+0x94` 2. Its object's Y axis, the direction the light travels, is (0.811, 0.434, −0.392).

**The view's sun.** As the view collects its lights (`0x4A93C0` → `0x505630`: a list's render mask, the luminance test `0x506EB0`, its sectors), each light's add (`0x505A40`, vtable `0xC6E900`) makes a sun the view's (`DAT_00D93F54 + 0x2E90`) when the view has none yet or its sun lacks flag `0x2`. The deferred loop (`0x4AEF60`) draws a type-9 light only when it's the view's (case 9 → `0x4B0330`); the forward list's sun constants come from the same pointer (below). The settings' own sun block (`+0x574..+0x5FC`, defaults `0x489A00`, blended by `0x489180`) would replace the light's type data while settings group `0x40000` and its `+0x5FC` bit 1 are set (`0x49DA40`, `0x4B5230`), but no settings file carries it: `0x48A200` never reads it, so the bit stays 0.

**The light pass** (`0x4B0330`, `deferredLight.fx` `tech_SunLight2D`): c0 = the light's `+0x30` (its Y axis, not normalised) in view space, c1 = colour (bytes / 255; `0x5B0720` would raise it to a power with device flag `0x80`, never set on PC) × |multiplier| (× the world light factor with flag 8), blend 5, or 6 (subtractive) for a negative multiplier. `ps_Main_SunLight2D`: `saturate(N · −L)` diffuse and `saturate(−L · reflect(V, N))^power` specular through `ComputeLightingOutput`, without attenuation, × the shadow mask (`samp_ShadowAttenuation`) with `LIGHT_EMIT_SHADOWS`. The PC cache has four variants (file 10, technique 3): none, `USE_DIFFUSE USE_SELFILLUM USE_SPECULAR`, that with `LIGHT_EMIT_SHADOWS`, and that with `USE_AMBIANT_OCCLUSION` (`USE_RGB10A2` in all). It's one of the light loop's quads, after the AO apply. Before it, `0x4B0710`: when the light's view-space z is below −0.70710677 (the camera looks towards the light) and `+0x3E0` is 0, `tech_SunStencil` marks the pixels with `N · −L ≥ 0` (`clip`) and only they are lit; otherwise `0x5192A0` marks the whole screen (no `EXCLUDE_LIGHTMAPPED_OBJECTS`: flag `0x8000000` doesn't apply to a sun).

**The shadow buffer.** One buffer serves the suns (`0x49CD70` → `0x49C210` type 3: 512 × 2048 depth, four 512² viewports stacked down it at y = 0, 512, 1024, 1536; `0x4A0500` hands it to the view's sun). With the light's flag `0x40`, `0x4B3F30` (before the scene, with the spot maps) has `0x49D670` → `0x49DA40` place the cascades from the view's camera (`DAT_00D93F54 + 0x40`, its rows X, −Z, Y; camera `+0x84` the vertical field of view, `+0x118` the near plane) and `0x4B3A90` draw them:
- The slices: the frustum's four corners at f_MaxShadowDist and their points at the near plane (the fraction near / f_MaxShadowDist, clamped); the splits are 1 at the far end and each earlier one f_CascadeFactor × f_CascadeVP[k] × the next (k = 0 for the last but one), 0 at the near plane: for `SUN_Thunder` 0, 0.037, 0.111, 0.333, 1 (0.03, 11, 33, 100 and 300 m from the camera, along the frustum).
- The light's view: rows X, Z, Y and its position (`0x506E10`, inverted), so depth runs along the Y axis. Each cascade (its record at `+0x5C`, 0x140 bytes) is an orthographic box (`0xB63A40`): square, 1.1 × the longer of its slice's diagonals |P4 − P3| and |P4 − P7| (P0..3 the near quad, P4..7 the far one), its centre the eight corners' x and y middle snapped down to its texels (truncated, one less below zero), its depth range the light volume's centre z ± its half-diagonal (±735 m for `SUN_Thunder`).
- Redrawn cascades (`+0x6C`): the first min(`+1`, n) − 1 every frame, and one of the rest in turn (`DAT_00C6B084`: 0, 1, 0, 2, 0, 1, 0, 3...); all of them the first frame after the buffer is made (`0x49C700` sets its `0x80000`). Each redrawn viewport is cleared to depth 1 and drawn (`0x4B4570` → `0x4B4720`) with the spot maps' casters, collected with the cascade's view (`0x4B4150`: visibility flags `0x11`, the start at the light's position, view `+0x358` 100000) and two culls not mirrored: the cascade's hull planes (`+0x60`, `0xB72F10` / `0xB72650`) and a least object view distance (`+0x11C`, (split[i+1] − split[i]) × f_ThresholdFarCulling × f_MaxShadowDist, `0x4A2230`).
- The bias (`0x4B4290`'s block → `0x5A8770`, `shadowMap.fx` `vs_Main_ShadowMapDB` with c9.yz = 1, 0, the ortho bias): with t = cascade 0's larger extent / 512 × (`+0xAD` / 64)² (`0x4A0330`; 0.25 for `SUN_Thunder`), `+0xD4` = f_ShwBiasBaseVP[i] × t, `+0xD8` = f_ShwBiasSlopeVP[i] × t, `+0xDC` = f_ShwBiasDistVP[i] × 0.02. A caster moves along the light's direction by max(`+0xD4` × 5, its view depth from the player's camera × `+0xDC` × 0.2) and draws with a slope-scaled depth bias of `+0xD8` × 500 (each × the per-draw factor, taken as 1).

**The shadow mask** (`0x4AFB60` → `0x4B5550`, into the view's `RenderTargetID_DS2LightingShadow`, made by `0x4AEF60` at the view's size while it has a sun): `shadowFiltering.fx` `tech_SunShadow_FilteringMediumDB`, the only sun filter cached (file 14, technique 9, no defines: four viewports, no `ENABLE_CASCADED_VIEWPORT_FADE`, no VSM, no `SUN_SHADOW_NEW_CASCADES`). Its constants (`0x4B3BF0`, c152): f44_ToLightSpace (the view inverse × the light's view, its depth row scaled to 0..1, `0x49DA40`'s end), per cascade the ortho box's scale and offset into the atlas (`+0x10C..+0x118`), f4_VPValidMad = (−6.6667 (1 + 4/512), −26.667 (1 + 4/2048), 3.3333, `+2` / 255), f4_VPOffset12/34 = −(each viewport's centre), and the jitter: the Rabbids project (`DAT_00D935F8` = 1, `0x4628E0`) zeroes JitteringConst1, so the four compared taps sit at (x, y), (x − 1/512, y), (x, y − 1/2048) and (x − 1/512, y − 1/2048). `ComputeSunLightPos4` takes the first viewport whose valid area holds the point (its test is 1 within 0.347 of the centre across, of the viewport's 0.5, and 0.087 down, of its 0.125, and falls to 0 just inside its edge), and past the last one's core lerps the shadow to `+2` / 255 by that test. The original draws the mask at a quarter of the size first (`0x4B4BA0`: "Sun mini shadow"), finds its edges (`tech_SunLR_Edge`, `tech_SunLR_Stencil`) and draws the full-size filter only there, copying the small one elsewhere (`tech_SunLR_Copy`); without `0x20000` (the stencil quad), that is.

**Forward draws.** `0x4D0300` sets `USE_SUN` on a forward draw when the view has a sun sharing a bit of the draw's light mask, and `USE_SUN_SHADOW` (the mask's alpha, `ShadowBufferRead_proj`) when it casts shadows; `0x4CF530` sets `ps_GlobalLighting`'s f4_SunColor (colour × multiplier, signed, × the light factor with flag 8) and f4_SunDir (−Y). The transparency list (`0x4C96C0`) calls it with 1, which gives the colour only when the light's `+0x10` has `0x8000` (the render mask's forward-list bit, the one `0x4A93C0` tests for the forward list); `SUN_Thunder` is in the deferred list only, so the transparent draws get no sun from it. Audited 2026-11-10 [V code, I the last point]: `0x4D0300(item, layer, lightMaskByte)` sets `USE_SUN` when `lightMaskByte & sun+0xAC` (the sun's light mask, `+0xAC`) is non-zero and `USE_SUN_SHADOW` when the sun's flags (`+0xA4`) have `0x40`, whatever the sun's render mask; with `0x4CF530(1)` leaving the constants at zero (colour 0, direction (1, 0, 0)) for a sun that isn't in the forward list, the permutation is compiled in and adds nothing. The three callers of `0x4CF530(0)` (`0x4BCD00`, `0x4BD9C0`, `0x4C94B0`) are the begin methods (vtable slot `+0x18`) of three pass classes (vtables `0xC6BA14`, whose begin is the G-buffer list's, `0xC6BAD0` and `0xC6C0A8`, the flag-`0x1000` pass); each ORs the light, sun and sun-shadow permutation bits (`0x4D0300`'s `DAT_00D93EA8`.. `DAT_00D93F04` words) into the pass context's masks `+0x240`..`+0x254` stored complemented, which reads as the pass forbidding those bits [I], so the sun colour they set is never used. So for the shipped sun (`SUN_Thunder`: deferred only) the forward draws are lit exactly as the engine does (no sun), and the forward path would only matter for a sun with render mask `0x8000`, which no shipped light has.

The engine (`render/metal/sun.mm`): the scene's suns (rendered from load) and the registered light items' suns are collected every frame whatever their multiplier at load, and the view's sun is picked as `0x505A40` does (scene suns first [I]); its four cascades are placed and drawn into a 512 × 2048 depth atlas (`lighting/shadowMap.metal` with the ortho bias), the mask is drawn at full size everywhere (`lighting/shadowFiltering.metal`, 8 bits [I]), and the lighting adds the sun to every pixel (`lighting/deferredLight.metal` `sunLight`, with the stencil quad's restriction). Not mirrored (deviations.md T190): the mask's quarter-size pass, the cascades' hull planes and size threshold, the forward `USE_SUN` path, suns in environment captures, `pt_Sun +3` = 1, and the first frame after the buffer is handed out (`0x4B4950` returns 0 then, so the original's light pass reads a mask nothing drew that frame). Renders: `thunder_strike` (frame 156, the strike's peak, multiplier 8.87) and `thunder_after` (frame 200).

## Environment lights

Types 6 (box), 7 (spheric) and 8 (infinite) add a cubemap: along the normal for the diffuse and along the reflected view vector for the specular. The type data (`0x507160`, after the type's own fields; offsets in the type data):

| Offset | Field | Use |
|---|---|---|
| `+0x28` | cubemap `.tex` (version > `0x19`) | 0: captured at run time (below) |
| `+0x00` | twist | the diffuse normal bends towards the light's centre by it (types 6, 7) |
| `+0x14` | `vec3 t_OffsetRendering` | the capture's position is the light's plus this (world axes) |
| `+0x20` | distance | the capture's object distance (view `+0x358`) |
| `+0x24` | colour (bytes R, G, B, A) | the capture's background (view `+0x290`, what FillHole writes) |
| `+0x04`, `+0x08`, `+0x0C`, `+0x10` | filter, contrast, contrast pivot, saturation (version > 5) | the capture's blur and colour (below) |

The engine's names: `k3d::EnvData`. Shipped: 207 box, 5 spheric and 1 infinite light. Live: 200 box (41 without a cubemap, most of them in the SAS rooms between areas), 2 spheric (`ENVLIGHT($E6D)`, `ENVLIGHT($E6D)_10`, in `MBukPaBH_M15_ChaseTheDoc_LD`, both without a cubemap and parked at (177, 0, 2), in empty space: presumably moved by the mission) and the infinite `ENVLIGHT($7DD)` of the Ravens Flat lights world (no cubemap, flags `0x01800001`: specular only). The three `env_light_reflect_*` spheric lights are baking-only or disabled.

**The frame's list** (`0x4B13C0` at the start of the scene's render `0x47FD00`, `0x4B1980`): the view's deferred lights (render mask `0x4000`) of types 6 to 8 with `+0x91` ≠ 1, in list order, at most **ten**. They're drawn before the other deferred lights (`0x4AEF60`), after the albedo × precomputed-lighting multiply, each with its type's function, when `0x505850` finds a cubemap: the `.tex`, or a capture that's still valid. Only when renderer `+0x3034` is set (`(view +0x278 & 0x48) == 0`, `0x484EA0`); a capture clears it while it draws.

**Constants** (`vs_Main_Quad` + the pixel shader; all in view space, the engine uses world space):
- Box (`0x4B1490`, `PS_BoxEnv`, 9 registers): the box's inverse rotation scaled by `f4_LightBoxAtt` = far / (near' − far) per axis (near' = min(near, far − 0.001)), `f4_LightBoxAtt.w` = twist, `f4_ViewBoxCenter` = (the light's view position, the world's `+0xC0`), `f44_ViewInv`. Attenuation `min over axes of saturate(−|d| − f4_LightBoxAtt)`: 1 inside near, 0 at far. Drawn over the box's screen rectangle (`0x4ACEF0`) through a stencil volume, blend state 5 (One / One).
- Spheric (`0x4B30E0`, `PS_SphericEnv`, 6 registers): `f4_LightPos` = (view position, 1), `f4_LightInfo` = (−1 / (far² − near'²), far² / (far² − near'²), twist, the world's `+0xC0`) with near' = min(near, far − 0.001), then `f44_ViewInv`. Attenuation `saturate(d² × x + y)` on the squared distance. Drawn over the screen rectangle of the sphere of 1.05 × far (`0x4AE200`) through the sphere mesh's stencil volume (`0x5061A0`, `0x519420`), blend state 5.
- Infinite (`0x4B1AB0`, `PS_InfiniEnv`, 5 registers): `f4_LightInfo` = (0, 0, twist, the world's `+0xC0`), then `f44_ViewInv`. No attenuation and no twist. A full-screen quad (stencil `0x5192A0`), blend state `0x1A` (One / One, RGB only), skipped when the light has neither diffuse nor specular (flags `0x1080000`).

**Shading** (PC cache, `deferredlight.fx` techniques 4, 5, 6; the spheric has one variant, the full one; the infinite also a specular-only one; the box four): diffuse = `texCUBElod(cube, twisted normal, 4) × attenuation × albedo × 2`, specular = `texCUBElod(cube, reflect(viewPos, N), lightParam.a × 4) × attenuation × lightParam.b (cube intensity) × lightParam.r (specular intensity)`, the attenuation already × `f4_LightInfo.w` / `f4_ViewBoxCenter.w`. Nothing packs the result (`× 0.25`): the cubemaps hold light-buffer units, so in real units a cube value v adds 4v.

**Forward** (`0x4CF280`, `0x4CEA10`): the forward picker takes types 6 and 8 for the two BOX_ENV slots (not 7), then drops those without a cubemap; an infinite light clears the others and becomes the only one (BOX_ENV1 alone: `BOX_ENV_INFINITE`). No shipped infinite light is in the forward list, and the PC cache has no BOX_ENV1-only variant, so the engine leaves infinite lights out of the forward pass.

### Captured cubemaps

An environment light without a cubemap gets one drawn at run time (`0x4B1980` lists them, `0x4B13C0` draws them):

1. **The cube** (`0x4B2C90`, `0x4C4310`): one of a pool of ten `RenderTargetID_EnvLightCubeTexture` (A8R8G8B8, 128², five levels), the least recently used (`+0x10`, the frame it was last listed, `0x4C41B0`). Handing it over bumps its serial (`+8`); a light keeps its cube while its copy of the serial (`+0x34`) still matches, so a capture is redrawn only when its cube was taken by another light (or its `+0xC` or the global `DAT_00d94478` is set: no writer found).
2. **The capture view** (`0x4B2C90`): the light's position + `t_OffsetRendering`, a 90° square projection (`0xB63BA0`) between the camera's clip planes (camera `+0x118`, `+0x11C`), 128² viewport, the view's background colour = `+0x24` (`0x476F20` → view `+0x290`) and its object distance (`+0x358`) = `+0x20`, renderer `+0x3034` = 0 (no environment lights). The object distance culls in the view's collection (`0x47E0A0`, `0x4A5B70`): an object is left out when its box is entirely beyond min(`+0x358`, far − near) × 1.05 along the view axis (the main view's `+0x358` is the settings' `+0xE4`, 100000 in every block but one scripted modifier, so in practice only captures use it; Camera clip planes).
3. **The faces** (`0x4B2ED0`): for each face, the face's view matrix (`0x4B1170`: D3D's cube faces, +X, −X, +Y, −Y, +Z, −Z, with up +Y, +Y, −Z, +Z, +Y, +Y in the game's Z-up world axes) and the whole scene render `0x47FD00` into mip 0 of `RenderTargetID_EnvLight` (A2R10G10B10, K3D format `0xF`, `0x5BAA60`): the G-buffer, lights, fog, skies and the transparency list, without the post chain (`0x4802C0` runs that after `0x47FD00`). So a face holds the lit scene in packed light-buffer units (colour / 4).
4. **The levels** (`0x4B1CC0`, `environmentLight.fx` in the PC cache): levels 1 to 4 (64 down to 8) are blurred from the level above with `tech_EnvFilter`: the texel's direction plus 5 × 6 taps shifted along the world axes by `f4_Offset.x` × i / 2 (i = 0..4), `f4_Offset.x` = 2^level × 0.02 × filter (`+0x04`), divided by 31. Then every level goes into the pool cube with `tech_EnvCopy`: `c × contrast + offset`, then saturation about the mean `dot(c, 1/3)`, then × `f4_EnvColor`; the texels of each face's border are redrawn with `tech_EnvBlend2` (one-texel strips along the edges: the texel and its mirror image across the plane between the two faces, normal `normalize(±axis − forward)`) and the corners with `tech_EnvBlend3` (two mirror images), which average across the seams. `f4_ContSat` = (1 + contrast `+0x08`, −pivot `+0x0C` × contrast, 1 + saturation `+0x10`), `f4_EnvColor` = colour × multiplier (`0xB60270`, not its absolute value) × 4 when the light buffer is packed (view `+0x268` and not `+0x3E0`, as for `USE_RGB10A2`).

So a captured surface of real radiance R gives the cube min(1, R × colour × multiplier), and the lighting shaders add 4× that: a white light with multiplier 1 reflects 4R where R ≤ 1. The baked cubemaps don't use the light's colour or multiplier at all.

The engine does all of this (`Renderer::prepareEnvLights`, `captureEnvLight`, `lighting/environmentLight.metal`, `zd/lighting/environmentLight.metal`): the capture renders its faces with the engine's scene pass into 128² targets, packs them (the engine's camera is right-handed, so its face images are mirrored left to right before the pack), filters and copies them; captures happen the first frame a light is listed and stay until the pool hands the cube on. `ZD_NO_ENV_CAPTURE=1` switches captures off; `ZD_ENV_DUMP=prefix` writes each captured cube's levels (faces +X −X +Y −Y +Z −Z) to `<prefix><light>.png`. The view's collection (which lights reach the view) goes through the sectors ([world.md](world.md#sectors): a light shows when its object's sector is reached and its volume is inside the volume it was reached through; the capture faces are views of their own, `0x4B2ED0` keeping sectors on), then the engine tests each light's volume (box: the sphere around its outer box; spheric: the far sphere; infinite: always) against the frustum, in scene order, like the forward list; the game's order (sector by sector) isn't mirrored. At the Nursery exterior (`--wog MBrkLnNur_TopoNIGHT --camera -152.8,234.7,-0.1,306,-13`) the sectors leave the building's environment lights out (the camera's `SCT_Box_WasteGround` doesn't reach its rooms), so `LGT_rfl_($1E0)_3` stays in the list of ten and the container and car keep their reflections; without sectors (`ZD_NO_SECTORS=1`) the interior lights come first and push it out. The distance cull tests the draws' bounding spheres instead of their boxes, and doesn't apply to particles or skies. The viewer torch isn't in captures. The effect is subtle where it shows: all shipped captured lights but the two parked spheric ones are specular only (flag `0x1000000`), so only materials with a cube specular intensity reflect them (the Ravens Flat disco globe, metal beams).

## Fog and smog

The settings block's `0x47A650` sub-block (settings `+0xFC..+0x124`, group `0x4`, version 7 everywhere):

| Offset | Field | Default |
|---|---|---|
| `+0xFC` | flags: 1 fog, `0x20` smog, `0x40000000` smog debug | `0x20` |
| `+0x100` | fog colour, bytes R, G, B, A (no gamma) | 128, 128, 128 |
| `+0x108` | fog density k | 0 |
| `+0x10C` | max fog m | 0 |
| `+0x104` | second colour (no PC reader found) | 128, 128, 128 |
| `+0x110`, `+0x114` | smog density, power | 10, 1 |
| `+0x118`, `+0x11C` | smog texture scale | 0.1, 0.1 |
| `+0x120` | smog texture | none |

**Fog** (on with flag 1; where it sits in the frame: [render_order.md](render_order.md)): one fullscreen pass, `0x4C3550` drawing `core/fog.fx tech_Fog_Smog`, after the deferred lights and before the transparent draws and the post chain, over the pixels with G-buffer geometry (a stencil bit; which passes set it isn't verified, so whether the sky gets fog isn't either). With `Z` the view depth in metres (the G-buffer normal target's `.w`) and `d = log2(1 − k·1e-4)` (`0x4BE4B0`, PS c211/c212): the transmission `T = saturate(max(exp2(Z·d), 1 − m))`, and the scene becomes `scene·T + fogColour·(1 − T)` (the shader writes the colour × 0.25 into the packed buffer with blend InvSrcAlpha / SrcAlpha). k = 100 is 1% per metre: half fog at about 69 m. Transparent materials get `USE_FOG` and apply the same maths themselves, before packing (`ComputeForwardFogAndSmog`; Z is clip z or w by material). The group blends like the others, with the fog's values fading from 0 on a side where it's off.

Fog is rare: 17 `.rdp` switch it on and only 8 claim the group, several of them script-driven (`BuckinghamInterior`, `RDP_FrontGates`, `rdp_shelter`, a few `_LA` modifiers); no worlds do. The Safe House has it off everywhere: its haze is the bloom depth fog (postprocess.md).

**Smog**: closed meshes with the `K3D_material_SmogRabbids` material are drawn with `smog.fx tech_3D` into a full-size A16B16G16R16F `smogBuffer` (the depth span inside the volume), then a fullscreen `tech_2D` pass applies `1 / (1 + (thickness · density · 0.1)^power)` with the fog colour. Only 2 materials use it, in 3 worlds (`MBrkLnSMin_Topo_VFX_Interior`: the cold room smoke, a 1.2 m layer over the floor at (197.7, 187.6); `MBukPaOut_A_Topo_VFX`: `VFX_Smog02`, parked at z −64.5, so presumably moved by a script; `BrkLnGS_Topo_A_VFX_DayRain`).

`K3D_material_SmogRabbids` (loader `0x4FD000`, defaults `0x4FCCC0`): u32 version, flags (`+0x50`), [v ≠ 0] mode (`+0x54`: 1 `SMOG_NEGATIVE`, 2 `SMOG_SPRITE`), a density texture (`+0x58`, unused by `tech_3D`), 4 × f32 (`+0x60..+0x6C`, no reader found), f32 `+0x5C`, [v > 1] noise speed and intensity (`+0x78`, `+0x7C`, then 24 skipped bytes at v = 2), [v > 2] noise scale (`+0x80`). The compile (`0x4FCD90`) and per-frame update (`0x4FD470`) set VS c15, the near plane (the camera's forward axis through a point 1 cm past the near plane: vertices behind it are pulled onto it, so a volume around the camera still covers the screen), and c16 = (scale / 2π, speed × the material clock (wrapped at 1000 s), intensity, 0) for the vertical noise. The volumes draw with blend (max, max, max, add), no culling; each face writes (depth, −depth, −sign, sign × depth × `f4_Params.y`) with its depth clamped to the scene's, so alpha sums to the thickness in front of the scene (the far faces add, the near subtract). `f4_Params.y` is never set (known-bugs.md #14). The smog colour is the fog colour (`+0x100`), the density is sent × 0.1. Forward draws with the smog flag apply the same buffer themselves before packing (`applySmog`); the engine doesn't do that part yet.

The engine draws smog like this (`rabbids/smog.metal`, after the sky, which is after the fog pass: `0x47FD00` runs the fog `0x4862E0`, the sky pass, then the smog objects and `0x4BE060`, [render_order.md](render_order.md); "Smog Final" has no stencil test, as far as its depth-state call shows (mode 0, variant 0, `0x4AC8F0`, against the fog's variant 10) [I], so it covers the sky too): `ZD_SMOG_SCALE` sets the unknown thickness scale (default 1, which matches a retail capture of the cold room's doorway; 2 and more make a thick white carpet), `ZD_DEBUG_VIEW=9` shows the buffer's thickness (a negative sum in red). The face sign comes from `VFACE`: D3D's front faces are the near ones. Metal's `front_facing` is the opposite for this data (as for culling), and taking it as is made every thickness negative, so no smog showed at all until that was fixed.

The engine does the fog pass and the transparent materials' fog. `ZD_FOG=density,max` forces fog on for testing.

## SH probe cloud (type 12)

The point cloud's influence block (version ≥ 9, the only one shipped) holds:

```
u8, u32 probe count, per probe: vec3 probe.m_pos, u32, 16 × f32 (c0, c1, c2, c3: RGBA each, as PS_SHData)
u32 tetrahedron count, f32 m_shTetraDets[count], u16 probe index[count][4]
u32 n, u16 tetrahedron list[n]
u16 cells X, u16 cells Y, vec2 grid min, vec2 grid max, u16 tetrahedra per cell[X × Y]   (row-major in Y; cells take consecutive runs of the list)
```

All 52 clouds parse exactly, 20,175 probes in total. Safe House: 403 probes, 2,334 tetrahedra, a 64 × 64 grid.

A probe's SH are evaluated by `precompLighting.fxh` as `saturate(c0 + n.x·c1 + n.y·c2 + n.z·c3)` with the world normal. Only **dynamic** objects take them. The geometric visual's per-frame update (`0x529FF0`) calls `0x4D04E0` for an unlightmapped render instance whose visual instance has `+0x70` ≥ 3; this is independent of whether the level has a cloud. `0x63F550` copies that byte from the object's `mu8_DynamicState` (`obj+0x4D`: 1–4 kept, anything else 0). 22,388 of the 26,431 objects with a visual are state 0, 4,017 state 3, 25 state 4 and 1 state 1. A static object without a lightmap therefore gets the ambient term alone (`precomp = ambient / 4 + self-illumination`, × 4 for forward draws). The PC shader cache agrees: none of the cached SplashRabbids variants of the swamp and river surfaces' define set has `USE_SH`, while variants with `USE_LIGHTMAP` do exist. `0x4D04E0` samples at the position held by the visual instance's `+0xB0` skin binding (the skeleton's Hips) when it has one, else at its bounding sphere's centre, which is the box centre (`0xB66420`).

**Cloud selection and tetrahedra** (`0x4D0570` → `0x4CF790` → `0x4CF8D0`, verified against `ZOMBI.exe`): each active point-cloud light is tried in registration order. The point must be inside its oriented influence box (`0xB72310`, half-size from its `.lig`; `0x506800` case 12 gives that box), have a valid index in its 64 × 64 XY grid and be inside one of that cell's tetrahedra. The first containing tetrahedron supplies a barycentric blend of its four probes. A miss returns no new SH sample; there is **no nearest-probe fallback**. `0x4D04E0` still ORs `USE_SH` into the render instance's `+0xA0/+0xA4` defines after the lookup, hit or miss. The SH block selected by the offset at render instance `+0x68` is 0x50 zero bytes with cached tetrahedron `-1` when the instance is created (`0x5ADC90` → `0x5AE200`); a miss leaves its last hit's coefficients intact. `0x529FF0` skips a repeated lookup when the block's `+0x44` frame stamp matches and the visual instance's `+0xC` flag `0x80000` is clear; otherwise it invalidates the cached tetrahedron on a new frame, and calls `0x4D04E0` when `param_3` and the render instance's `+0x54` update stamp allow it. A hit clears `0x80000` and stamps the SH block (`0x4D0570`); a miss does neither. `0x4CF1A0` can clear `USE_SH` while copying an SH block whose cached tetrahedron is `-1`, but its observed caller `0x5381E0` copies after a successful lookup, so the ordinary `0x529FF0` miss never clears it. The engine had kept only the first cloud in a loaded world group and used its nearest probe outside its tetrahedra. `M08_RavensFlatSASStoRavensFlat` loads both the stairwell cloud (`pointcloud.lig`, grid x 92.20–106.10, y 42.58–54.57) and the exterior cloud (`Pointcloud_RF.lig`, x 81.70–140.30, y −5.15–85.12). At (112.16, 22.44, 4.7) the first grid cannot supply SH; its nearest probe has c0 RGB (0, 0, 0). The exterior cloud's tetrahedron 3265 gives c0 about (0.012, 0.012, 0.012). The scene and run-time visuals now use the same cloud search.

**First-person arms and weapon lighting.** `Puppet_HM_First.obj`, `ChGen_Cas_H_M_Reg_Arms01.obj` and `WPN_HandGunBrowningHP_PuppetFirst.obj` all have dynamic state 3 in the shipped data, so their unlightmapped visual draws take SH at the Hips binding when a tetrahedron contains it, plus the current render settings' ambient, and receive the same deferred lights as other opaque objects (`basic.fx` `GM_ps_Main`, `precompLighting.fxh`, `deferredLight.fx`; `0x529FF0`, `0x4AEF60`). Even on a miss, `USE_SH` remains set: the G-buffer's dynamic bit stays 1 so lights marked `EXCLUDE_LIGHTMAPPED_OBJECTS` can still reach the arms. The arms' `.vii` has no spot-shadow caster bit; its depth range changes visibility, not the depth read by deferred lighting ([visual.md](visual.md#the-first-person-body)). The torch's first-person omni fill is a separate light: 0.32 on low beam or 0.42 on high, warm colour, no specular, following the view and the world's light factor (The player's torch above; `PlayableActor` `0x100E36F0`, engine collection `0x4A93C0`). Dark arms where the selected cloud's SH is weak, or where no cloud contains the player and ambient is low, remain possible in retail.

**Render regression from `f1e8597`.** Of 78 cases, 64 were below the 300-pixel threshold. Fourteen changed: the two new Ravens Flat arm views and its disco room gain the proper exterior-cloud SH; Nursery's small propane cylinder, the Safe House play view's grid door, and the super zombies lose the old nearest-probe light on a miss. Eight Safe House views share a roughly 20–23k-pixel bloom-halo change around the same ceiling lamp. With bloom disabled, `bat_raised` has only 25 pixels more than 2 RGB levels apart; its precomputed-lighting debug view has 29. Temporarily restoring only the old probe sampler restored the entire original Safe House image. The changed SH propagates through the HDR/bloom chain; the lamp's lightmap was not changed. No torch or ambient constants were changed.

**Miss-path review from `3287e2a`.** The original's unconditional `USE_SH` setting and retained SH block are now mirrored for dynamic unlightmapped scene instances and run-time visuals, even with no clouds. The 78 previously present render cases have no pixels differing by more than 2 from `3287e2a`, including the propane cylinder (`nursery_decals`), grid door (`safehouse_play`) and super zombie (`zombie_super`): their earlier differences from `f1e8597` remain the removal of the nearest-probe fallback, not a new lighting change from this correction. The two new scene views show the player standing below all Ravens Flat tetrahedra and in `09_Test_Menu_CINE` (zero clouds). Their `ZD_DEBUG_VIEW=11` companions show the arms and pistol in red (the dynamic-only light mask) in both places while surrounding static geometry stays dark. SplashRabbids G-buffer sprites write their own dynamic bit regardless of their emitter's SH result (`SfxMat.metal`); mesh particles do not have an object's dynamic-state byte and retain their separate emitter-sampling path.

## World lighting and HDR settings

The world's section 1 starts with four editor views (`0x6151B0`, 84 bytes each at version ≥ 6: version, `camMatrix`, `isoZoom`, a float, `u32_Flags`, `u32_DrawGlobalMask`). The render settings follow (`0x48A200`); `0x480C60` applies them to the view:

| Field | Offset | Safe House | Use |
|---|---|---|---|
| version | | 23 | |
| 4 × `u8` | | | |
| `u32` colour | `+0x9C` | (94, 89, 86) | the background colour: the FillHole pass (below) writes it where nothing opaque was drawn (group `0x2`) |
| `u32` colour | `+0xA0` | (16, 16, 16) | **ambient**: `ps_GlobalLighting.f4_Ambient` (`0x476EE0`, `0x4CF530`) |
| `u32` colour | `+0xA4` | white | |
| `u8`, `f32`, `u32`, `u32` | `+0xA8 +0xAC +0xC0 +0xC4` | 0, 1.0, 1.0, white | `+0xAC` light factor (flag 8), `+0xC4` rim colour |
| 4 × `f32` | `+0xB0` | 1, 1, 1, 1 | the precomputed light's factor per lightmap group (version 0x15 on; above 1 read as 1 below version 0x17, `0x48A200`; 1 by default, `0x48A7A0`), group `0x2`: Precomputed-light groups below |
| sub-blocks | | | `0x489B10` (AO switch and contrast, group `0x8`; see below), `0x489DE0` (the camera block, v4: `+0xD4` far and `+0xD8` near clip planes, `+0xE0` and `+0xE4` object distances; group `0x10`, see Camera clip planes below), `0x47A650` (fog and smog, v7; see Fog below) |
| HDR block | `+0x124` | | `0x47A920`, below |

HDR block, in file order: `u32` version (6), floats at `+0x04 +0x08 +0x0C +0x14 +0x1C +0x24 [+0x18 +0x20 +0x28] +0x2C`, `vec4 t_BlueShiftVector` (0.47, 0.45, 0.43), `vec4 t_LuminanceVector` (0.2125, 0.7154, 0.0721), `vec4 t_GaussianVector` (3, 3, 3, 1.5), floats at `+0x9C +0x78 +0xA8 +0xA4 +0x74 +0x10 +0x30`, `vec4 t_LuminanceControl` (1, 1, 0, 0). `hdr_Rendering.fx` clamps the adapted luminance to `LUMINANCE_CONTROL.xy`, so in the Safe House exposure is fixed.

## Camera clip planes

The settings' camera block (`0x489DE0`, `+0xD4..+0xF8`, group `0x10`) is applied every frame before the scene is drawn (`0x4B5FB0`, from `0x4802C0` and `0x480100`):

| Offset | Default (`0x48A7A0`) | Use |
|---|---|---|
| `+0xD4` | 10000 | the camera's far clip plane (camera `+0x11C`, `0x4A0910`), only when > 0 |
| `+0xD8` (v > 2) | 0.05 | the near clip plane (camera `+0x118`), kept within [far × 5e-6, far × 0.999] |
| `+0xDC` (v > 3) | 1 | camera `+0x120` (`0x4A0C50`): render instances with draw flag `0x100` get `+0xBC` = 1 − min(0.05 × it, 0.999) unless their `.vii`'s `+0xAC` gives their own (`0x497E30`, `0x4D3E70`), which their draws set as the viewport's MaxZ (`0x5A24D0`): the first-person arms ([visual.md](visual.md#the-first-person-body)) |
| `+0xE0` | 100 | the objects' own view distances, in percent (view `+0x2F0`, `0x47C7B0`: `+0xE0` / 100, and for a perspective view (the projection copy's `_34`, `+0x24C`, not 0) × min(`_11`, `_22`) × 0.6553853; `0x47D820` caps an item's far distance at its `+0x64` × that, [View distances](visual.md#view-distances)) |
| `+0xE4` | 100000 | the view's object distance (view `+0x358`, `0x480C60` → `0x476EC0`): the collection leaves out what lies entirely beyond min(`+0x358`, far − near) × 1.05 along the view axis (`0x47E0A0`, `0x4A5B70`) |
| `+0xE8..+0xF8` | 0 | 0 in every block; no reader found |

The projection is D3D's perspective (`0x48C9F0` → `0xB63BA0`) between those planes. The group is copied whole from its winner, without blending (`0x6A6940`); a volume's composite claims it with the defaults (`0x6AC490` only fills the colour, fog, bloom and grade groups; the rest keep `0x48A7A0`'s values), so volumes can't change the camera. Of the 965 settings blocks, 958 have far 10000 and 955 near 0.05, and only four claim the group: `Culling.rdp` (far 1500, near 0.03, `+0xDC` 1.1, priority 100) in `_kit_RDP.wor`, which every mission state loads (`MAP_kit.wog` through the area's Common group) and whose world code applies it, so **in the game the camera is 0.03 to 1500 m** everywhere; `MBukPaOut_A_Topo_LD($90D).rdp` (far 300, near 0.3, `+0xE0` 20, `+0xE4` 80, priority 255), a script-driven FrontGates modifier; and `RDP_Scanner` / `RDP_BlueLight` (far 1500, near 0.03), script-driven, in `_kit_PC_weapons`.

What depends on the planes: the projection (and so what the far plane clips: skies included, drawn with the view's own matrices, `0x4D3B30`), the un-divided clip z that soft edges and forward fog read (clip z = (depth − near) × far / (far − near)), the smog near plane (`0x4FD470`, camera near + 1 cm) and the smog buffer's clear (0, −settings far, 0, 0; `0x4BE2E0`), the object distance, and the environment captures (Environment lights). Not the background: FillHole writes a depth of 10000 whatever the far plane (`tech_FillZPos` in the PC cache: `def c1, 0, 10000, 1, 0`).

The engine combines the group like the original and applies it every frame (`Renderer::encode`: `clipNear`, `clipFar`, `depthCull`); it loads the kit worlds' world modifiers (not their objects) with every scene (`wor::kitWorlds`, `k3d::buildScene`). `ZD_LOG_VIEW=1` logs the winner. Scripts run nowhere yet, so the FrontGates modifier never applies. Camera `+0x120`'s render-instance factor is done for the run-time objects' visuals (`render/metal/visual_items.mm`). The objects' own view distances (`0x47D820`, an item's `+0x64` × view `+0x2F0`, only when view flag 8) are done since 2026-11-11: [visual.md](visual.md#view-distances).

## Lightmaps

```
world ──► .mdf (modifier list; world reference with flags 0x10000001) ──► .lml (tag LML, "lightmap list")
          entry per visual instance: {u32 .vii key, u16 type (1), u16 width, u16 height, u16 0, u32 .tex key}
                                                                                              │
                                     .tex (TEX_ v19): m_colorScaleAndOffset[0] = RGB scale ◄──┘  offset = [1] (0 in shipped data)
                                       └─► .tdt pixels (usually DXT1)
```

- Lightmap textures are named `k<vii key>_<name>_LM.tex`: one lightmap per visual instance.
- **The lightmap's sampler** [V]: a render instance binds its lightmap to stage 9 with the view manager's sampler state at `+0x141C` (`0x5297C0`: `0x5ADFC0(9, lightmap, mgr+0x141C)`; the three RNM maps take stages 9 to 11 with `+0x1438`), made by `0x4823C0` from the state key {filter 4, address U 0, V 0, W 0}. `0x5BDA90` turns address code 0 into D3D clamp (1 wrap, 2 mirror, 3 mirror once, 4 border) and filter 4 into bilinear with the nearest mip. It is not the texture's own state (the `_LM.tex` files all say wrap, address bytes 1, 1; a texture's own is built by `0x54D430` from its bytes `+0x4E`/`+0x4F` and used for the other textures, `0x5A7E40`). So a lookup outside 0..1 takes the edge texel: the engine's `kLightmapSampler` (`lighting/precompLighting.h`) clamps in every lightmap lookup (BasicRabbids, BasicOpaque and the SplashRabbids that read it at their diffuse UVs, known-bugs.md #10). The filter stays the engine's single one (deviations.md T310).
- Safe House room: world `ADD0D640` (`_LGT`) → `MSafeHouseRo_Topo_LGT.mdf` → `MSafeHouse_Topo_LGT.lml` (key `ADD0D6CF`), 2,073 entries. The `.lml` starts with the 18-byte modifier header; the entry count is at +18 and 16-byte entries start at +22.
- Per-texture scale examples: wet floor sign (0.033, 0.026, 0.017), plywood wall (0.37, 0.29, 0.16).

`Shaders/lighting/precompLighting.fxh`, `USE_LIGHTMAP` path:

```hlsl
half4 Lightmap1 = tex2D(OPQ_samp_LightMap, uv2);          // sampler 9
precomp.rgb = Lightmap1.rgb * PS_LMScale.rgb + PS_LMOffset.rgb;
precomp.a   = Lightmap1.a;                                  // mask for dynamic shadows
```

**Which render instance takes its lightmap** (`0x5297C0`, when the geometric visual makes its render instance): the visual instance's lightmap (`+0xC0`, from its world's `.lml`) only when it isn't dynamic (`+0x70` < 3): `0x4D2360(0)` a plain one (type 1), else `(1)`–`(3)` the RNM set (type 3), handed to `0x5AE120` with the lightmapped flag, which `0x529FF0` reads as the render instance's `+0x58` bit 2 (then the lightmap group's data, vi `+0x10D`); a dynamic instance never takes one, and takes SH (`0x4D04E0`) instead. A skin binding doesn't enter into it (the Skin modifier's vt+0x40 and vt+0x34 give the palette and the matrix only): the hung zombie's rope, a skinned level visual the gamecode poses, keeps its lightmap (`GPE_cable_pendu_LM`, state 0), and the engine's run-time items of level visuals take the scene's `.lml` entry by `.vii` the same way (`render/metal/visual_items.mm`). The engine's scene draws take the same rule (`k3d/scene.cpp`, since 2026-10-08: the subway's gas tanks and M08's `buisson_0`, state 3 with a lightmap, take SH).

**Precomputed-light groups.** The render settings carry four factors (`+0xB0..+0xBC`), one per lightmap group, which blend and composite with the colours (group `0x2`: `0x6AA330`, the volumes' sum `0x6A98B0`, [postprocess.md](postprocess.md)). Each update of a visual (`0x529FF0`) gives its render instance (`+0xC0`) the factor of its group from the current view's settings (`0x480D30`): a lightmapped instance's group is its visual instance's `+0x10D` (a `u8`, read from version 0x27; every shipped `.vii` is version 40: 27,151 in group 0, 110 in 1, 65 in 2, 120 in 3), an SH one's the group of the cloud of its last hit (the SH block's `+0x40`, set by `0x4D0570` from the point cloud influence's `+0x39`, read from version 10; 0 before a hit), and a dynamic instance below state 3 keeps it unused. The draw's constants (`0x5AF630`) multiply by it the SH's four vectors (the instance's flag 4) or the lightmap's scale and offset, their RGB (flag 2); a texture projector's SH (`0x522550`, its group at `+0x150`) too, which its pixel shader doesn't read. 11 of the 479 `.rdp` files have factors other than 1: the castle's and the beach's group 2 at 0.75, the flashlight areas' at 0.6–0.75, the church arenas' groups 2 and 3 at 0, `MSafeHouse_Topo_LD`'s group 0 at 3 (script-driven). Events set them: **the Safe House is pitch dark before the generator** because `CineEVT_M01_LumOff`'s two parameter tracks set the room volume's (`rdp_MSafeHouseRo`) groups 0 and 3 to 0 (`MDF_Setf` params `0x6E` and `0x71`, `0x7AA910`; [video.md](video.md), Parameter tracks), which takes every lightmap of the room and its cloud's SH to black until `CineEVT_M01_GenOn`'s flicker brings them back to 1; only the live lights (the player's torch) light it. In the engine: `wor::RenderSettings::precompGroups`, `rdp::Modifier` (an object's block is its object's modifier too), `render/metal/view_settings.mm`, and each draw's `precompGroup` (`Renderer::Impl::precompFactor`, `scalePrecomp`) [I, T170].

The precomputed light is stored in RGB10A2 buffers divided by `MAX_RGB10A2_RANGE` (4, `postprocess/hdr.fxh`). That's why the SH path adds `f4_Ambient / MAX_RGB10A2_RANGE`: lightmap and SH values are in those packed units, and the real light is 4× larger.

The G-buffer's albedo alpha marks **`USE_SH`**, not merely the absence of a lightmap:
`rabbids/basic.fx` `GM_ps_Main` writes `data.dynamic = 1` only for that define. In the PC cache,
53 of the 172 BasicRabbids G-buffer pixel variants carry it. The deferred lights' dynamic-only
path excludes the others, including static geometry with neither SH nor a lightmap. The Metal
draw's `DrawUniforms.params.x` is the corresponding flag ([shader audit](shader-audit.md)).

## Screen-space ambient occlusion

This is separate from the per-material RGBAO texture. The render-settings sub-block
`0x489B10` loads a switch at `+0xC8` and contrast at `+0xCC` (defaults 0 and 0.55, `0x48A7A0`).
The view setter `0x480C60` copies them to the renderer's `+0x2E68` and `+0x2E6C`
(`0x486010`, `0x485FF0`). Group `0x8` decides which applied world modifier or volume supplies
them; its blend (`0x6A6940`, case 8) copies the target's `+0xC8..+0xD0` at once, without a
fade. In the shipped startup views the switch resolves off ([shader audit](shader-audit.md)).

**ZOMBI never computes the AO.** `0x4AEF60` calls the compute `0x51A6B0` only when the switch
is on **and** the project isn't "Rabbids" (`0x4AF1E9`: `*DAT_00D935F8 != 1`). `DAT_00D935F8`
lists the engine's two projects, "LyNGame" (0) and "Rabbids" (1) (`0x462700`, names
`0x469AF0` / `0x469BA0`); the start-up selects "Rabbids" when the command line names none
(`0x45B8EF`), and default.cfg's `ProjectID = RABBIDS` keeps it (`0x606760` resets to 0 only
without the key). The apply `0x51A570` has no such gate: with the switch on it draws
`tech_AmbientApply` (PC cache file 9, technique 8: `(1 − o)² × c1.x + c1.y`, c1 = (contrast,
1 − contrast)) over `+0x2EBC`, the AOResult target only `0x51A6B0` creates. Unset, the texture
bind (`0x4ACD10`) falls back to the device's `+0x5C`, `Internal/White` (`0x4818C0`, white from
`0xC5A5B0`), so o = 1 and the light buffer is multiplied by 1 − contrast everywhere
([known-bugs.md](../known-bugs.md) #80). The apply is drawn after the albedo × precomputed
lighting (`0x51B760`) and the environment lights, and before the other lights (`0x4AF3F9`,
ahead of the light loop at `0x4AF46F`), so only the baked and environment light darken.

Eight `.rdp` have the switch on. Five claim group `0x8`, none applied at start:
`MBrkLnCh_Topo_LA_0.rdp` (three, contrast 0.8), `BrkLnGS_Topo_A_LA.rdp` (0.55) and
`zone_test($1E0).rdp` (0.55). A script that applies one would darken the baked and environment
light to 20 % or 45 % (retail check below). The other three don't claim the group.

The engine applies it in the lighting pass (`lighting/deferredLight.metal`, `ambientApply`):
with the switch on (`FrameUniforms.lighting.z`, contrast in `.w`) the lights after the apply
are summed apart and the rest is multiplied by the factor, from the white texture.

The compute, which only the LyNGame project draws, is ported for diagnosis
(`ZD_AO_LYNGAME=1`, with the switch on): `lighting/ambientOcclusion.metal` follows the PC
frame's `tech_ComputePosFromZ`, `tech_AmbientOcclusion16` drawn twice into the same target (the
offsets 0..15, then 16..31 added with blend state 5; each draw scales its sum by 1/16), two
`tech_AmbientOcclBlur` draws (shifts 1.5 and 3 texels), `tech_AmbientOcclEdge`, the
full-resolution copy/stencil/edge-blur resolve (`0x51A6B0`). The position and AO work targets
are quarter resolution rounded up to multiples of 16; AOResult is full view resolution. Metal
folds the PC's copy, stencil mask (`texkill(edge − 0.1)`) and edge-only blur into one resolve
shader. The 16-tap pass takes its centre depth from the full-resolution G-buffer and its
neighbours from the quarter-resolution position texture. It moves the point 0.0125 × z along
the normal and takes the moved point's depth for the offsets' scale and the clip
`saturate(2 − 0.07 z)` (the cache's `c0`), weights neighbours by the source's view-distance
falloff, and the blurs reject neighbours more than 0.1 m apart. The exe builds the 32 offsets
from a run-time random table (`0x51B320`); the Metal host uses the same
five-candidates-per-offset, closest-pair merging and two-stage sorting scheme with a fixed seed
so captured frames stay reproducible. Its exact sample offsets differ from an arbitrary PC run
([deviations.md](../deviations.md) T62). Environment captures take the white texture.

`ZD_FORCE_AO=0.55` turns the switch on with that contrast (debug); `ZD_LOG_VIEW=1` reports the
selected group priority and switch. The `gs_park`, `gs_park_ao` and `gs_park_ao_lyngame` render
regressions hold the same camera with the switch off, forced on (ZOMBI's uniform darkening) and
forced on with the LyNGame compute.

## Gamma

Which textures are sRGB-decoded when sampled depends on two `.tex` flags and one device flag:

- `0x54E170` (the GPU texture creation) gives a texture with `.tex` flag `0x2` the GPU flag `0x10000000`. It gives one with flag `0x100000`, or without `0x1000000`, the GPU flag `0x20000000`.
- On every bind `0x5A9630` sets `D3DSAMP_SRGBTEXTURE` from `GPU flags & ((device+0x256C & 0x80 | 0x40) << 22)`: `0x10000000` normally, `0x30000000` with device flag `0x80`.
- Device flag `0x80` (a gamma-correct pipeline) is never set on PC: only `0x5B08BA` touches it, and it clears it. It is also what makes `0x5B0720` raise light colours to a power, and what makes the back buffer, GPU flag `0x20000000` (`0x5A10C0`), take sRGB writes.

So on PC **only lightmaps are decoded**: `.tex` flag `0x2` is set on all 17,474 `_LM` textures and the 129 RNM maps, and on nothing else. **Colour maps**, although they carry `0x100000`, **are sampled as stored**, like normal and `_ENC` maps, and nothing re-encodes the output.

The PC image is therefore `albedo (gamma-space) × light (linear)` shown on the display as it is. With colour maps decoded, as in a gamma-correct pipeline, albedo is 2.5–3.5x darker for typical textures. The engine used to decode both; `ZD_SRGB_COLOR_MAPS=1` brings that back.

`precompLighting.fxh` raises ORBIS lightmaps to the power 2.2 by hand, which fits: lightmaps are the textures that are always linearised.

The earlier "the Safe House matches retail" calibration was made against a Wii U capture (it shows the ZombiU logo), which probably runs the gamma-correct path. PC captures (the 2015 HUD with the minimap) of the Front Swamp crypt and the Brick Lane supermarket match with colour maps sampled raw.

What the change could have left behind, checked after it (September 2026):
- Every texture the renderer binds goes through the same rule (`Renderer::texture`): skies, SplashRabbids and particle sprites, CrackDirt decals, lens flare sprites, the vignette, the spots' projected, shape and modulation textures, and the box environment cube maps. Their constants are the shaders' own: the decals' vertex colour × 255/128 (`crackDirt.fx`), the flares' colour bytes / 255 × intensity × 0.25 (packed units), the skies' class colours, and the cube maps written unpacked (`deferredLight.fx`: "no need to pack color"; PC cache blob 51682 ends `mul oC0.xyz, r0.x, r0.yzww` with no × 0.25), which the engine turns into × 4 in real units. None was tuned against the old decode.
- Tuned values that remain: the smog thickness scale (`ZD_SMOG_SCALE`, 1, known-bugs.md #14), matched to a retail capture after the change, and the lens dirt restore (deviations.md #3: 255/20 from the texture's peak, grey below about 6/255, a 16-tap blur), which always read the texture raw (`Renderer::rawTexture`). The vignette stand-in (deviations.md #1) blends by the texture's alpha, which no decode touches.
- `Renderer::rawTexture` (the lens dirt) now equals `texture` except under `ZD_SRGB_COLOR_MAPS=1`, where it stays raw while every other colour map is decoded. (The viewer's temporary torch read its cookie that way too; the real torch's spots take `FlashLight_DA.tex` like every projected texture.)
- Nothing has been compared with a PC capture yet: fire and other particles, the skies and the lens flares.

## Lightmap UVs: the GPU vertex data

Each `.geo` ends with GPU data (parser: [tools/zombi/geo_gpu.py](../../tools/zombi/geo_gpu.py); engine: `k3d/visual/visual.cpp`). It's stored **big-endian** (Wii U layout); the PC loader byte-swaps it for mesh version > 46:

- Vertex buffer (`0x4A1950`): marker `0xC0DE0002`, 4 × u32, raw vertices.
- Index block (`0x4A1280`, marker version 6): groups `{index count, first index, triangle count, material (0xFFFFFFFF = element's), u32}` and two parallel u16 buffers (`0x4A1070`: marker, count, size, restart, vertex count, data). Buffer 0 indexes the GPU vertices; buffer 1 is unknown.
- `u32` vertex format ID, a `u16`-per-vertex table (unknown), `u32`, then a type-1 bounding volume (`0xB72400`: version, flags, version, `getCenterPriv()`, `getHalfVectPriv()`).

The vertex format ID is a component bitmask. The layout comes from the engine's vertex format builder (`0x4C51F0`) and its type table (`0x5BA940`, engine type → `D3DDECLTYPE`). Engine usage = D3D usage + 1:

| Bit | Element | Type |
|---|---|---|
| `0x1` | position | `SHORT4` when `(id & 0x4800) == 0x4800`, else `FLOAT3` |
| `0x2` | texcoord 0 | `FLOAT16_2` when `id & 0x800`, else `FLOAT2` |
| `0x4` | texcoord 1 (**lightmap**) | same |
| `0x8`, `0x8000` | colour 0, colour 1 | `UBYTE4N` |
| `0x10` | normal | `UBYTE4N`: bytes 0,1,2 → (b − 127.5) / 127.5 |
| `0x20` | tangent | `UBYTE4N` |
| `0x40` | blend weights, then 4 bone indices (skinned meshes: [visual.md](visual.md#skinned-meshes)) | weights `UBYTE4N` when `id & 0x800`, else `FLOAT4`; indices `UBYTE4` |

`0xC83F` (99% of meshes) is 32 bytes: position, uv0, uv1, colour 0, colour 1, normal, tangent.

`SHORT4` positions are compressed; `Shaders/system/system.fxh` (`uncompressPos`):

```hlsl
float scale = p.w * VS_CompressedPosParam.w;
p.xyz = p.xyz * scale + VS_CompressedPosParam.xyz;
```

`VS_CompressedPosParam` is (centre, max(half extents) / 32767²) of the box around the mesh's CPU points. All 10,522 meshes with compressed positions decode to their CPU points that way. The stored bounding volume is that same box for 10,365 of them; the other 157 (VFX and gore pieces) store a larger box, hand-made for their glow or effect, and decoding against it scaled and shifted them: the Nursery's `VFX_Neon_Metal` (a neon housing drawn 3 m wide at eye height, its stored box 3 m around the glow) and floating blood meshes. The wet floor sign's surface area matches exactly.

## Open

- Retail check for the crypt: in the original game, compare `LGT_natural_beam` below the grate while the Front Gates world is loaded (`M04M05_FrontSwamptoFrontGates`) and after a loading-zone switch to a swamp state that omits it (`M04M05_FrontSwamptoFrontSwampSAS2`). The data and shadow shader predict a dim beam in the first state and narrow visible rays in the second; compare both direct loads and the live streaming switch.
- Retail check for the AO switch: if a mission script applies `BrkLnGS_Topo_A_LA` (the gas station) or one of the three `MBrkLnCh_Topo_LA_0` blocks, the code predicts that the baked lighting and the environment lights darken uniformly (to 45 % and 20 %), with no contact shadows in corners, while the torch and other dynamic lights keep their strength. Note where and when it happens, if ever, and whether corners darken more than open walls (that would mean a computed AO the trace says ZOMBI never draws).
- Where `f_ManualExposure`, `f_whitePoint`, the bloom and bright-pass constants come from: the HDR block's scalars aren't mapped to shader constants yet. The engine uses the shader-file constants `MIDDLE_GRAY` 0.72 and `LUM_WHITE` 1.5.
- RNM lightmaps (75 entries in the game; the engine uses their first texture as a plain lightmap).
- Box lights (type 5), their shafts, and the sun's forward path remain unimplemented.
- Spots without flag `0x800000` would take a separate screen-space shadow pass (`shadowFiltering.fx`, into `RenderTargetID_DS2LightingShadow`); all 420 live shadowed spots in the data have the flag, so that unused pass is not implemented. The in-shader four-tap filter and projected textures are implemented (Spot shadow maps).

Box environment lights (type 6, `0x4B1490`) are drawn (Environment lights): `f4_LightBoxAtt` = far / (near' − far) per axis, with the box's inverse transform scaled so the attenuation is `saturate((far − |d|) / (far − near'))` per axis, taking the minimum; `f4_ViewBoxCenter.w` = the world's `+0xC0` (1.0 in the Safe House); twist = the first float of the environment data. Their cubemaps are `.tdt` kind 6: six faces, each level after the first prefixed by its size.
