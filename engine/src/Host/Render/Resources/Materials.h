#pragma once

// The GPU-side materials: what the renderer keeps for a K3D material layer once Resources.mm has built it.
//
//   GpuMaterial            what a draw item points to: the textures and flags of every kind of material (BasicRabbids,
//                          SelfIllum, the CrackDirt decals, the sky) and a pointer to the layers below that it has
//   SfxMaterial            a SplashRabbids layer (animated, noisy, refracting sprites and surfaces), SfxUniforms
//   RefractionMaterial     a Refraction layer, drawn into the refraction effect's perturbation texture only
//   LdrBloomMaterial       an LDRBloom layer, drawn into the bloom's batch buffer only
//   PostProcessMaskMaterial a PostProcessMask layer, drawn into the post chain's mask texture only
//   ProjectorMaterial      a Projector layer (a material animation instance's projections), forward
//   ForwardLights          the forward lights a SplashRabbids draw gets
//
// SfxUniforms must match shaders/rabbids/SfxMat.hlsl byte for byte; the Sfx, Refr and Proj bits are the shaders'
// feature defines (rabbids/SfxMat.hlsl, postprocess/refraction_3DPass.hlsl, material/ProjectorMaterial.hlsl).
// Used by Resources.mm (builds them), Forward.mm, Renderer.mm and the passes that draw a layer.

#include "Render/MetalForPlainCpp.h"

#include <memory>

#include "Gear/Types.h"
#include "K3D/Curve.h"
#include "K3D/Material.h"
#include "Render/Constants/GpuTypes.h"

namespace Host::Render {
namespace detail {

// SfxUniforms::curveTables: the four curves (threshold, opacity, U, V) as three float4 each (USE_PARTICLE_TIME)
constexpr u32 kSfxCurveTableVectors = 12;

// SfxUniforms::uvMat: mat_UV1..3 (VS c47 + 2 * mapper), two float4 rows each
constexpr u32 kSfxUvRowVectors = 6;

// SfxMaterial::uvMat: the three mappers' UV matrices (mat_UV1..3), 2 x float4 each, as floats
constexpr u32 kSfxUvMapperSlots = 3;
constexpr u32 kSfxUvMapperFloats = 8;

// GpuMaterial::skyLayers: USE_LAYER0..3
constexpr u32 kSkyLayerSlots = 4;

// shaders/rabbids/SfxMat.hlsl feature bits (the SfxMat.fx defines).
namespace Sfx {
constexpr u32 kAnimatedTexture = 1u << 0;
constexpr u32 kAnimatedBlend = 1u << 1;
constexpr u32 kAnimatedLines = 1u << 2;
constexpr u32 kParticleTime = 1u << 3;
constexpr u32 kUvTransform = 1u << 4;
constexpr u32 kAlphaTest = 1u << 5;
constexpr u32 kDiffuseLighting = 1u << 6;
constexpr u32 kSpecularLighting = 1u << 7;
constexpr u32 kBump = 1u << 8;
constexpr u32 kBc5 = 1u << 9;
constexpr u32 kEncoded = 1u << 10;
constexpr u32 kDepthTransparency = 1u << 11;
constexpr u32 kNearFade = 1u << 12;
constexpr u32 kAngularFade = 1u << 13;
constexpr u32 kLightingToAlpha = 1u << 14;
constexpr u32 kInstanceColor = 1u << 15;
constexpr u32 kNoVertexRgb = 1u << 16;
constexpr u32 kFog = 1u << 17;
constexpr u32 kRefraction1 = 1u << 18;
constexpr u32 kRefraction2 = 1u << 19;
constexpr u32 kRefractionAddAlpha = 1u << 20;
constexpr u32 kRefractionMask = 1u << 21;
constexpr u32 kUv2Details = 1u << 22;
constexpr u32 kNoiseX = 1u << 23;
constexpr u32 kNoiseY = 1u << 24;
constexpr u32 kNoiseZ = 1u << 25;
constexpr u32 kSpriteHalfNormal = 1u << 26;
constexpr u32 kSpriteNoNormal = 1u << 27;
constexpr u32 kBoxEnv = 1u << 28;
constexpr u32 kFogToBlack = 1u << 29;  // blend states 0x27 / 0x28 carry fog mode 1 (0x5AFA10): fog colour (0, 0, 0)
constexpr u32 kPlanar1 = 1u << 30;     // USE_PLANAR1 (0x5A49D0)
constexpr u32 kPlanar2 = 1u << 31;     // USE_PLANAR2 (0x5A49D0)
constexpr u32 kSmog = 1u;              // SfxUniforms.features[3]: USE_SMOG (a forward layer that allows it)
}  // namespace Sfx

// shaders/rabbids/SfxMat.hlsl SfxUniforms
struct SfxUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 curves[4];
    f32 anim[4];
    f32 noiseSpeed[4];
    f32 noiseIntensity[4];
    f32 noiseScale[4];
    f32 animLines[4];
    f32 fades[4];
    f32 curveTables[kSfxCurveTableVectors][4];
    f32 uvMat[kSfxUvRowVectors][4];
    f32 params[2][4];
    f32 color[4];
    f32 refractParam[4];
    f32 instanceColor[4];
    f32 sh[16];
    f32 lmScale[4];
    f32 lmOffset[4];
    u32 features[4];
    u32 lights[kForwardLightIndexWords];
    u32 lightCounts[4];
};

// A SplashRabbids layer (K3D_material_SplashRabbids): what the compile step 0x5017C0 and the
// key builder 0x503250 derive from its class data, and the per-frame state of 0x503580.
struct SfxMaterial {
    LyN::K3D::SplashParams p;
    bool frozen = false;       // layer header bit 0: the clock doesn't run
    u32 features = 0;          // Sfx:: bits (USE_FOG is added per frame when the view has fog)
    bool refraction = false;   // +0x1C0: blend 1 or 3, intensity > 0, refraction layer 1 set
    bool onlyRefract = false;  // tech_OnlyRefract
    bool lit = false;          // flags 0x180
    id<MTLTexture> diffuse;
    id<MTLTexture> normal;
    id<MTLTexture> encoded;
    id<MTLTexture> refract1;
    id<MTLTexture> refract2;
    id<MTLSamplerState> diffuseSampler;                // the diffuse's own address modes, nil for the default (wrap)
    std::shared_ptr<const LyN::K3D::Curve> curves[4];  // threshold, opacity, U, V
    f32 curveTables[kSfxCurveTableVectors][4] = {};  // USE_PARTICLE_TIME: the curves as 4 linear segments (0x502560)
    f32 anim[4] = {};
    f32 noiseSpeed[4] = {};
    f32 noiseIntensity[4] = {};
    f32 noiseScale[4] = {};
    f32 animLines[4] = {};
    f32 fades[4] = {};
    f32 params[2][4] = {};
    f32 color[4] = {};
    f32 refractParam[4] = {};

