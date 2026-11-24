#pragma once

#include <string>
#include <vector>

#include "Resource/ResourceContainer.h"

// Materials. A mesh's .mat lists .mta materials; a mesh element picks entry element.index.
// A .mta has layers; each layer's class (K3D_material_<name>) reads its own data.
// This file holds the types the .mat / .mta parser fills and the renderer reads:
//   AlphaMode, UvModifier, UvMapper    how a layer is drawn, and the UV transforms a layer applies
//   SplashParams, MaterialLayer        one layer: its class name and the data its class read (one struct per class)
//   SplashFlags, ProjectorFlags, GpuSpriteFlags, BasicRabbidsFlags    the flag bits of those classes
//   Material                           the whole .mta: its layers, flags and surface sound
//   parseMaterialList, parseMaterial   the .mat list of .mta keys and the .mta reader (Material.cpp)
// Format notes: docs/formats/material.md. The addresses in the comments are of ZOMBI.exe.
namespace LyN::K3D {

enum class AlphaMode : u8 {
    Opaque,  // G-buffer pass
    Mask,    // USE_ALPHATEST
    Blend,   // forward pass with USE_ALPHABLEND
};

// A UV modifier (K3D_UVModifier_*), as its Load reads it. Every modifier's data starts with an
// 8-byte base (0x549B70) and a u32 version. Fields by type:
//   Translation (0x54A2D0): value = speed u, v; flags 1 animate u, 2 animate v
//   Scale (0x549D00):       value = scale u, v; center; flags 1 animate
//   Rotation (0x549BF0):    value[0] = speed (radians at draw time); center; flags 1 animate
//   TileAnimation (0x54A1F0): columns, rows, rate (frames per second, stored inverted in version 1)
//   Sinus (0x54A0D0):       value = amplitude u, v; freq = frequency u, v
//   SinusRotation (0x549E50): value[0] = amplitude, freq[0] = frequency; center
//   SinusScale (0x549F60):  not shipped; its six floats are kept in raw
struct UvModifier {
    enum Type : u8 {
        kTranslation = 1,
        kScale = 2,
        kRotation = 3,
        kTileAnimation = 4,
        kSinus = 5,
        kSinusRotation = 6,
        kSinusScale = 7
    };

    u8 type = 0;
    u32 version = 0;
    f32 value[2] = {};
    f32 freq[2] = {};
    f32 center[2] = {};
    u32 flags = 0;
    u16 columns = 1;
    u16 rows = 1;
    f32 rate = 0;
    f32 raw[6] = {};
};

// A UV mapper (loader 0x4ED1E0): a planar gizmo option and a list of UV modifiers applied in
// order at draw time.
struct UvMapper {
    static constexpr u8 kPlanarType = 1;  // `type` of a planar gizmo mapper
    static constexpr u8 kGizmoMask = 0xF;  // `axis`: the low nibble, the gizmo
    static constexpr u8 kGizmoWorld = 1;  // the gizmo that is the draw's world matrix (0 is the identity)

    u32 version = 0;
    u8 type = 0;   // 1 = planar gizmo (USE_PLANAR1 / USE_PLANAR2): the UVs come from the position
    u8 axis = 0;   // planar (0x4ED360): low nibble the gizmo (0 the identity, 1 the draw's world matrix,
                   // 2 and 3 not shipped), high nibble the plane (0x10 x/z, 0x20 x/y, 0x30 diagonal, else y/z)
    u8 byte36 = 0;
    std::vector<UvModifier> modifiers;  // K3D_UVModifier_TileAnimationFixedDT entries are skipped, as the loader does

    // The UV block's flag 0x40000 (0x5A5190) that turns USE_UV_TRANSFORM on: any modifier, or planar.
    bool transforms() const { return !modifiers.empty() || type == kPlanarType; }