    // per frame
    f32 clock = 0;  // +0x50
    f32 curvesNow[4] = {};  // f4_Curves
    f32 uvMat[kSfxUvMapperSlots][kSfxUvMapperFloats] = {};  // mat_UV1..3 at the UV clock
};

// shaders/postprocess/refraction_3DPass.hlsl feature bits (the refraction_3DPass.fx defines).
namespace Refr {
constexpr u32 kUvTransform = 1;
constexpr u32 kAnimatedTexture = 2;
constexpr u32 kAnimatedBlend = 4;
constexpr u32 kAlphaMask = 8;
}  // namespace Refr

// A K3D_material_Refraction layer: what its draw setup (0x4F48D0) derives from its class data.
// It draws only into the refraction effect's perturbation texture.
struct RefractionMaterial {
    id<MTLTexture> bump;  // samp_Bump (Internal/White when off)
    id<MTLTexture> mask;  // samp_Mask (Internal/White when off)
    u32 features = 0;  // Refr:: bits
    f32 intensity = 0.2f;  // f4_BumpParams.x (+0x114)
    f32 columns = 16;  // f4_AtlasParams (+0x128)
    f32 speed = 1;  // f4_AtlasParams (+0x12C)
    LyN::K3D::UvMapper uv[2];  // mat_UV1 (the distortion map), mat_UV2 (the mask)
};

// A K3D_material_LDRBloom layer (postprocess/LDRBloom_3DPass.hlsl): what its draw setup (0x4F1460)
// derives from its class data. It draws only into the bloom's batch buffer (AmbientOcclusionBloom.mm).
struct LdrBloomMaterial {
    id<MTLTexture> texture;  // samp_Bloom: +0xD8 when it is used (+0x188) and set, else the white default
    f32 color[4] = {1, 1, 1, 1};  // PS_BloomColor (c7): the colour (+0x174..+0x180) times the intensity (+0x184)
};

// A K3D_material_PostProcessMask layer (postprocess/LDRBloom_3DPass.hlsl tech_RenderMask): what its draw setup
// (0x4F3C20) derives from its class data. It draws only into the post chain's mask texture (PostProcessing.mm).
struct PostProcessMaskMaterial {
    // samp_PostProcessMaskTex: +0xD8 when +0x1C8 is set (the loader never sets it), else the white default
    id<MTLTexture> texture;

    // f4_PostProcessMaskParams, the channels written, the blend state's choice
    LyN::K3D::MaterialLayer::MaskDraw draw;

    // for the refresh (view80+8): the modes, MaterialLayer::maskViewBits
    LyN::K3D::MaterialLayer::PostProcessMask classData;
};

// shaders/material/ProjectorMaterial.hlsl feature bits (the ProjectorMaterial.fx defines).
namespace Proj {
constexpr u32 kDistFade = 1u << 0;
constexpr u32 kAngularFade = 1u << 1;
constexpr u32 kForce = 1u << 2;
constexpr u32 kAlphaTest = 1u << 3;
constexpr u32 kDiffuseLighting = 1u << 4;
constexpr u32 kSpecularLighting = 1u << 5;
constexpr u32 kDiffuse = 1u << 6;
constexpr u32 kBump = 1u << 7;
constexpr u32 kBc5 = 1u << 8;
constexpr u32 kUvTransform = 1u << 9;
}  // namespace Proj

// A K3D_material_Projector layer (Projectors.mm): what its draw setup (0x4FDDB0) derives from
// its class data. It draws only a material animation instance's projections.
struct ProjectorMaterial {
    LyN::K3D::MaterialLayer::Projector p;
    id<MTLTexture> diffuse;  // sampler 4 (Internal/White when off)
    id<MTLTexture> normal;  // sampler 5 (Internal/White when off)
    u32 features = 0;  // Proj:: bits
    u32 blend = 1;  // its blend state 0x25..0x28 as the forward blend modes 1..4
    f32 diffuseColor[4] = {1, 1, 1, 1};  // f4_diffuseColor: slot 0's colour (+0x5C)
};

// The forward lights a SplashRabbids draw gets (VS c55..: up to 3 omni and 6 spot) and its two
// box environment lights (BOX_ENV0/1).
struct ForwardLights {
    u32 index[kForwardLightIndexWords] = {};
    u32 omni = 0;
    u32 spot = 0;
    u32 env[2] = {};  // light index + 1, 0 = none
};

// What a draw item points to: the maps and parameters of every material kind the renderer draws
struct GpuMaterial {
    id<MTLTexture> diffuse;
    id<MTLSamplerState> diffuseSampler;  // the diffuse's own address modes, nil for the default (wrap)
    id<MTLTexture> uv1Params;  // nil: no specular
    id<MTLTexture> rgbao;  // nil: no AO / self-illumination
    id<MTLTexture> normalMap;  // nil: vertex normal
    LyN::K3D::AlphaMode alpha = LyN::K3D::AlphaMode::Opaque;
    u32 blendMode = 1;  // forward BasicRabbids: +0x58, blend states 0x25..0x28