    // A planar mapper the engine projects. 0x4ED360 turns the gizmo nibble into the UV block's gizmo
    // type, which 0x5A51E0 turns into a matrix G (row vectors: the position goes through G before
    // the plane picks two of its coordinates):
    //   0 -> type 4: the identity (the constant at 0xD0E180), so the UVs follow the object's axes;
    //   1 -> type 3: the draw's world matrix, the render instance's first 12 floats (0x5A7E40's
    //        seventh argument, the matrix 0x5A76F0 builds the draw's WVP from), so they follow the world's;
    //   2 -> type 2: the world matrix times a matrix of the draw's pass (+0x60), the plane scaled by its
    //        +0x14 (0x5A5340); 3 -> type 1: a matrix held in the UV block (+0x1C). Neither is shipped.
    // Shipped: 16 planar mappers with gizmo 0, 7 with gizmo 1 (23 mappers in 20 .mta files).
    bool planarProjected() const { return type == kPlanarType && (axis & kGizmoMask) <= kGizmoWorld; }
    bool planarWorld() const { return type == kPlanarType && (axis & kGizmoMask) == kGizmoWorld; }
};

// The draw-time UV matrix of a mapper (0x5A4BC0), at UV clock `time`: two rows, u' = row0 . src,
// v' = row1 . src, with src = (u, v, 0, 1), or (x, y, z, 1) the object-space position for a planar
// mapper (planarProjected): the plane's projection (0x5A5340) of the identity gizmo times the
// modifiers. A world-gizmo mapper (planarWorld) then goes through planarWorldGizmo per draw. The
// shader gets it as mat_UV1..3 (VS c47 + 2 * mapper).
void uvMatrix(const UvMapper& mapper, f32 time, f32 out[8]);

// Gizmo type 3 (0x5A51E0 case 3): the rows of a planar mapper's matrix (from uvMatrix) for a draw
// whose world matrix is `model` (column-major, world = model . p). The rows dot the world position,
// so each becomes (model^T . row.xyz, row.xyz . translation + row.w) and still dots (x, y, z, 1).
void planarWorldGizmo(const f32 model[16], f32 rows[8]);

// SplashRabbids flags (+0x58), from the key builders 0x503250 / 0x5017C0 and the update 0x503580.
namespace SplashFlags {
constexpr u32 kSmog = 0x4;  // allows USE_SMOG
constexpr u32 kFog = 0x8;  // allows USE_FOG
constexpr u32 kClockRuns = 0x10;  // the material clock (+0x50) advances
constexpr u32 kClockPeriod = 0x20;  // the clock wraps at +0x54 instead of 256 s
constexpr u32 kAlphaTest = 0x40;  // USE_ALPHATEST
constexpr u32 kDiffuseLighting = 0x80;  // DO_DIFFUSE_LIGHTING
constexpr u32 kSpecularLighting = 0x100;  // DO_SPECULAR_LIGHTING
constexpr u32 kDepthTransparency = 0x200;  // USE_DEPTH_TRANSPARENCY (soft edges)
constexpr u32 kAnimatedTexture = 0x400;  // USE_ANIMATED_TEXTURE
constexpr u32 kAnimatedBlend = 0x800;  // USE_ANIMATED_BLEND
constexpr u32 kParticleTime = 0x1000;  // USE_PARTICLE_TIME: curves over the particle's age
constexpr u32 kBoxEnv = 0x2000;  // allows BOX_ENV0/1
constexpr u32 kNoiseVertexRed = 0x4000;  // noise weighted by vertex red (f4_NoiseScale.w)
constexpr u32 kNoisePositive = 0x8000;  // noise only pushes outwards: f4_NoiseIntensity.w = 0 instead of -100000
constexpr u32 kNearFade = 0x40000;  // USE_NEAR_FADE
constexpr u32 kAngularFade = 0x80000;  // USE_ANGULAR_FADE
constexpr u32 kLightingToAlpha = 0x100000;  // USE_LIGHTING_TO_ALPHA
constexpr u32 kInstanceColor = 0x200000;  // USE_INSTANCECOLOR
constexpr u32 kNoVertexRgb = 0x400000;  // DONT_USE_VERTEX_COLOR_RGB

// kSmog and kFog together: the constructor's default flags (0x5014B0), and what the loader (0x5028F0) adds below
// version 0x11
constexpr u32 kSmogAndFog = 0xC;
}  // namespace SplashFlags

// The default column count of a sprite sheet animation (SplashRabbids +0x138, Refraction +0x128: both 16 columns).
constexpr f32 kDefaultAnimColumns = 16;

// K3D_material_SplashRabbids (rabbids/SfxMat.fx), the general VFX material: water, rain sheets, fog
// cards, particles. Load 0x5028F0, defaults 0x5014B0; the draw setup 0x5017C0 and the shader key
// 0x503250 turn these into defines and constants (docs/formats/material.md).
struct SplashParams {
    u32 flags = SplashFlags::kSmogAndFog;  // +0x58 (see SplashFlags)
    u32 blendMode = 1;  // +0x60: 0 G-buffer, 1 alpha, 2 premultiplied, 3 additive, 4 One/One
    u32 spriteLighting = 0;  // +0x64: 1 SPRITE_LIGHTING_HALF_NORMAL, 2 ..._NO_NORMAL (+ HALF_NORMAL)
    struct Curve {  // 4 x {u32 .crv key, f32 value}: the value is used when there's no curve
        u32 key = 0;
        f32 value = 0;
    } curves[4] = {
        {0, 0.5f}, {0, 1}, {0, 0}, {0, 0}};  // threshold (+0xF4), opacity (+0xFC), U speed (+0x104), V speed (+0x10C)
    f32 period = 1;  // +0x54: clock wrap with flag 0x20, and the sheet animation period
    f32 depthFactor = 1;  // +0x128: USE_DEPTH_TRANSPARENCY factor (f4_Params[1].w)
    f32 specIntensity = 0;  // +0x114
    f32 specPower = 1;  // +0x118
    f32 selfIllum = 0;  // +0x124
    f32 animSpeed = 1;  // +0x134
    f32 animColumns = kDefaultAnimColumns;  // +0x138
    f32 animLines = 1;  // +0x13C: USE_ANIMATED_LINES when != 1
    f32 cubeIntensity = 1;  // +0x11C
    f32 cubeBlur = 0.5f;  // +0x120
    f32 noiseIntensity[3] = {};  // +0x1C4: USE_GEOM_NOISE_X/Y/Z when non-zero
    f32 noiseScale[3] = {1, 1, 1};  // +0x1D0
    f32 noiseSpeed[3] = {};  // +0x1DC
    f32 refractionIntensity = 1;  // +0x2A0
    u32 onlyRefract = 0;  // +0x2A4: tech_OnlyRefract
    u32 refractionMask = 0;  // +0x2A8: USE_REFRACTIONMASK
    u32 uv2Details = 0;  // +0x1BC: USE_UV2DETAILS
    f32 nearFade = 1;  // +0x12C: USE_NEAR_FADE distance
    f32 angularFade = 1;  // +0x130: USE_ANGULAR_FADE factor
    UvMapper uv[3];  // +0x160 diffuse/normal/_ENC UVs, +0x1F0 refraction layer 1, +0x248 layer 2
};

struct MaterialLayer {
    std::string className;  // e.g. "BasicRabbids" -> K3D_material_BasicRabbids
    std::string name;
    u32 headerFlags = 0;  // layer +0x08 (bit 0: inactive)

    // layer +0x14: 1 LightRain, 2 HeavyRain, 11 Putrefaction, 12 Burning, ... (MAT_ActivateMaterialMask)
    u32 groupId = 0;
    u32 subMaterialKey = 0;
    u32 classVersion = 0;
    u32 classFlags = 0;

    // Texture keys in shader-sampler order where known; for every decoded class,
    // textureSlots[0] is the diffuse (samp_DiffuseMap). 0 = empty slot.
    std::vector<u32> textureSlots;
    AlphaMode alpha = AlphaMode::Opaque;
    bool classDecoded = false;

    // Bit 0 of the first word after the class name: the layer isn't drawn (0x4D3DE0; the draw
    // loop 0x5A6580 skips it). Scripts can switch layers on (MAT_ActivateMaterialMask).
    bool inactive = false;

    // K3D_material_VertexLitTransparency (0x4F6E00), used by the Nursery bus and
    // VFX_Trail.mat. The cached no-lighting trail variant ignores its stored UV rotation.
    struct VertexTransparency {
        UvMapper uv[2];
        f32 color[4] = {1, 1, 1, 1};
        f32 selfIllum[3] = {0, 0, 0};  // +0x1D8..+0x1E0, VS_Element.f4_SelfIllum.xyz (0x4F6930)
        u32 noLighting = 0;  // class +0x190: selects no-lighting technique when set (0x4F6930)
        u32 blendState = 0;  // class +0x214, 0x1C on the bullet trail
    } vertexTransparency;

    struct BasicOpaque {
        UvMapper uv[3];
        f32 color[4] = {1, 1, 1, 1};

        // 0x4EE3D0: power, cube intensity / 4, cube blur, spec intensity
        f32 lightParams[4] = {12, 0, 1, 0};
        u32 color2Mod = 0;  // +0x20C, USE_COLOR2_MOD in 0x49AB40
        u32 xyzMapping = 0;  // +0x218, m_isLevelDesignMaterial / USE_XYZ_MAPPING in 0x49AB40
    } basicOpaque;

    struct SelfIllum {
        // the blend state a layer starts with (the loader's blendState: 0 -> 0x1B, 1 -> 0x1D, etc.)
        static constexpr u32 kDefaultBlendState = 0x1B;

        UvMapper uv;
        f32 diffuseColor[4] = {1, 1, 1, 1};
        f32 maskColor[4] = {1, 1, 1, 1};
        f32 intensity = 1;
        f32 maskIntensity = 1;
        f32 colorMultiplier = 1;
        f32 opacityThreshold = 0.5f;

        // +0x54/+0x5C/+0x7C
        u32 blendState = kDefaultBlendState;
        u32 field5C = 0;
        u32 opacityMask = 0;

        // The render-flag bits of the exe's view lists (0x4A93C0) a layer's pass mask can hold
        static constexpr u32 kPassTransparency = 0x8;  // the transparency list (view +0xEB0)
        static constexpr u32 kPassGBuffer = 0x20;  // the G-buffer list (view +0x10), "Z Color buffer"
        static constexpr u32 kPassFinalShading = 0x100;  // the list +0x74C, "End final shading" (0x4C90C0)

        // The blend state the loader leaves in +0x54 (0x4F5980: the file's 0 becomes 0x1B, 1 0x1D, 5 0x1A, 0xB 0x19,
        // 0xE 0x1C, 0xF 0x1E, 0x10 0x1F; any other value stays)
        u32 resolvedBlendState() const {
            switch (blendState) {
                case 0:
                    return 0x1B;
                case 1:
                    return 0x1D;
                case 5:
                    return 0x1A;
                case 0xB:
                    return 0x19;
                case 0xE:
                    return 0x1C;
                case 0xF:
                    return 0x1E;
                case 0x10:
                    return 0x1F;
                default:
                    return blendState;
            }
        }