    // forward BasicRabbids: the +0x50 flags FW_ps_Main reads (DrawUniforms.forward.x), with kForwardDxt1Alpha ours
    static constexpr u32 kForwardDxt1Alpha =
        0x40000000u;  // DXT1_ALPHATEST of an alpha-tested layer's DXT1 diffuse (shaders/include/CommonReg.hlsli kBasicDxt1Alpha)
    u32 forwardFlags = 0;
    f32 alphaThreshold = 0.5f;
    bool basicRabbids = false;  // a BasicRabbids layer (its instance's colour alpha, parameter 0x10006)
    f32 diffuseIntensity = 1;  // slot 0's intensity: the diffuse multiplier's alpha is the colour's alpha times it
    bool diffuseDxt1 = false;  // an alpha-tested BasicRabbids layer's diffuse is DXT1: DXT1_ALPHATEST (0x4FFDC0)
    bool shadowMask = false;  // the spot shadow maps alpha-test it (flag 0x40 and a diffuse; 0x4FF6A0, 0x500D50)
    f32 diffuseMultiplier[4] = {1, 1, 1, 1};
    f32 rimParams[4] = {4, 1, 0.5f, 0};  // f4_RimParams
    u32 features[4] = {};  // DrawUniforms.features
    bool basicOpaque = false;  // material/basicOpaque.fx, tech_CreateGBufMono
    bool basicXyzMapping = false;  // material +0x218, USE_XYZ_MAPPING (0x49AB40)
    LyN::K3D::UvMapper basicUv;  // its diffuse mapper, including planar gizmos
    bool vertexTransparency = false;  // material/vertexTransparency.fx, lit technique
    bool vertexNoLighting = false;
    f32 vertexSelfIllum[3] = {0, 0, 0};
    bool selfIllum = false;  // material/selfIllumOpaque.fx, tech_RenderSelfIllum
    // SelfIllum's list by its pass mask (K3D::MaterialLayer::SelfIllum::passMask, 0x4F5FA0): the transparency list by
    // default, `finalShading` the list drawn after the deferred lights (the pass "End final shading", 0x4C90C0, view
    // +0x74C), `unlisted` a layer whose mask (0x100 without the G-buffer's 0x20) is in no list
    bool selfIllumFinalShading = false;
    bool selfIllumUnlisted = false;
    f32 basicLightParams[4] = {12, 0, 1, 0};
    f32 selfIllumColor[4] = {1, 1, 1, 1};
    f32 selfIllumMaskColor[4] = {1, 1, 1, 1};
    f32 selfIllumThreshold = 0.5f;
    bool selfIllumMask = false;
    bool selfIllumOpacityMask = false;
    id<MTLTexture> selfIllumMaskTexture;

    // CrackDirt decals (uv1Params holds the specular map, normalMap the bump map)
    bool decal = false;
    u32 decalBlend = 0;  // 0 alpha blend, 1 additive, 2 multiply
    u32 decalTargets = 0;  // 1 albedo, 2 light params, 4 normal
    u32 features2[4] = {};  // DrawUniforms.features2 (x: instance colour bits; y, z, w)
    f32 uvScale[2] = {1, 1};
    f32 decalDiffuse[4] = {1, 1, 1, 1};
    f32 decalSpecular[4] = {};
    f32 decalAlpha[4] = {};
    f32 fadeNear = 0;
    f32 fadeFar = 0;

    // SkyMat (skyMat.fx): drawn unlit after the fog, with PS_ElemConst c0..c15 (0x4D6740)
    bool sky = false;
    f32 skyConst[kSkyConstRegisters][4] = {};
    u32 skyFlags = 0;  // bits 0-3 USE_LAYER0..3, 4 USE_SKY_SUN, 5 USE_HALO, 6 USE_COLORBACK
    id<MTLTexture> skyLayers[kSkyLayerSlots];

    // SplashRabbids (rabbids/SfxMat.hlsl): blend 0 in the G-buffer, the rest in the forward pass
    std::shared_ptr<SfxMaterial> sfx;

    // K3D_material_Refraction (postprocess/refraction_3DPass.hlsl): drawn into the refraction
    // effect's perturbation texture only
    std::shared_ptr<RefractionMaterial> refraction;

    // K3D_material_LDRBloom (postprocess/LDRBloom_3DPass.hlsl): drawn into the bloom's batch buffer only
    std::shared_ptr<LdrBloomMaterial> ldrBloom;

    // K3D_material_PostProcessMask (the same file's tech_RenderMask): drawn into the post chain's mask texture only
    std::shared_ptr<PostProcessMaskMaterial> postProcessMask;

    // K3D_material_Projector (material/ProjectorMaterial.hlsl): a run-time item's projections, forward
    std::shared_ptr<ProjectorMaterial> projector;

    // SmogRabbids (rabbids/smog.hlsl): drawn into the smog buffer
    bool smog = false;
    u32 smogMode = 0;
    f32 smogNoise[3] = {};  // scale, speed, intensity (+0x80, +0x78, +0x7C)
};

}  // namespace detail
}  // namespace Host::Render