        // The layer's own pass mask (vt+0x28, 0x4F5FA0), which the item's render flags take (0x4D0AB0): +0x5C set
        // gives the transparency list (8); clear gives 0x100, the list drawn after the deferred lights, with the
        // G-buffer list's 0x20 added for the blend states 0x1A and 0x1B (the list +0x74C is split off the G-buffer
        // list, 0x4A9C40 -> 0x4A9BC0, so a 0x100 without 0x20 is in no list). The exclusion (vt+0x2C, 0x4F5F90) is
        // the shadow bit 2 when +0x5C is set, which doesn't reach these.
        u32 passMask() const {
            if (field5C != 0) return kPassTransparency;

            const u32 state = resolvedBlendState();
            return state == 0x1B || state == 0x1A ? (kPassFinalShading | kPassGBuffer) : kPassFinalShading;
        }
    } selfIllum;

    // K3D_material_GPUSprite ("GPU Sprite Material", material/GPUSprite.fx; vtable 0xC6DF78, 400
    // bytes): the GPU sprite packs' sprites (K3D/GpuSprite/SpritePack.h). Load 0x4FC000, defaults
    // 0x4FB760; the draw setup 0x4FB890 and the per-frame update 0x4FC9B0 turn these into defines
    // and constants (docs/formats/gpu_sprite.md). Texture slot 0 the diffuse (+0x60, enable +0x64).
    struct GpuSprite {
        // extrusion 7: none (the value `extrusion` starts with)
        static constexpr u32 kExtrusionNone = 7;

        u32 flags = 0;  // +0x54: see GpuSpriteFlags
        u32 blend = 0;  // +0x5C: 0..3 the blend states 0x25..0x28, else 0
        f32 color[4] = {1, 1, 1, 1};  // +0x68: PS f4_Color (MATANIM_SetFloat 0x10006 its alpha, 0x4FB6F0)
        f32 selfIllum = 0;  // +0x7C: f4_Params[1].z
        f32 depthTransparency = 1;  // +0x80: f4_Params[1].w (USE_DEPTH_TRANSPARENCY)
        f32 nearFade = 1;  // +0x84: f4_Fades.x = 1 / it
        u32 extrusion =
            kExtrusionNone;  // +0x88: 0 camera-facing, 1 planar Z, 2 planar, 3..6 standing or hanging, 7 none
        u32 subSprites[2] = {1, 1};  // +0x8C, +0x90: USE_SUB_SPRITE's columns and rows
        u32 animTiles[2] = {1, 1};  // +0x94, +0x98: USE_TEX_ANIM's columns and rows
        f32 animSpeed = 1;  // +0x9C: f4_Fades.z
        f32 lifetime = 10;  // +0xA0: how long a pack keeps a sprite (0x4EBE20), and its lives' scale
        f32 spriteScale[2] = {1, 1};  // +0xA4: f4_SubSprScale.zw
        f32 scaleSpeed[2] = {0, 0};  // +0xAC: f4_ScaleSpeed.xy

        // +0xB4, +0xB8: f4_FadeInOut
        f32 fadeOut = 0;
        f32 fadeIn = 0;
        f32 rotationSpeed = 0;  // +0xBC: f4_AccelPosRot.w
        f32 acceleration[3] = {0, 0, 0};  // +0xC0: f4_AccelPosRot.xyz
        f32 extent = 1;  // +0xCC: the margin of a pack's box (0x4EBC10 -> +0x134)
    } gpuSprite;

    // Per texture slot: colour and intensity (slot 0's give f4_Diffuse1Multiplier) and an
    // enable flag; a slot is used when its key and flag are both non-zero.
    struct SlotParams {
        f32 color[4] = {1, 1, 1, 1};
        f32 intensity = 1;
        u32 enabled = 1;
    };

    std::vector<SlotParams> slotParams;

    // BasicRabbids fields (defaults from its constructor, 0x4FFBB0); how its shader key
    // builder (0x4FFDC0) uses them is in the comments.
    u32 blendMode = 0;  // +0x58: 0 G-buffer, 1..4 forward with blend states 0x25..0x28

    // (the same four as SplashRabbids)
    u32 rgbaoMode = 0;  // +0x5C: slot 3 as 1 USE_AO, 2 USE_SELFILLUM, 3 both
    f32 rim[4] = {1, 4, 0.5f, 0};  // +0xF0: rim mul, rim power, normal tweening, spec cube intensity
    f32 params104[4] = {1, 1, 1, 1};  // +0x104, not used by the shader constants
    f32 alphaThreshold = 0.5f;  // +0x60: f4_AlphaThreshold.x

    // SmogRabbids fields (loader 0x4FD000, defaults 0x4FCCC0); VS c16 = (noise scale / 2 pi,
    // noise speed x the material clock, noise intensity, 0) (0x4FCD90, 0x4FD470).
    struct Smog {
        u32 mode = 0;  // +0x54: 1 SMOG_NEGATIVE, 2 SMOG_SPRITE, otherwise normal
        f32 params60[4] = {1, 1, 1, 1};
        f32 param5C = 0;

        // +0x78, +0x7C, +0x80
        f32 noiseSpeed = 0.5f;
        f32 noiseIntensity = 0.5f;
        f32 noiseScale = 1;
    } smog;

    // CrackDirt fields (loader 0x4F0530); how the draw setup (0x4EFF50) turns them into
    // crackDirt.fx constants is in the comments. Texture slots: 0 diffuse (+0xF0),
    // 1 mask (+0x10C), 2 specular (+0x128, an _ENC map), 3 bump (+0x144), 4 noise (+0x114);
    // a slot is on when its key and its enable flag (slotParams[i].enabled) are both set.
    struct CrackDirt {
        f32 alpha = 1;  // +0x184: f4_Alpha.w
        u32 blendMode = 0;  // +0x198: 0 alpha blend, 5 additive, 0xB multiply (UNBIAS_ALBEDO)

        // +0x170, +0x174: f4_FadeNearFar_Env, on view depth
        f32 fadeNear = 0;
        f32 fadeFar = 0;

        // +0x188, +0x18C: f4_Specular.yz = c -/+ w
        f32 hardnessCenter = 0.5f;
        f32 hardnessWidth = 0.5f;

        // +0x11C, +0x120, +0x124
        f32 noiseScale = 2;
        f32 noiseStrength = 0.5f;
        f32 noiseOffset = 0;
        f32 uvScale[2] = {1, 1};  // K3D_UVModifier_Scale, if the UV mapper has one
    } crackDirt;

    // SkyMat fields (K3D_material_SkyMat, Load 0x4D7A00, params reader 0x4D6EB0, defaults
    // 0x4D5F90): an unlit dome, drawn after the lights and the fog (skyMat.fx).
    struct Sky {
        f32 colorUp[4] = {0.51f, 0.56f, 1.0f, 0};  // +0x50
        f32 colorDown[4] = {0.9f, 0.9f, 0.9f, 0};  // +0x60
        f32 sunColor[4] = {1.0f, 0.95f, 0.44f, 0};  // +0x80
        f32 haloColor[4] = {1.0f, 0.93f, 0.65f, 0};  // +0x90

        // +0xA0, +0xA4
        f32 sunPower = 200;
        f32 haloPower = 3;

        // +0xA8, +0xAC
        f32 sunIntensity = 1;
        f32 haloIntensity = 0.28f;
        f32 slope[2] = {-0.3f, 0.45f};  // +0xB0, +0xB4: the gradient's low and high d.z
        f32 sunHardness = 0;  // +0xB8
        f32 colorBack[4] = {1, 1, 1, 1};  // +0x70
        f32 backPower = 1;  // +0xBC
        struct Layer {  // +0xC0 + 0x20i
            f32 speed[2] = {0, 0};  // scroll per second (only the Dynamic Sky advances it)
            f32 scale[2] = {1, 1};  // not used by the shader
            f32 color[4] = {1, 1, 1, 1};
        } layers[4];
        u32 sunHaloEnable = 0;  // +0x164
        u32 backEnable = 0;  // +0x160
        u32 textures[4] = {};  // +0x190
        u32 textureEnable[4] = {1, 1, 1, 1};  // +0x180
    } sky;

    // SplashRabbids fields. Texture slots: 0 diffuse, 1 normal map, 2 _ENC, 3 refraction layer 1,
    // 4 refraction layer 2; colours in slotParams (slot 0's is f4_Color, slot 4's alpha the layer
    // blend).
    SplashParams splash;

    // K3D_material_Refraction ("Refractive Material", postprocess/refraction_3DPass.fx): drawn
    // only into the refraction post effect's perturbation texture (0x51EEB0), never into the
    // scene. Load 0x4F4BC0, defaults 0x4F47A0; the draw setup 0x4F48D0 and the per-frame update
    // 0x4F4FD0 turn these into defines and constants. Texture slots: 0 the distortion map
    // (samp_Bump, +0x100, enabled by +0x108), 1 the mask (samp_Mask, +0x104, enabled by +0x10C).
    struct Refraction {
        u32 alphaMask = 0;  // +0x110: the mask is the distortion map's alpha (USE_DISTO_ALPHA_CHANNEL_MASK)
        f32 intensity = 0.2f;  // +0x114: f4_BumpParams.x, written into the perturbation's alpha
        f32 unused[3] = {0.2f, 0, 0};  // +0x118..+0x120: read, never used
        u32 animFlags = 0;  // +0x124: 1 USE_ANIMATED_TEXTURE, 2 (with 1) USE_ANIMATED_BLEND
        f32 animColumns = kDefaultAnimColumns;  // +0x128: f4_AtlasParams.x
        f32 animSpeed = 1;  // +0x12C: f4_AtlasParams.w = speed x the global time
        UvMapper uv[2];  // +0x50 the distortion map's UVs (mat_UV1), +0xA8 the mask's (mat_UV2)
    } refraction;

    // K3D_material_Projector (material/ProjectorMaterial.fx, "Projector"; vtable 0xC6E250, 0x450
    // bytes): the blood of the zombies' wounds, a layer that draws only the projections a material
    // animation instance's copy of it is given (MATANIM_AddProjDesc; K3D/MaterialAnimation/MaterialAnimationProjector.h).
    // Load 0x4FE480, defaults 0x4FDCB0; the draw setup 0x4FDDB0 turns these into defines and
    // constants. Texture slots: 0 the diffuse (+0x54, colour +0x5C, enable +0x58), 1 the normal map
    // (+0x70, colour +0x78, enable +0x74), in textureSlots / slotParams. Only the zombies' two library
    // materials have one (VFX_Zombies_Generic_Shaders_BloodLight / _BloodHeavy.mta).
    struct Projector {
        // the draw's blend state a layer starts with (0x4AB7F0)
        static constexpr u32 kDefaultBlendState = 0x25;

        u32 flags = 0;  // +0x50 (bit 2, FORCE_PROJECTION, cleared by the loader): see ProjectorFlags
        f32 threshold = 0.5f;  // +0x8C: f4_tresholdSelfIllum.x (USE_ALPHATEST)
        u32 blendState = kDefaultBlendState;  // +0x3E0: the draw's blend state (0x4AB7F0)
        f32 specIntensity = 0;  // +0x3E4: f4_specParam.x
        f32 specPower = 1;  // +0x3E8: f4_specParam.y
        f32 selfIllum = 0;  // +0x3F4: f4_tresholdSelfIllum.y
        f32 envBlur = 0.5f;  // +0x3F0: f4_specParam.z
        f32 envIntensity = 1;  // +0x3EC: f4_specParam.w
        UvMapper uv;  // +0x3F8: the diffuse's and the normal map's UVs (mat_UV1)
    } projector;

    // K3D_material_LDRBloom ("LDR Bloom Effect", postprocess/LDRBloom_3DPass.fx tech_RenderBloom3D;
    // primary vtable 0xC6D250, 0x18C bytes). Load 0x4F15C0 (vt+0x64), defaults 0x4F1390, draw setup
    // 0x4F1460 (vt+0x20), pass mask 0x4F1830 = 0x100000 (the view's LDR bloom list, +0x12D0, drawn
    // into the bloom pass's batch buffer by pass class 0xC6C298 / 0x4CB110; docs/formats/postprocess.md
    // Bloom). Texture slot 0 is samp_Bloom (+0xD8), used only when `useTexture` (+0x188) is set;
    // the draw's PS_BloomColor is the colour times the intensity.
    struct LdrBloom {
        f32 color[4] = {1, 1, 1, 1};  // +0x174, +0x178, +0x17C, +0x180 (the file order; MATANIM 0xA0001 sets them)
        f32 intensity = 1;  // +0x184 (version != 0; MATANIM 0xA0002)
        u32 useTexture = 0;  // +0x188 (version > 1)
        UvMapper uv;  // +0xDC (read; the shader has no UV transform)
    } ldrBloom;

    // K3D_material_PostProcessMask (the same .fx's tech_RenderMask; vtable 0xC6D578, pass mask 0x80000
    // set by its constructor 0x4F3BC0, the view's list +0x12E4, drawn by pass class 0xC6C274 /
    // 0x4CAF90 into the post chain's mask texture, 0x4B8950). Load 0x4F3F70, defaults 0x4F3BC0, draw
    // setup 0x4F3C20 (the mask channel constants f4_PostProcessMaskParams). Not drawn into the scene.
    // Texture slot 0 (+0xD8) is the alpha-clipped mask (used when +0x1C8, which the loader never
    // sets, is non-zero).
    struct PostProcessMask {
        // +0x178: the mask constant's x: 1 -> 1.0, 2 -> 0.0, else 0.5 (version 2 derives it)
        u32 mode178 = 0;
        u32 mode174 = 0;  // +0x174: its y, the same way
        u32 mode17C = 0;  // +0x17C (version > 3): its z / w: 1..4, read by the draw setup

        // +0x180: 1 by the constructor (0x4F3BC0), the loader doesn't read it; MATANIM_SetInt
        //   0x1000001 sets it (0x4F3B90); without it the layer's pass mask loses 0x80000
        u32 enabled = 1;
        UvMapper uv;  // +0xDC
    } postProcessMask;

    // What the draw setup 0x4F3C20 makes of a PostProcessMask layer: the constants f4_PostProcessMaskParams
    // (c6; the channels it doesn't set are 0.5), which channels the draw writes (bits 1 R, 2 G, 4 B, 8 A: the
    // blend state of table +0x184 + bits x 4, built by 0x4F3E90 with that colour-write mask) and the one case
    // (+0x17C == 4) that draws with its own state at +0x1C4: blend DestColor / InvDestColor, B only.
    // `active`: the layer's header flag +0x08 bit 0 clear.
    struct MaskDraw {
        // x: R (colour remap), y: G (box blur), z: B (fullscreen colour), w: A
        f32 params[4] = {0.5f, 0.5f, 0.5f, 0.5f};
        u32 writeBits = 0;
        bool destColorBlend = false;  // +0x17C == 4 (the state at +0x1C4)
    };

    static MaskDraw maskDraw(const PostProcessMask& mask, bool active);

    // The layer's refresh (vt+0x1C, 0x4F42A0 -> 0x4F42C0): the view's mask bits (view80+0x8) as this layer sets them.
    // Bits 1 / 2: it writes R = 1 / 0 (x = +0x178 1 / 2; the pair's other bit is cleared), 4 / 8: G = 1 / 0 (y),
    // 0x10 / 0x20 / 0x40: B = 1 (+0x17C 1 or 3) / 0 (2) / 0.5 then the blend (4), the last three only for an
    // active layer
    static u32 maskViewBits(const PostProcessMask& mask, u32 bits, bool active);

    // K3D_material_SimpleSprite ("Simple Sprite", material/simpleSprite.fx; vtable 0xC6C5F0): the HUD
    // and font sprites (docs/formats/material.md). Load 0x4D7FA0 (vt+0x64), draw setup 0x4D8870,
    // pass mask 0x4D8330 = 8 (the transparency list). Texture slots: 0 the diffuse (+0x1C0, enabled
    // by +0x1C8), 1 a second (+0x1C4, enabled by +0x1CC, version > 6). The draw's PS constant 0x10
    // is the colour (+0x1D0..+0x1DC, the file stores +0x1DC first) times the intensity (+0x1E0): the
    // colour and intensity are in slotParams[0].
    struct SimpleSprite {
        u32 blendState = 0;  // +0x1E4: the blend state passed to 0x4AB7F0
        UvMapper uv;  // +0x168
    } simpleSprite;

    // K3D_material_CastShadowOnly (vtable 0xC6DEA8, 0x70 bytes). Load 0x4FB050 (whatever the
    // version), defaults 0x4FAEB0, draw setup 0x4FAEF0, pass mask 0x4FB020: 2 (the spot shadow
    // maps only) when its two draw handles exist, never the scene colour. Texture slot 0 is +0x54,
    // enabled by +0x58; five floats +0x5C..+0x6C (default 1); flags +0x50.
    struct CastShadowOnly {
        f32 values[5] = {1, 1, 1, 1, 1};  // +0x5C, +0x60, +0x64, +0x68, +0x6C
        u32 flags = 0;  // +0x50 (read last)
    } castShadowOnly;

    // K3D_material_PixelLitTransparency ("Pixel Lit Transparency", material/pixelTransparency.fx;
    // vtable 0xC6D368). Load 0x4F2D30, version 9 shipped (Glass.mta and LD_Crystal.mta, layers after a
    // Refraction and a VertexLitTransparency layer, on level-design parts hidden at load): every
    // field is read in the loader's order and kept as its raw bits (the floats and flags of the
    // draw setup 0x4F2600, which nothing visible reaches: docs/formats/material.md). Below version
    // 7 the loader reads nothing after the version.
    struct PixelLit {
        // The six texture groups: key (slot i of textureSlots) and the words read with it
        // (+0x22C: 6, +0x248: 1, +0x250: 1, +0x258: 12, +0x28C: 1, +0x2A8: 1 flags word).
        std::vector<u32> groupWords[6];
        u32 words294[4] = {};  // +0x2A0, +0x29C, +0x298, +0x294 (in the file's order)
        u32 words21C[12] = {};  // +0x21C..+0x228, +0x2B4..+0x2D0
        UvMapper uv[3];  // three mappers, 0x4ED1E0
        u32 words208[6] = {};  // +0x208, +0x20C, [v > 7] +0x210, +0x214, +0x2D4, [v > 8] +0x218
    } pixelLit;

    // A texture slot's key when both the key and the slot's enable flag are set, else 0.
    u32 slotKey(size_t i) const;
    bool isClass(const char* name) const { return classDecoded && className == name; }

    // BasicRabbids slots. samp_UV1ParamsMap (slot 2, "_ENC" textures): r specular intensity,
    // g specular power / 100, b cubemap blur, a vertex colour blend.
    u32 uv1ParamsKey() const { return slotKey(2); }
    u32 rgbaoKey() const { return rgbaoMode ? slotKey(3) : 0; }  // samp_RGBAO (slot 3), 0 when unused
    u32 normalMapKey() const { return slotKey(1); }  // samp_NormalMap (slot 1, USE_BUMP_TEXTURE), 0 when unused

    // PS_MatConst as the key builder sets it.
    void diffuseMultiplier(f32 out[4]) const;  // slot 0 colour * intensity
    f32 rimPower() const { return rim[1]; }  // f4_RimParams.x
    f32 rimMul() const { return rim[0]; }  // f4_RimParams.y
    f32 specCubeIntensity() const { return rim[3] * 0.25f; }  // f4_RimParams.w
};

// K3D_material_Projector flags (+0x50), from its draw setup 0x4FDDB0 and pass mask 0x4FE890.
namespace ProjectorFlags {
constexpr u32 kDistFade = 0x1;  // USE_DIST_FADE
constexpr u32 kAngularFade = 0x2;  // USE_ANGULAR_FADE
constexpr u32 kForce = 0x4;  // FORCE_PROJECTION (drawn without projections; the loader clears it)
constexpr u32 kAlphaTest = 0x8;  // USE_ALPHATEST
constexpr u32 kDiffuseLighting = 0x10;  // DO_DIFFUSE_LIGHTING
constexpr u32 kSpecularLighting = 0x20;  // DO_SPECULAR_LIGHTING
constexpr u32 kBoxEnv = 0x40;  // without it the draw's BOX_ENV0/1 are masked out
}  // namespace ProjectorFlags

// GPUSprite flags (+0x54), from its draw setup 0x4FB890.
namespace GpuSpriteFlags {
constexpr u32 kSmog = 0x1;  // USE_SMOG kept (else masked out of the pixel shader's)
constexpr u32 kFog = 0x2;  // USE_FOG kept (always masked out of the vertex shader's)
constexpr u32 kDiffuseLighting = 0x4;  // DO_DIFFUSE_LIGHTING
constexpr u32 kDepthTransparency = 0x8;  // USE_DEPTH_TRANSPARENCY
constexpr u32 kSubSprite = 0x100;  // USE_SUB_SPRITE (the sprites' random tile, 0xC16A30)
constexpr u32 kRotation = 0x200;  // USE_ROTATION
constexpr u32 kRotationMod = 0x400;  // USE_ROTATION_MOD
constexpr u32 kTexAnim = 0x800;  // USE_TEX_ANIM
constexpr u32 kTexAnimClamp = 0x1000;  // TEX_ANIM_IS_CLAMP (with kTexAnim)
}  // namespace GpuSpriteFlags

// BasicRabbids flags (+0x50) the renderer uses.
namespace BasicRabbidsFlags {
constexpr u32 kInstanceColor = 0x1;  // USE_INSTANCECOLOR: vertex colour * the .vii's instanceColor
constexpr u32 kSmog = 0x4;  // forward: USE_SMOG allowed
constexpr u32 kFog = 0x8;  // forward: USE_FOG allowed
constexpr u32 kAlphaTest = 0x40;  // USE_ALPHATEST
constexpr u32 kDiffuseLighting = 0x80;  // forward: DO_DIFFUSE_LIGHTING (vertex lights, precomputed lighting)
constexpr u32 kSpecularLighting = 0x100;  // forward: DO_SPECULAR_LIGHTING (vertex light specular, cube maps)
constexpr u32 kBoxEnv = 0x400;  // forward: BOX_ENV0/1 allowed (set by the loader below version 0x12)
constexpr u32 kUv2Details = 0x800;  // USE_UV2DETAILS: RGBAO sampled with the second UV set
constexpr u32 kRim = 0x1000;  // USE_RIM
constexpr u32 kRimVertexNormal = 0x2000;  // USE_RIM_VERTEX_NORMAL
constexpr u32 kInstanceColor2 = 0x8000;  // USE_INSTANCECOLOR2 (instead of kInstanceColor): vertex colour.rgb * extra
}  // namespace BasicRabbidsFlags

struct Material {
    static constexpr u16 kFlagDoubleSided = 0x80;  // `flags`: double-sided
    static constexpr u32 kPassFlagSpotShadow = 2;  // `passFlags`: adds the spot shadow-map pass

    // Class data has no length, so layers after an undecoded class are missing. Every active
    // layer is drawn, each as its own draw (the layer loop 0x5A6EA0 / 0x5A6580).
    std::vector<MaterialLayer> layers;
    u16 flags = 0;  // the u16 after the version: 0x80 double-sided (never back-face culled, 0x4D38B0)
    bool doubleSided() const { return (flags & kFlagDoubleSided) != 0; }
    u32 passFlags = 0;  // +0x18: bit 2 adds the spot shadow-map pass to every layer (0x499AA0)
    bool castsSpotShadow() const { return (passFlags & kPassFlagSpotShadow) != 0; }

    // +0x20 (data offset 18): the surface's sound id, a value of the Material switch variable
    // (MAT_SoundTypeIdGet, ABI 648; what a ray's hit on a mesh reads, 0x645540)
    u32 soundTypeId = 0;
    bool allLayersRead = false;  // every layer's class data was read to its end

    // The class name of the layer zd_MTA_Load (0x54CAF0) stopped at: the exe's class registry
    // (0xC6AA94..0xC70710: the K3D_material_ classes of the exe) has no such class, so the factory
    // returns null, the layer count becomes the index and the load ends there (the unread bytes
    // stay unread). Empty when every layer's class exists (all but PLoPuddle.mta's second layer,
    // "SpecularEnvLight").
    std::string unregisteredClass;
    size_t trailingBytes = 0;  // bytes left after the last layer read (0 for every shipped material read in full)

    u32 diffuseKey() const;  // the base layer's slot 0
    const MaterialLayer* crackDirt() const;  // the base layer when it's a decoded CrackDirt decal
    AlphaMode alpha() const { return layers.empty() ? AlphaMode::Opaque : layers[0].alpha; }
};

std::vector<u32> parseMaterialList(const LyN::Resource::Resource& resource);  // .mat: .mta keys
Material parseMaterial(const LyN::Resource::Resource& resource);  // .mta

}  // namespace LyN::K3D
