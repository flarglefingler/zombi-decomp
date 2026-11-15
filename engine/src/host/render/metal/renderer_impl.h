#pragma once

// The Metal renderer's private header: Renderer::Impl and the GPU-side structs, constants and
// helpers its files share (render/metal/*.mm; docs/engine.md, Renderer, lists which file holds what).

#include "render/renderer.h"
#include "render/metal/encoder_state.h"
#include "render/metal/fire_pass.h"
#include "render/metal/frame_buffers.h"
#include "render/metal/gpu_profiler.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "gear/log.h"
#include "bink/player.h"
#include "k3d/texture_projector.h"
#include "k3d/gpu_sprite/sprite_pack_manager.h"
#include "vfx/particles.h"

namespace render {

// What renderer.mm kept in an anonymous namespace, shared by the renderer's files.
namespace detail {

// Must match shaders/include/CommonReg.h.
struct FrameUniforms {
    f32 viewProj[16];
    f32 invViewProj[16];
    f32 cameraPos[4];
    f32 ambient[4];
    f32 viewport[4];
    f32 exposure[4];
    f32 debug[4];
    f32 rimColor[4];
    f32 lighting[4];        // x: world light factor, y: environment intensity, z: AO switch, w: AO contrast
    f32 post[4];            // x: saturation, y, z: f4_NoiseParams.xy, w: 1 = colour remap
    f32 noiseTransform[4];  // noise UV scale xy, offset zw
    // f4_VignettingParams: x the blend factor between the two textures, y z the alpha window, w the strength (0 = off)
    f32 vignette[4];
    f32 bloom[4];           // x: 1 = ENABLE_BLOOM, y: 1 = ENABLE_LENSFLARE, z: 1 = ENABLE_BLOOM_DEPTH_FOG
    f32 chromatic[4];       // chromaticAberrationParams.f4_Param0: x green scale, y blue scale; w: 1 = on
    f32 cameraForward[4];   // xyz: for view depth (GBufferZRead)
    f32 fogCoef[4];         // bloomDepthFogParams.curveCoefDir
    f32 fogOffset[4];       // bloomDepthFogParams.curveOffset
    f32 fogParams[4];       // bloomDepthFogParams.params: saturation, bloom merge scale, density, strength
    f32 zoomBlur[4];        // x: ENABLE_ZOOMBLUR
    f32 dof[4];             // x: 1 = ENABLE_DOF
    f32 fullscreen[4];      // f4_FullscreenColorParams: rgba / 255 (a = 0: off)
    f32 aaWeights[4];       // ED_ps_Param: xyz normalised luminance weights, w threshold
    f32 aaParams[4];        // ES_ps_Param: x direction step, y z weight, z: 1 = show edges
    f32 worldFog[4];        // f4_FogColor: rgb (bytes / 255), w = log2(1 - density / 10000)
    f32 worldFogRange[4];   // x: 1 - max fog, y: 1 = fog on
    f32 remap[16][4];       // colour remap, 16 steps per channel (8-bit, like the original)
    u32 counts[4];
    f32 time[4];            // x: global time (Trans_VS_Global.f4_Ambient.w)
    f32 smog[4];
    f32 smogNearPlane[4];
    f32 fillColor[4];
    f32 refraction[4];      // x: 1 = ENABLE_REFRACTION, y: 1 = REFRACTION_MASK
    f32 zBufferParam[4];    // ps_ZBufferParam.f4_NearFarParam: view depth = x / (depth - y)
    f32 mask[4];            // the PostProcessMask's readers (0x4B9120): x COLOREMAP_USE_MASK (the remap and the desaturation read
                            // r), y BOXBLUR_USE_MASK (g), z FULLSCREENCOLOR_USE_MASK (b), w: the fullscreen colour is left out
    f32 postExtra[4];       // x: ENABLE_VIGNETTING_BLEND (the old texture is read as samp_VignettingPrevious),
                            // y: ENABLE_REMANENCE (the accumulation buffer is read as samp_Remanence)
};

struct DrawUniforms {
    f32 model[16];
    f32 modelViewProj[16];  // per view: Impl::worldViewProj
    f32 lmScale[4];
    f32 lmOffset[4];
    f32 sh[16];
    f32 params[4];
    f32 diffuseMultiplier[4];
    f32 rimParams[4];
    u32 features[4];
    u32 features2[4];
    f32 instanceColor[4];
    f32 extraParam[4];
    f32 uvScale[4];
    f32 materialUv[2][4];  // BasicOpaque mat_UV1, matching CommonReg.h
    f32 decalDiffuse[4];
    f32 decalSpecular[4];
    f32 decalAlpha[4];
    f32 decalFade[4];
    u32 forward[4];
    u32 forwardLights[12];
    u32 forwardCounts[4];
};

struct GpuLight {
    f32 position[4];
    f32 color[4];
    f32 info[4];
    f32 direction[4];
    f32 normalAtt[4];
    u32 misc[4];
    f32 shadowViewProj[16];
};

// A view's clip volume as six planes (xyz: normal pointing in, w: offset), from its
// view-projection with Metal's 0..1 depth.
struct Frustum {
    f32 planes[6][4];

    explicit Frustum(const core::Mat4& vp) {
        auto row = [&vp](int r, int k) { return vp.at(r, k); };
        for (int k = 0; k < 4; k++) {
            planes[0][k] = row(3, k) + row(0, k);  // left
            planes[1][k] = row(3, k) - row(0, k);  // right
            planes[2][k] = row(3, k) + row(1, k);  // bottom
            planes[3][k] = row(3, k) - row(1, k);  // top
            planes[4][k] = row(2, k);              // near
            planes[5][k] = row(3, k) - row(2, k);  // far
        }
        for (auto& p : planes) {
            const f32 len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            for (f32& c : p) c /= len;
        }
    }

    bool overlaps(core::Vec3 center, f32 radius) const {
        for (const auto& p : planes) {
            if (p[0] * center.x + p[1] * center.y + p[2] * center.z + p[3] < -radius) return false;
        }
        return true;
    }

    bool overlapsBox(core::Vec3 lo, core::Vec3 hi) const {
        for (const auto& p : planes) {  // the box corner furthest along the plane's normal
            const f32 x = p[0] >= 0 ? hi.x : lo.x, y = p[1] >= 0 ? hi.y : lo.y, z = p[2] >= 0 ? hi.z : lo.z;
            if (p[0] * x + p[1] * y + p[2] * z + p[3] < 0) return false;
        }
        return true;
    }
};

// A light's bounding volume (0x506800), which the forward pick (0x4CF280) tests against a draw's
// bounding sphere: an omni light's is a sphere of its far radius (0x50A650, the raw t_Far, not
// the shader's max(near + 0.0001, far)); a spot's is a cone of its far radius and outer
// half-angle along its direction (class 0xD0E3E0, set by 0xB781C0), tested as the cone's world
// box (0xB797B0): the apex, a disc of radius far·sin(a) at far·cos(a) along the axis and a disc
// of radius far·sin(a) − (far − far·cos(a)) / tan(a) at far, each disc spanning radius ×
// |axis × e_i| along world axis i.
struct LightBounds {
    bool box = false;       // spot: the cone's world box; omni: a sphere
    core::Vec3 min, max;    // sphere: min is the centre
    f32 radius = 0;         // sphere
};

// zd/lighting/lightCulling.metal
struct LightCullUniforms {
    f32 proj[4];
    f32 viewport[4];
    u32 counts[4];
};
constexpr u32 kLightTileSize = 16;
constexpr u32 kMaxCulledLights = 1024;

constexpr MTLPixelFormat kAlbedoFormat = MTLPixelFormatRGBA8Unorm;
constexpr MTLPixelFormat kNormalFormat = MTLPixelFormatRGBA16Float;
constexpr MTLPixelFormat kPrecompFormat = MTLPixelFormatRGBA16Float;
constexpr MTLPixelFormat kLightParamsFormat = MTLPixelFormatRGBA8Unorm;
constexpr MTLPixelFormat kHdrFormat = MTLPixelFormatRGBA16Float;
constexpr MTLPixelFormat kPackedFormat = MTLPixelFormatRGB10A2Unorm;  // A2R10G10B10, colour / 4
constexpr MTLPixelFormat kLdrFormat = MTLPixelFormatRGBA8Unorm;       // A8R8G8B8 (bloom, DOF)
constexpr f32 kMaxRgb10a2Range = 4.0f;                                // postprocess/hdr.fxh
constexpr MTLPixelFormat kShadowFormat = MTLPixelFormatDepth32Float;
// The G-buffer's stencil (the D3D depth buffer's D24S8 stencil), a target of its own beside the
// depth: the G-buffer's draws mark it (DrawItem::stencil) and the texture projectors test it
constexpr MTLPixelFormat kStencilFormat = MTLPixelFormatStencil8;
constexpr u32 kShadowSize = 1024;
// shaders/lighting/deferredLight.metal: the environment lights drawn per frame (0x4B1980)
constexpr u32 kMaxEnvMaps = 10;
constexpr u32 kEnvCaptureSize = 128;  // RenderTargetID_EnvLight's first level (0x4B2C90)
constexpr u32 kMaxSpotMasks = 8;  // shaders/include/Shadows.h
constexpr u32 kWiiUVignetteStandIn = 0x68061C0F;  // vignette_DA.tex (RDP_FrontGates), the game's one non-blank vignette

// Deliberate differences from the PC build, each logged in docs/deviations.md.
struct RenderOptions {
    // replace the PC build's blank LGT_vignette with vignette_DA (the Wii U look): ZD_RESTORE_VIGNETTE=1; off by default, as retail PC (deviation #1 retired 2026-11-14)
    bool restoreVignette = false;
    // use normal maps in the G-buffer like the Wii U (ZD_PC_NORMALS=1 for the PC's vertex normals)
    bool normalMaps = true;
    // enhancement, off: stretch the PC's faint lens dirt texture (ZD_RESTORE_LENS_DIRT=1)
    bool restoreLensDirt = false;
    f32 lensDirtStrength = 1;      // multiplies the restored dirt (ZD_LENS_DIRT_STRENGTH)
};
// shaders/postprocess/postprocess.h BloomPass
struct BloomPassUniforms {
    f32 params[4];     // f4_LogBlurParams
    f32 threshold[4];  // f4_Threshold
    f32 texel[4];
};

// shaders/lighting/lensFlare.h FlareElement
struct FlareElementUniforms {
    f32 centerHalf[4];
    f32 rotation[4];
    f32 color[4];
    f32 dirt[4];
    u32 flare;  // index into the visibility buffer
    u32 pad[3];
};

// shaders/lighting/lensFlare.metal FlareQuery: one flare's occlusion cube (tech_LensFlare_OcclQuery).
struct FlareQueryUniforms {
    f32 box[8][4];   // the helper cube's corners, world space
    u32 flare;
    u32 pad[3];
};

// shaders/zd/lighting/lensFlare.metal FlareVisibilityIn: one flare's visibility update (0xC13C60).
struct FlareVisibilityUniforms {
    f32 fade;        // distance fades (flare flags 2 and 4)
    f32 smoothing;   // +0x3C
    f32 intensity;   // +0x4C
    u32 first;       // flag 0x40: take the new value at once
    u32 flare;
    u32 pad[3];
};

// A lens flare placed in the scene, with its element textures.
struct GpuLensFlare {
    std::shared_ptr<const k3d::LensFlare> flare;
    u32 objectKey = 0, lnsKey = 0;
    // Its render instance registered with the visibility manager (0x63F550): an unregistered flare
    // isn't collected, so it's neither queried, eased nor drawn. The scene's at load, then its
    // object's lens flare modifier's (setObjectPlacements)
    bool registered = true;
    f32 intensity = 1;  // +0x4C: the file's, then MDF_Setf 1's (0xC14C90)
    core::Vec3 position;
    // The occlusion query's mesh (0xC13AC0): the view's helper cube (view +0x2F48, built by 0x4CE130
    // with side 2: corners at -1 and 1) under the render instance's matrix. World space.
    f32 cube[8][4];
    // The render instance's bounding volume (+0x60, 0x4D0760: the .lns box, -1..1 before version 5)
    // under its matrix: what the view's collection tests (0x47D820 -> the box volume's vt+0x24, 0xB70D30),
    // as the oriented box (the matrix) and its world box around it
    core::Mat4 world = core::Mat4::identity();
    core::Vec3 boundsMin, boundsMax;
    // Flag 0x40 (every shipped .lns has it): the first frame it is drawn takes the visibility at
    // once, and clears the flag (0xC13C60)
    bool first = false;
    std::vector<id<MTLTexture>> sprites, dirts;
};

// lens_dirt2_D peaks at 20/255; the restore stretches it to the full range (deviations.md #3).
constexpr f32 kLensDirtRestore = 255.0f / 20.0f;

constexpr f32 kMiddleGray = 0.72f;  // postprocess/hdr.fxh MIDDLE_GRAY
constexpr f32 kLumWhite = 1.5f;     // postprocess/hdr.fxh LUM_WHITE

// Render settings resolved for the view: the effect parameters the renderer uses.
struct ViewSettings {
    f32 ambient[3] = {};
    f32 fillColor[3] = {};                 // +0x9C: what the background shows (FillHole, 0x4BCA80)
    f32 rimColor[3] = {1, 1, 1};
    f32 lightFactor = 1;
    f32 precompGroups[4] = {1, 1, 1, 1};   // +0xB0..+0xBC: the precomputed light's factor per group
    f32 envIntensity = 1;
    bool ao = false;                       // group 0x8, settings +0xC8
    f32 aoContrast = 0.55f;                // settings +0xCC
    f32 exposure = kMiddleGray;
    f32 saturation = 1;
    f32 noise = 0;
    bool remap = false;               // a curve is set (0x51FA10)
    // The colour remap curves: red, green, blue, then a master curve. A settings block has its
    // own curves; the volumes' composite has 16-point linear curves (0x488B30).
    struct RemapCurves {
        std::shared_ptr<const k3d::Curve> exact[4];
        bool sampled = false;
        f32 samples[4][16] = {};
        f32 eval(int k, f32 x) const {
            if (sampled) {
                const f32 t = std::clamp(x, 0.0f, 1.0f) * 15.0f;
                const int i = std::min(int(t), 14);
                return samples[k][i] + (samples[k][i + 1] - samples[k][i]) * (t - f32(i));
            }
            return exact[k] ? exact[k]->evaluate(x) : x;
        }
    } remapCurves;
    f32 remapLut[16][3] = {};
    id<MTLTexture> vignette = nil;  // f4_VignettingParams: y = 1/2w, z = -(c - w)/2w, w = strength
    // The vignette's old texture and the blend factor between the two (the post object's +0x2D0 and +0x2D4: 0x6A94F0 keeps
    // the outgoing block's texture while the textures differ, and the factor it blends with, unclamped; 0x6A8950 clears
    // them when the blend is done)
    id<MTLTexture> vignetteOld = nil;
    u32 vignetteKey = 0, vignetteOldKey = 0;  // the two textures' files (0: none), which say whether they differ
    f32 vignetteBlend = 1;
    // Remanence (slot 6, group 0x1000): +0x190 the alpha weight, +0x194 the cap of the blend factor, +0x198 the colour
    // scale; the defaults block's (0x487390), the neutral block's all 0 (0x6ABFF0)
    f32 remanenceWeight = 0.25f, remanenceCap = 0.1f, remanenceScale = 1;
    f32 zoomBlur[4] = {0.5f, 0.5f, 0, 0};
    f32 vignetteStrength = 0, vignetteCenter = 0.5f, vignetteWidth = 0.5f;
    f32 bloomThreshold[4] = {0.75f, 0.75f, 0.75f, 0.65f};
    f32 bloomWeight = 1, bloomAlphaWeight = 1, bloomAspect = 1;
    // The bloom group's blend factor the view's block keeps at +0x2D0 (0x487A60 writes it: `this+0xB0 = factor`, `this`
    // being the output block + 0x220): t x lerp(from strength, to strength, t) of the group's last blend (0x6A6940
    // case 0x80), 1 for a world modifier that has been showing, t in a timed cross-fade, the coverage for the volumes'
    // composite. The LDR bloom pass multiplies by its fourth power (0x4CB390; ldr_bloom.mm)
    f32 bloomBlend = 1;
    u32 effects = 0;  // PostProcessSettings::effects
    f32 chromaticAberration = 0;  // +0x2F4
    // The rest of the bloom group: blur radius, feedback, depth fog (postprocess.md, Bloom).
    struct BloomExtra {
        f32 radius = 6;                 // +0x90
        bool feedback = false;          // +0x14
        f32 feedbackFactor = 0.75f;     // +0x5C
        bool depthFog = false;          // +0x24
        u32 fogBloomRange = 0xFFFFFFFF, fogColorLow = 0, fogColorHigh = 0xFFFFFFFF;
        f32 fogSaturation = 1, mergeScale = 1, fogDensity = 1, fogDepth[2] = {4, 50}, fogStrength = 1;
        f32 fogFade = 0;                // +0xD8: 1 with depth fog on, faded by the cross-fade
    } bloomExtra;
    struct Dof {
        f32 nearRamp[2] = {0.5f, 2}, farRamp[2] = {40, 50}, blurSpread = 2, border = 4;
    } dof;
    wor::RenderSettings::AntiAliasing aa;  // group 0x40
    struct Fog {                           // group 0x4 (0x47A650)
        bool on = false;
        f32 color[3] = {0.5f, 0.5f, 0.5f};
        f32 density = 0, maxFog = 0;
        bool smog = true;                  // flag 0x20 without the debug flag 0x40000000
        f32 smogDensity = 10, smogPower = 1;  // +0x110, +0x114 (blended like the fog's values; not traced)
    } fog;
    // The effects' mask defaults, which the PostProcessMask texture is cleared to (post_process_mask.mm), and the
    // fullscreen colour's flags (bit 2: it ignores the mask)
    f32 remapMaskDefault = 0;              // +0x128 (group 0x400; 0x487E20 lerps it); the block's default is zeroed [I]
    f32 boxBlurMaskDefault = 1;            // +0x1E8 (the settings' default 1, 0x487390): the box blur isn't drawn
    f32 fullscreenMaskDefault = 0;         // +0x2EC (group 0x8000000; 0x487FB0 lerps it)
    u32 fullscreenFlags = 1;               // +0x2E4 (0x487FB0 ORs the two sides')
    u32 fullscreenColor = 0;               // +0x2E8, bytes R, G, B, A (group 0x8000000)
    f32 fullscreenRgba[4] = {};            // the same as floats, as the cross-fade blends it
    // The camera block (group 0x10, copied whole from the group's winner, 0x6A6940): the clip
    // planes, the view's object distance (+0x358) and the objects' distance scale (+0x2F0).
    wor::RenderSettings::Camera camera;
    u32 refractionFlags = 0;               // +0x16C (group 0x200): 2 REFRACTION_MASK, 8 half size
    // The border (group 0x20000000, settings +0x748..+0x750): the cinematics' bars, drawn over the
    // view's finished image (encodeBorder)
    struct Border {
        u32 enabled = 0;   // +0x748: the two sides' OR'ed
        f32 size = 0;      // +0x74C: per cent of the height, each bar
        f32 rgba[4] = {};  // +0x750 as floats (0xB607D0), as the cross-fade blends it
    } border;
};

// One source of render settings: a world modifier (global) or a render-parameter volume
// (weighted by where the camera is in its boxes).
struct SettingsSource {
    ViewSettings settings;
    u32 key = 0;               // a world modifier's render-parameter file (k3d::RenderParamsManager::Block::key)
    bool applied = true;       // applied at load (the header's flag 1)
    u8 priority = 0;
    u8 layer = 0;              // volumes stack by layer (+4)
    u8 viewports = 0xFF;       // the views it shows in when its groups have bit 0 (+2)
    u32 groups = 0;            // wor::RenderSettings::groups
    bool volume = false;
    u32 objectKey = 0;         // volumes: the object whose render-parameter modifier it is (setObjectPlacements)
    // volumes: the place of its block in k3d::Scene::renderParams (k3d::RenderParamsManager::Volume)
    u32 sceneIndex = 0;
    core::Mat4 worldToLocal;   // volumes: the object's inverse transform (the boxes are in its scaled space)
    f32 nearBox[3] = {}, farBox[3] = {};
};

// Parameter groups (wor::RenderSettings::groups) the engine resolves.
namespace Group {
constexpr u32 kColours = 0x2;         // ambient, light factor, environment intensity, rim colour
constexpr u32 kFog = 0x4;
constexpr u32 kAo = 0x8;             // separate from material RGBAO maps
constexpr u32 kCamera = 0x10;          // clip planes and object distances (+0xD4..+0xF8)
constexpr u32 kBloom = 0x80;           // also the depth fog, radius and feedback
constexpr u32 kDof = 0x100;
constexpr u32 kRemanence = 0x1000;     // effect bit 0x40
constexpr u32 kZoomBlur = 0x4000;
constexpr u32 kRefraction = 0x200;     // effect bit 0x8 and the flags +0x16C
constexpr u32 kAntiAliasing = 0x40;     // enables slot 1 from settings +0x1DC, not the mask bit
constexpr u32 kFullscreenColor = 0x8000000;
constexpr u32 kGrade = 0x400;         // colour remap + saturation
constexpr u32 kNoise = 0x800;
constexpr u32 kVignette = 0x4000000;
constexpr u32 kChromatic = 0x10000000;
constexpr u32 kBorder = 0x20000000;    // the cinematics' bars (settings +0x748)
}  // namespace Group

struct GpuMesh {
    id<MTLBuffer> vertices;
    id<MTLBuffer> indices;
    std::vector<k3d::MeshPart> parts;
    id<MTLBuffer> blend;  // a skinned mesh's k3d::BlendVertex stream (visual_items.mm), nil otherwise
};

// shaders/rabbids/SfxMat.metal feature bits (the SfxMat.fx defines).
namespace Sfx {
constexpr u32 kAnimatedTexture = 1u << 0, kAnimatedBlend = 1u << 1, kAnimatedLines = 1u << 2, kParticleTime = 1u << 3;
constexpr u32 kUvTransform = 1u << 4, kAlphaTest = 1u << 5, kDiffuseLighting = 1u << 6, kSpecularLighting = 1u << 7;
constexpr u32 kBump = 1u << 8, kBc5 = 1u << 9, kEncoded = 1u << 10, kDepthTransparency = 1u << 11;
constexpr u32 kNearFade = 1u << 12, kAngularFade = 1u << 13, kLightingToAlpha = 1u << 14, kInstanceColor = 1u << 15;
constexpr u32 kNoVertexRgb = 1u << 16, kFog = 1u << 17, kRefraction1 = 1u << 18, kRefraction2 = 1u << 19;
constexpr u32 kRefractionAddAlpha = 1u << 20, kRefractionMask = 1u << 21, kUv2Details = 1u << 22;
constexpr u32 kNoiseX = 1u << 23, kNoiseY = 1u << 24, kNoiseZ = 1u << 25;
constexpr u32 kSpriteHalfNormal = 1u << 26, kSpriteNoNormal = 1u << 27, kBoxEnv = 1u << 28;
constexpr u32 kFogToBlack = 1u << 29;  // blend states 0x27 / 0x28 carry fog mode 1 (0x5AFA10): fog colour (0, 0, 0)
constexpr u32 kPlanar1 = 1u << 30, kPlanar2 = 1u << 31;  // USE_PLANAR1 / USE_PLANAR2 (0x5A49D0)
constexpr u32 kSmog = 1u;  // SfxUniforms.features[3]: USE_SMOG (a forward layer that allows it)
}  // namespace Sfx

// shaders/rabbids/SfxMat.metal SfxUniforms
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
    f32 curveTables[12][4];
    f32 uvMat[6][4];
    f32 params[2][4];
    f32 color[4];
    f32 refractParam[4];
    f32 instanceColor[4];
    f32 sh[16];
    f32 lmScale[4];
    f32 lmOffset[4];
    u32 features[4];
    u32 lights[12];
    u32 lightCounts[4];
};

// A SplashRabbids layer (K3D_material_SplashRabbids): what the compile step 0x5017C0 and the
// key builder 0x503250 derive from its class data, and the per-frame state of 0x503580.
struct SfxMaterial {
    k3d::SplashParams p;
    bool frozen = false;          // layer header bit 0: the clock doesn't run
    u32 features = 0;             // Sfx:: bits (USE_FOG is added per frame when the view has fog)
    bool refraction = false;      // +0x1C0: blend 1 or 3, intensity > 0, refraction layer 1 set
    bool onlyRefract = false;     // tech_OnlyRefract
    bool lit = false;             // flags 0x180
    id<MTLTexture> diffuse, normal, encoded, refract1, refract2;
    id<MTLSamplerState> diffuseSampler;  // the diffuse's own address modes, nil for the default (wrap)
    std::shared_ptr<const k3d::Curve> curves[4];  // threshold, opacity, U, V
    f32 curveTables[12][4] = {};  // USE_PARTICLE_TIME: the curves as 4 linear segments (0x502560)
    f32 anim[4] = {}, noiseSpeed[4] = {}, noiseIntensity[4] = {}, noiseScale[4] = {}, animLines[4] = {}, fades[4] = {};
    f32 params[2][4] = {}, color[4] = {}, refractParam[4] = {};
    // per frame
    f32 clock = 0;                // +0x50
    f32 curvesNow[4] = {};        // f4_Curves
    f32 uvMat[3][8] = {};         // mat_UV1..3 at the UV clock
};

// shaders/postprocess/refraction_3DPass.metal feature bits (the refraction_3DPass.fx defines).
namespace Refr {
constexpr u32 kUvTransform = 1, kAnimatedTexture = 2, kAnimatedBlend = 4, kAlphaMask = 8;
}

// A K3D_material_Refraction layer: what its draw setup (0x4F48D0) derives from its class data.
// It draws only into the refraction effect's perturbation texture.
struct RefractionMaterial {
    id<MTLTexture> bump, mask;  // samp_Bump, samp_Mask (Internal/White when off)
    u32 features = 0;           // Refr:: bits
    f32 intensity = 0.2f;       // f4_BumpParams.x (+0x114)
    f32 columns = 16, speed = 1;  // f4_AtlasParams (+0x128, +0x12C)
    k3d::UvMapper uv[2];        // mat_UV1 (the distortion map), mat_UV2 (the mask)
};

// A K3D_material_LDRBloom layer (postprocess/LDRBloom_3DPass.metal): what its draw setup (0x4F1460)
// derives from its class data. It draws only into the bloom's batch buffer (ldr_bloom.mm).
struct LdrBloomMaterial {
    id<MTLTexture> texture;  // samp_Bloom: +0xD8 when it is used (+0x188) and set, else the white default
    f32 color[4] = {1, 1, 1, 1};  // PS_BloomColor (c7): the colour (+0x174..+0x180) times the intensity (+0x184)
};

// A K3D_material_PostProcessMask layer (postprocess/LDRBloom_3DPass.metal tech_RenderMask): what its draw setup
// (0x4F3C20) derives from its class data. It draws only into the post chain's mask texture (post_process_mask.mm).
struct PostProcessMaskMaterial {
    // samp_PostProcessMaskTex: +0xD8 when +0x1C8 is set (the loader never sets it), else the white default
    id<MTLTexture> texture;
    k3d::MaterialLayer::MaskDraw draw;  // f4_PostProcessMaskParams, the channels written, the blend state's choice
    // for the refresh (view80+8): the modes, MaterialLayer::maskViewBits
    k3d::MaterialLayer::PostProcessMask classData;
};

// shaders/postprocess/LDRBloom_3DPass.metal PostProcessMaskUniforms
struct PostProcessMaskUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 params[4];  // f4_PostProcessMaskParams (c6)
};

// shaders/postprocess/LDRBloom_3DPass.metal LdrBloomUniforms
struct LdrBloomUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 color[4];      // PS_BloomColor
    f32 bloomMul[4];   // VS_Global.f4_bloomMul (c6)
};

// shaders/postprocess/refraction_3DPass.metal RefractionUniforms
struct RefractionUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 uvMat[4][4];
    f32 atlas[4];
    f32 bumpParams[4];
    u32 features[4];
};

// shaders/material/ProjectorMaterial.metal feature bits (the ProjectorMaterial.fx defines).
namespace Proj {
constexpr u32 kDistFade = 1u << 0, kAngularFade = 1u << 1, kForce = 1u << 2, kAlphaTest = 1u << 3;
constexpr u32 kDiffuseLighting = 1u << 4, kSpecularLighting = 1u << 5, kDiffuse = 1u << 6, kBump = 1u << 7;
constexpr u32 kBc5 = 1u << 8, kUvTransform = 1u << 9;
}  // namespace Proj

// A K3D_material_Projector layer (projector_material.mm): what its draw setup (0x4FDDB0) derives from
// its class data. It draws only a material animation instance's projections.
struct ProjectorMaterial {
    k3d::MaterialLayer::Projector p;
    id<MTLTexture> diffuse, normal;  // samplers 4 and 5 (Internal/White when off)
    u32 features = 0;                // Proj:: bits
    u32 blend = 1;                   // its blend state 0x25..0x28 as the forward blend modes 1..4
    f32 diffuseColor[4] = {1, 1, 1, 1};  // f4_diffuseColor: slot 0's colour (+0x5C)
};

// shaders/material/ProjectorMaterial.metal ProjUniforms
struct ProjUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 worldToTexture[12][4];
    f32 projDirection[4][4];
    f32 uvMat[2][4];
    f32 distFade12[4];
    f32 distFade34[4];
    f32 globalFade[4];
    f32 thresholdSelfIllum[4];
    f32 diffuseColor[4];
    f32 specParam[4];
    f32 viewI[3][4];
    f32 sh[4][4];
    u32 features[4];
    u32 lights[12];
    u32 lightCounts[4];
};

// The forward lights a SplashRabbids draw gets (VS c55..: up to 3 omni and 6 spot) and its two
// box environment lights (BOX_ENV0/1).
struct ForwardLights {
    u32 index[12] = {};
    u32 omni = 0, spot = 0;
    u32 env[2] = {};  // light index + 1, 0 = none
};

struct GpuMaterial {
    id<MTLTexture> diffuse;
    id<MTLSamplerState> diffuseSampler;  // the diffuse's own address modes, nil for the default (wrap)
    id<MTLTexture> uv1Params;  // nil: no specular
    id<MTLTexture> rgbao;      // nil: no AO / self-illumination
    id<MTLTexture> normalMap;  // nil: vertex normal
    k3d::AlphaMode alpha = k3d::AlphaMode::Opaque;
    u32 blendMode = 1;                   // forward BasicRabbids: +0x58, blend states 0x25..0x28
    // forward BasicRabbids: the +0x50 flags FW_ps_Main reads (DrawUniforms.forward.x)
    u32 forwardFlags = 0;
    f32 alphaThreshold = 0.5f;
    bool shadowMask = false;  // the spot shadow maps alpha-test it (flag 0x40 and a diffuse; 0x4FF6A0, 0x500D50)
    f32 diffuseMultiplier[4] = {1, 1, 1, 1};
    f32 rimParams[4] = {4, 1, 0.5f, 0};  // f4_RimParams
    u32 features[4] = {};                // DrawUniforms.features
    bool basicOpaque = false;            // material/basicOpaque.fx, tech_CreateGBufMono
    bool basicXyzMapping = false;        // material +0x218, USE_XYZ_MAPPING (0x49AB40)
    k3d::UvMapper basicUv;               // its diffuse mapper, including planar gizmos
    bool vertexTransparency = false;     // material/vertexTransparency.fx, lit technique
    bool vertexNoLighting = false;
    f32 vertexSelfIllum[3] = {0, 0, 0};
    bool selfIllum = false;              // material/selfIllumOpaque.fx, tech_RenderSelfIllum
    f32 basicLightParams[4] = {12, 0, 1, 0};
    f32 selfIllumColor[4] = {1, 1, 1, 1};
    f32 selfIllumMaskColor[4] = {1, 1, 1, 1};
    f32 selfIllumThreshold = 0.5f;
    bool selfIllumMask = false;
    bool selfIllumOpacityMask = false;
    id<MTLTexture> selfIllumMaskTexture;
    // CrackDirt decals (uv1Params holds the specular map, normalMap the bump map)
    bool decal = false;
    u32 decalBlend = 0;                  // 0 alpha blend, 1 additive, 2 multiply
    u32 decalTargets = 0;                // 1 albedo, 2 light params, 4 normal
    u32 features2[4] = {};               // DrawUniforms.features2 (x: instance colour bits; y, z, w)
    f32 uvScale[2] = {1, 1};
    f32 decalDiffuse[4] = {1, 1, 1, 1};
    f32 decalSpecular[4] = {};
    f32 decalAlpha[4] = {};
    f32 fadeNear = 0, fadeFar = 0;
    // SkyMat (skyMat.fx): drawn unlit after the fog, with PS_ElemConst c0..c15 (0x4D6740)
    bool sky = false;
    f32 skyConst[16][4] = {};
    u32 skyFlags = 0;                    // bits 0-3 USE_LAYER0..3, 4 USE_SKY_SUN, 5 USE_HALO, 6 USE_COLORBACK
    id<MTLTexture> skyLayers[4];
    // SplashRabbids (rabbids/SfxMat.metal): blend 0 in the G-buffer, the rest in the forward pass
    std::shared_ptr<SfxMaterial> sfx;
    // K3D_material_Refraction (postprocess/refraction_3DPass.metal): drawn into the refraction
    // effect's perturbation texture only
    std::shared_ptr<RefractionMaterial> refraction;
    // K3D_material_LDRBloom (postprocess/LDRBloom_3DPass.metal): drawn into the bloom's batch buffer only
    std::shared_ptr<LdrBloomMaterial> ldrBloom;
    // K3D_material_PostProcessMask (the same file's tech_RenderMask): drawn into the post chain's mask texture only
    std::shared_ptr<PostProcessMaskMaterial> postProcessMask;
    // K3D_material_Projector (material/ProjectorMaterial.metal): a run-time item's projections, forward
    std::shared_ptr<ProjectorMaterial> projector;
    // SmogRabbids (rabbids/smog.metal): drawn into the smog buffer
    bool smog = false;
    u32 smogMode = 0;
    f32 smogNoise[3] = {};   // scale, speed, intensity (+0x80, +0x78, +0x7C)
};

// shaders/material/skyMat.metal SkyUniforms
struct SkyUniforms {
    f32 c[16][4];
    u32 flags[4];
};

struct DrawItem {
    const GpuMesh* mesh;
    const k3d::MeshPart* part;
    const GpuMaterial* material;
    id<MTLTexture> lightmap;  // nil: SH or ambient only; an RNM set's RNM1 (stage 9)
    DrawUniforms uniforms;
    core::Vec3 center;        // for back-to-front sorting of blended draws
    f32 radius = 0;           // bounding sphere around the world box, for frustum culling
    u32 objectKey = 0, mtaKey = 0;  // where it comes from (ZD_PICK)
    int layer = 0;
    u8 zList = 3;            // the .vii's u8_ZList: the transparent list sorts by it first
    u8 cull = 0;             // 0 none, 1 back faces, 2 back faces of a mirrored instance (0x5A8540)
    u8 mirrorAxes = 0;      // .vii bits 1, 2 and 4, reapplied when a scene item moves
    u8 lightMask = 0xFF;     // the .vii's light mask, for picking forward lights
    bool castsShadow = true; // the .vii's draw mask 0x400000
    u8 spotShadow = 0;       // how it reaches the spot shadow maps: 0 not, 1 the mesh's depth batch, 2 its material
    f32 bvRadius = 0;        // the geometry's bounding sphere (0xB66420: the farthest vertex from the box
                             // centre), which the forward pick uses unscaled (0xB669F0); 0: use radius
    i32 lodGroup = -1;       // a level of a LOD set's instance (Renderer lodGroups), drawn when it's the one picked
    u8 lodLevel = 0;
    u32 sectors = 0;         // its object's sectors: index into Impl::sectorLists (0: sector 0)
    // The render instance (the exe's item) it belongs to: a view's list draws an item's draw records
    // together (0x480EF0) and sorts the item as one entry (0x4A9F40). The parts and layers of an
    // instance share an id; a mesh particle has none: it belongs to its emitter's mesh item (`system` and
    // `emitterIndex`, `meshItem` the mesh's index + 1), a child of the particle system's item that the lists
    // add after it and key on its own (vfx/particles.h, meshItemCentre)
    u32 item = 0;
    const vfx::ParticleSystem* system = nullptr;
    u32 emitterIndex = 0;
    u32 meshItem = 0;
    // The draw record's mask bit 0x4000 (0x5A6200: the pass's depth-tested state, else the pass's
    // state 0, which compares ALWAYS and writes no depth): clear in one shipped .vii
    // (AsymetricExclusionZone, 0x014E0235)
    bool depthTest = true;
    // The stencil its G-buffer draw writes (the list's begin 0x4BCD00 -> 0x5AF770): depth-stencil
    // state 3, reference 0x81, for an instance draw mask with 0x1000000 (it takes the texture
    // projectors, which test bit 0x80), else state 2, 0x01 (gbufferStencilOf)
    u8 stencil = 0x01;
    // A run-time object's skinned draw (visual_items.mm): its palette (3 float4 per skin bone), nil
    // otherwise; and the viewport's MaxZ it takes (the render instance's +0xBC, draw mask 0x100)
    id<MTLBuffer> palette = nil;
    u32 paletteBytes = 0;    // what of it the draw reads
    f32 maxZ = 1;
    // A run-time object's layer of a material animation instance (k3d/material_anim/material_anim.h): its
    // SplashRabbids values (f4_Curves at its own clock, f4_Color.w), which replace the material's
    const k3d::MatAnimDraw::Layer* matAnim = nullptr;
    // A scene instance's visual and meshes, for the level objects the engine's world runs, whose
    // draws follow them (setObjectPlacements, scene.mm): its .vii, this draw's mesh, its instance's
    // first mesh (where the SH were sampled), whether it takes SH from the probe cloud (a dynamic
    // object without a lightmap), and whether its visual is out of the visibility manager
    // (MDF_ControlRenderSet, or its object not rendered from load: k3d::Scene::hiddenInstances; in
    // no view, like an item of no reached sector)
    u32 viiKey = 0, meshKey = 0, instanceMeshKey = 0;
    bool dynamicSh = false;
    u64 placedAt = 0;        // placementSeq when setObjectPlacements last moved it: the shadow maps that keep it redraw
    bool hidden = false;
    // Its render instance's viewport bits (+0x1C: the .vii's viewportVisibilityFlags, then its
    // object's OBJ_SetViewportVisibility, setObjectPlacements), which a view's collection tests
    // against the view's masks (0x47D820: viewShown)
    u32 viewports = 0xFFFF;
    // The settings' precomputed-light group whose factor scales its lightmap's scale and offset or
    // its SH (k3d::DrawInstance::precompGroup; Renderer::Impl::precompFactor)
    u8 precompGroup = 0;
    // Its render instance's bounding volume is a box (a visual's stored box, or the one around its points):
    // the forward light pick tests the lights against that box's world box (0x4CF280, the volume's vt+0x38;
    // boundsMin / boundsMax), not a sphere. A sphere volume or a run-time visual keeps the sphere path.
    bool boxVolume = false;
    core::Vec3 boundsMin, boundsMax;
    // Its render instance's view distance (+0x64: k3d::cullDistance of its volume, matrix and the .vii's factor
    // +0xA8; 10000 without a volume), which a view with flag 8 caps its far distance at (0x47D820, itemFar)
    f32 viewDistance = 10000;
    f32 farCullFactor = 1;
    // An RNM lightmap set's RNM2 and RNM3 (stages 10 and 11; `lightmap` is RNM1 and the uniforms' lmScale.w is 2),
    // nil for a plain lightmap
    id<MTLTexture> lightmapRnm[2] = {nil, nil};
};

// A box volume's world box under a matrix (0xB70350, the volume's vt+0x38): its centre through the matrix, its
// half-extents the box's half-size through the absolute values of the matrix's rows.
inline void volumeWorldBox(const core::Mat4& m, const k3d::RenderMesh::Volume& v, core::Vec3& lo, core::Vec3& hi) {
    const core::Vec3 c = m.transformPoint(v.center);
    const core::Vec3 h{std::fabs(m.m[0]) * v.half.x + std::fabs(m.m[4]) * v.half.y + std::fabs(m.m[8]) * v.half.z,
                       std::fabs(m.m[1]) * v.half.x + std::fabs(m.m[5]) * v.half.y + std::fabs(m.m[9]) * v.half.z,
                       std::fabs(m.m[2]) * v.half.x + std::fabs(m.m[6]) * v.half.y + std::fabs(m.m[10]) * v.half.z};
    lo = c - h;
    hi = c + h;
}

inline void copyMatrix(const core::Mat4& m, f32 out[16]) { std::copy(std::begin(m.m), std::end(m.m), out); }

// The G-buffer's stencil reference for an instance's draw mask (DrawItem::stencil). The draw's
// flags are the view's mask (0x47F5E0: (mask | 0xFEB9BDCA) & renderer +0x270 | mask & 0xFEB9BDCA;
// +0x270 is 0x014E4235, 0x475BE0), which keeps bit 0x1000000 as the instance's; with it the G-buffer
// list's draw takes depth-stencil state 3 (reference 0x81) over state 2 (0x01): 0x5AF770 picks the
// list's +0x228 / +0x22C over +0x220 / +0x224 by DAT_00D9B558 = 0x1000000 (0x475BE0), and the
// list's begin (0x4BCD00) sets those to states 3 and 2. Level geometry has the bit (25,401 of the
// 27,446 .vii, 0x014E4235); characters, the first-person arms, the held weapons, the gore pieces
// and the physics props don't (0x004E4235, 0x000E4335), and the puppets clear it on their own
// visuals (rabbids::Puppet::puppetReset).
inline u8 gbufferStencilOf(u32 drawMask) { return (drawMask & 0x1000000) ? 0x81 : 0x01; }

// Must match GpuSpriteUniforms in shaders/material/GPUSprite.metal (render/metal/gpu_sprites.mm)
struct GpuSpriteUniforms {
    f32 viewProj[16];
    f32 fades[4], extrusionDir1Anim[4], extrusionDir2[4], accelPosRot[4], subSprScale[4], extCoefOp[4];
    f32 globalColor[4], cosSeries[4], sinSeries[4], animConst[4], scaleSpeed[4], fadeInOut[4];
    f32 params[2][4];
    f32 color[4];
    f32 extraParam[4];
    u32 features[4];
};

}  // namespace detail
using namespace detail;

struct Renderer::Impl {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> gbufferOpaque, gbufferMask, basicOpaquePass, lighting, shadow, shadowMask;
    id<MTLRenderPipelineState> forwardBasic[5];  // rabbids/basic.metal tech_Forward, by blend mode 1..4
    id<MTLRenderPipelineState> vertexTransparencyPass, vertexNoLightingPass, selfIllumPass;
    id<MTLRenderPipelineState> scenePass, downscale, bloomBrightpass, bloomBlur, postPass, flarePass, gammaPass;
    // A display entry's view drawn into its rectangle (zd/core/display_view.metal) from displayTarget,
    // the view rendered at the window's size (renderer.mm, encodeDisplayView)
    id<MTLRenderPipelineState> displayViewPass;
    id<MTLTexture> displayTarget;
    // The TV view's image before its FIRe players and 2D text (encode), which a display entry's
    // rectangle shows where its view drew nothing (docs/deviations.md T250)
    id<MTLTexture> tvViewCopy;
    id<MTLTexture> gammaTarget;
    // The game's viewport in a window of another aspect (k3d/display_viewport.h): the whole frame is
    // drawn at the viewport's size into viewportTarget, then set into the window over the uncovered
    // part's colour by viewportPass (zd/core/gamma.metal, ps_DisplayViewport)
    id<MTLRenderPipelineState> viewportPass;
    id<MTLTexture> viewportTarget;
    f32 displayGamma = 1.0f;
    id<MTLRenderPipelineState> dofFirst, dofBorder, dofBlur, zoomBlurPass;
    id<MTLRenderPipelineState> aaPass, postPassHdr, chromaticPass, fogPass, skyPass;
    id<MTLComputePipelineState> flareVisibilityPass;
    id<MTLComputePipelineState> dirtRestorePass;  // cs_restore_lens_dirt
    std::unordered_map<u32, id<MTLTexture>> restoredDirts;  // deviations.md #3, by texture key
    id<MTLRenderPipelineState> flareQueryPass;
    id<MTLBuffer> flareHits;        // per flare: 1 when a pixel of its box passed the depth test this frame
    id<MTLBuffer> flareVisibility;  // one float per flare, kept across frames (0xC13C60's +0x84)
    std::vector<u8> flareSeen;      // per flare: collected by this view (encodeLensFlareQueries)
    std::vector<GpuLensFlare> flares;
    std::unordered_map<u32, id<MTLTexture>> rawTextures;  // textures uploaded without the sRGB decode
    id<MTLRenderPipelineState> decalPipelines[3][8];  // [GpuMaterial::decalBlend][decalTargets]
    id<MTLDepthStencilState> depthWrite, depthOff, depthDecal, depthAlways;
    id<MTLSamplerState> sampler, shadowSampler, pointWrapSampler, clampSampler;
    id<MTLTexture> white;
    id<MTLTexture> blackCube;
    // Environment lights (types 6-8). A light with a cubemap (.tex) uses it; one without gets a
    // cube captured at run time (0x4B13C0) from a pool of ten (0x4C4310), redrawn only when its
    // cube was taken by another light.
    struct EnvLight {
        u32 light = 0;               // in lights
        std::shared_ptr<const k3d::Light> data;
        std::string name;            // its object's
        id<MTLTexture> baked;        // the light's cubemap; nil: captured at run time
        core::Vec3 capturePosition;  // the object's position + t_OffsetRendering (0x4B2C90)
        f32 reach = 0;               // the visibility test's sphere (< 0: everywhere)
        i32 pool = -1;               // its captured cube, valid while that entry's serial is still `serial`
        u32 serial = 0;
    };
    std::vector<EnvLight> envLights;
    struct EnvCube {
        id<MTLTexture> texture;  // RenderTargetID_EnvLightCubeTexture: A8R8G8B8, 128², 5 levels
        u64 lastUsed = 0;        // the frame it was last listed (0x4C41B0)
        u32 serial = 0;          // bumped each time it's handed to a light
    };
    static constexpr u32 kEnvPoolSize = 10;
    EnvCube envPool[kEnvPoolSize];
    id<MTLTexture> envCaptureLevels[5];  // RenderTargetID_EnvLight: A2R10G10B10 cubes of 128, 64, 32, 16 and 8
    id<MTLRenderPipelineState> envPackPass, envFilterPass, envCopyPass;
    u64 envFrame = 0;
    bool envCapture = true;               // ZD_NO_ENV_CAPTURE=1: lights without a cubemap draw nothing
    std::vector<id<MTLTexture>> envCubeOf;     // per light, this frame: its cubemap (baked or a valid capture), or nil
    std::vector<id<MTLTexture>> frameEnvMaps;  // this frame's list of environment lights' cubemaps (misc.z - 1)

    std::unordered_map<u32, GpuMesh> meshes;
    std::unordered_map<u32, f32> bvRadii;  // per mesh: DrawItem::bvRadius
    std::unordered_map<u32, id<MTLTexture>> textures;
    std::unordered_map<u32, id<MTLSamplerState>> addressSamplers;  // by (U << 8 | V), see textureSampler
    struct VideoTexture {
        std::unique_ptr<bink::Player> player;
        const bink::Frame* eventFrame = nullptr;
        id<MTLTexture> planes[4];  // Y, Cr, Cb, optional alpha (0x4B62B0)
        id<MTLTexture> rgb;
        bool dirty = false;
    };
    std::unordered_map<u32, VideoTexture> videoTextures;
    VideoTexture fullScreenVideo;
    std::vector<eve::EventVideoFrame> eventVideoFrames;
    id<MTLRenderPipelineState> binkPass;
    id<MTLRenderPipelineState> binkTexturePass;
    u32 bootImageKey = 0;
    f32 bootImageAlpha = 0;
    id<MTLRenderPipelineState> bootImagePass;
    id<MTLRenderPipelineState> borderPass;
    MTLPixelFormat borderPassFormat = MTLPixelFormatInvalid;
    ViewSettings::Border tvBorder;  // the TV view's border as its last encodeView resolved it
    std::unordered_map<u64, GpuMaterial> materials;  // by (layer << 32) | .mta key
    const k3d::Scene* warmScene = nullptr;
    u64 warmGeneration = 0;
    std::vector<u32> warmMeshes, warmLightmaps, warmMaterials;
    std::vector<u32> warmVisuals;  // Scene::kitVisuals: the .vii keys of the objects the gamecode spawns
    std::vector<u32> warmKitMaterials;  // their parts' materials
    size_t warmMeshAt = 0, warmLightmapAt = 0, warmMaterialAt = 0, warmVisualAt = 0, warmKitMaterialAt = 0;
    const k3d::Scene* warmedScene = nullptr;  // the scene whose prewarm ran to its end (the next setScene)
    void warmKitVisual(u32 viiKey, k3d::Assets& assets);  // (resources.mm)
    void warmMaterial(u32 mtaKey, k3d::Assets& assets, bool kit = false);
    size_t warmSteps = 0;
    double warmMaxStepMs = 0;
    GpuMaterial fallbackMaterial;
    // The resources of the level states before the current one (resource_sweep.mm): at the start of a
    // new state's preparation everything cached is a candidate, what the state asks for in the
    // meantime is struck off, and some frames after the state runs what no draw holds is let go
    struct SweepCandidates {
        std::unordered_set<u64> materials;  // by materials' key
        std::unordered_set<u32> meshes, skinnedMeshes, textures;
    } sweepCandidates;
    const k3d::Scene* sweepScene = nullptr;  // the scene whose preparation began a sweep (not yet set)
    bool sweepArmed = false;
    u32 sweepFrames = 0;  // frames since the state was set
    void sweepBegin(const k3d::Scene& scene, k3d::Assets& assets);
    void sweepKeepMesh(u32 key) { sweepCandidates.meshes.erase(key); }
    void sweepKeepMaterial(u32 mtaKey, int layer) { sweepCandidates.materials.erase((u64(u32(layer)) << 32) | mtaKey); }
    void sweepKeepTexture(u32 key) { sweepCandidates.textures.erase(key); }
    void sweepStep();  // once a frame (advance)
    void sweepRun();
    std::vector<DrawItem> opaque, mask, decals, blend, skies;
    std::vector<DrawItem> sfxOpaque;  // SplashRabbids blend mode 0 (tech_GBuffer)
    // The refraction list (view80+0x1244, pass bit 0x10): the K3D_material_Refraction layers
    std::vector<DrawItem> refractionItems;
    id<MTLRenderPipelineState> refractionPass, refractionParticlePass;  // refraction_3DPass.fx tech_Refraction
    id<MTLTexture> perturbationRT;   // RefractionPerturbationTex (A8R8G8B8, full size)
    // The LDR bloom list (view80+0x12D0, pass bit 0x100000): the K3D_material_LDRBloom layers, drawn by the
    // bloom pass (0x4BAC30) into "po_TempBloomTex", the batch buffer (ldr_bloom.mm)
    std::vector<DrawItem> ldrBloomItems;
    // LDRBloom_3DPass.fx tech_RenderBloom3D; tech_Copy added
    id<MTLRenderPipelineState> ldrBloomDraw, ldrBloomComposite;
    id<MTLTexture> ldrBloomRT;       // po_TempBloomTex as the batch buffer (A8R8G8B8, the view's size)
    // The post-process mask list (view80+0x12E8, pass bit 0x80000): the K3D_material_PostProcessMask layers (the scene's
    // here, a run-time item's in itemPostProcessMask), drawn by 0x4B8950 into "PostProcessMaskTex" (post_process_mask.mm).
    // One pipeline per colour-write mask (0x4F3E90's 16 states), and the blend state of the +0x17C = 4 layers; rigid, skinned
    std::vector<DrawItem> postProcessMaskItems;
    id<MTLRenderPipelineState> postProcessMaskDraw[2][17];
    id<MTLTexture> postProcessMaskRT;  // PostProcessMaskTex (A8R8G8B8, the scene's size)
    // view80+8: the channels the mask layers write, set by their refreshes (0x4F42C0)
    u32 postProcessMaskBits = 0;
    // Spot shadow-map casters (pass 2, 0x5A6580): solid, and alpha-tested
    std::vector<DrawItem> shadowSolid, shadowMasked;
    // SplashRabbids casters with alpha test or noise (rabbids/SfxMat.metal ZOnly_vs_Main): mode 0
    // the layer's own tech_ZOnly with SHADOW_MAP, 1 tech_ShadowMapDB with USE_MASK. Their clocks
    // run, so the maps are redrawn every frame when there are any (as the original always does).
    struct SfxCaster {
        DrawItem item;
        u32 mode = 0;
    };
    std::vector<SfxCaster> shadowSfx;
    id<MTLRenderPipelineState> shadowSfxPass;
    // Particles: the same SplashRabbids pipelines with FW_vs_Main_Particle and the CPU-built quads.
    id<MTLRenderPipelineState> psfxForward[5], psfxOnlyRefract, psfxCopy, psfxGBuffer;
    const vfx::ParticleWorld* particleWorld = nullptr;
    struct EmitterGpu {                // per emitter: its instance constants
        DrawUniforms uniforms{};
        f32 radius = 1;                // half the bounds' diagonal, for picking forward lights
        std::vector<const GpuMaterial*> layers;  // the SplashRabbids layers it draws with
        std::vector<const GpuMaterial*> refractionLayers;  // its K3D_material_Refraction layers
        // Mesh particles: per mesh, a draw per part and material layer, placed per particle
        std::vector<std::vector<DrawItem>> meshItems;
        k3d::SectorList sectors;       // its system's object's sectors
        u8 stencil = 0x01;             // its G-buffer draws' stencil, by the .par's draw mask (DrawItem::stencil)
    };
    std::unordered_map<const vfx::Emitter*, EmitterGpu> emitterGpu;
    // The run-time objects' systems (setRuntimeParticles) and their emitters' constants, made again
    // with every call (an emitter's address can be a new one's)
    std::vector<vfx::ParticleItem> runtimeParticles;
    std::vector<k3d::TrailItem> runtimeTrails;
    std::vector<const k3d::EffectModifier*> runtimeEffects;
    id<MTLRenderPipelineState> trailPass;
    struct TrailVertex {
        f32 position[3];
        f32 uv[2];
        u8 color[4];
    };
    struct TrailUniforms {
        f32 uv[8];
        f32 color[4];
    };
    struct TrailDraw {
        u32 first = 0, count = 0;
        u8 zList = 3;
        core::Vec3 center;
        id<MTLTexture> diffuse = nil;
        TrailUniforms uniforms{};
    };
    id<MTLBuffer> buildTrails(const Camera& cam, std::vector<TrailVertex>& vertices, std::vector<TrailDraw>& draws);
    struct EffectDraw {
        u32 first = 0, count = 0;
        u8 zList = 3;
        core::Vec3 center;
        const GpuMaterial* material = nullptr;
        DrawUniforms uniforms{};
    };
    id<MTLBuffer> buildEffects(const Camera& cam, std::vector<vfx::ParticleVertex>& vertices,
                              std::vector<EffectDraw>& draws);
    // The GPU sprite packs (render/metal/gpu_sprites.mm, shaders/material/GPUSprite.metal): the
    // world's manager (setSpritePacks), whose drawn packs' expired sprites the draw drops
    k3d::zd_SpritePackManager* spritePacks = nullptr;
    id<MTLRenderPipelineState> gpuSpritePass[5];  // by blend: 0 none, 1..4 the blend states 0x25..0x28
    struct GpuSpriteDraw {
        u32 first = 0, count = 0;  // sprites in the frame's buffer
        u8 zList = 3;              // the pack's item's u8_ZList (+0x92 of 0x4D0790's 0x30001 at +0x90)
        core::Vec3 center;         // its box's
        u32 blend = 1;
        id<MTLTexture> diffuse = nil;
        GpuSpriteUniforms uniforms{};
    };
    id<MTLBuffer> buildGpuSprites(const Camera& cam, std::vector<k3d::SpriteRecord>& sprites,
                                  std::vector<GpuSpriteDraw>& draws, bool viewFog);
    std::unordered_map<const vfx::Emitter*, EmitterGpu> runtimeEmitterGpu;
    EmitterGpu emitterGpuMake(const vfx::Emitter& e, const k3d::SectorList& sectors, u32 drawMask, k3d::Assets& assets);
    const EmitterGpu* emitterGpuFind(const vfx::Emitter* e) const;
    // Whether the view collects a particle system's item (0x47D820: its viewport bits, then its volume object
    // through its matrix against the volumes its sectors were reached through, 0xB70D30); its mesh items follow it
    bool particleItemSeen(const vfx::ParticleSystem& system, const k3d::SectorList& sectors) const;
    std::vector<k3d::SceneLight> probeClouds;  // active point clouds for the scene and run-time draws
    id<MTLBuffer> quadIndices;       // 6 per quad: 0 1 2, 0 2 3
    u32 quadIndexCapacity = 0;       // quads
    u32 itemCounter = 0;             // the last DrawItem::item handed out
    // One particle draw this frame: a batch of quads with one material layer.
    struct ParticleDraw {
        const vfx::ParticleBatch* batch;
        const GpuMaterial* material;
        const EmitterGpu* gpu;
    };
    // SplashRabbids pipelines (rabbids/SfxMat.metal): forward by blend mode (0 = the refraction
    // composite, blend state 0), tech_OnlyRefract, tech_BackBufferCopy, tech_GBuffer
    id<MTLRenderPipelineState> sfxForward[5], sfxOnlyRefract, sfxCopy, sfxGBuffer;
    id<MTLDepthStencilState> depthLessEqualWrite;  // tech_BackBufferCopy: LESSEQUAL with depth writes (0x163C)
    std::vector<std::shared_ptr<SfxMaterial>> sfxMaterials;
    std::vector<f32> lightRadius;  // per light: the far radius (omni, spot), for picking forward lights
    std::vector<u32> lightRenderMask;  // per light: mu32_EditableRenderMask (0x4000 deferred list, 0x8000 forward list)
    std::vector<u8> lightMaskOf;       // per light: its light mask (LIG+0xAC), against the draws' .vii masks
    // This frame's forward light list (the per-view collection 0x4A93C0 fills view80+0x12AC): the
    // lights with render mask 0x8000 that reach the view, in collection order, as indices into
    // the frame's light buffer.
    struct ForwardCandidate {
        u32 index;
        LightBounds bounds;  // omni, spot (0x506800)
        u8 mask;             // the light's light mask
    };
    std::vector<LightBounds> lightBounds;  // per light (omni, spot): its bounding volume
    std::vector<ForwardCandidate> viewForward;
    const std::vector<GpuLight>* viewForwardLights = &lights;
    // The engine clocks (0x469930): the accumulated time (Trans_VS_Global.f4_Ambient.w) and the
    // UV modifiers' clock (0x5A58B0), both from the frame's clamped dt.
    f32 globalTime = 0, uvClock = 0;

    std::vector<GpuLight> lights;
    // A one-light placeholder bound as the frame's light list when the frame has no lights (the shaders read
    // the list only up to the counts and indices of the frame's lights, none then). The frame's lights go in a
    // buffer of the frame's own, taken in encodeView (FrameBuffers)
    id<MTLBuffer> lightBuffer;
    id<MTLComputePipelineState> lightCullPass;
    id<MTLBuffer> tileMasks;  // cs_cull_lights' output: per 16x16 tile, a bit per light (debug.lightCulling)
    // A shadowed spot's shadow map, one slice each. The camera (0x49D6C0, 0x4B4290) is fixed; the
    // resolution and the fade (+0x98) follow the camera every frame (updateShadowLevels).
    struct ShadowJob {
        core::Mat4 viewProj;
        core::Mat4 proj;         // the camera's projection (viewProj = proj x view)
        core::Vec3 position;
        u32 light = 0;           // its GpuLight in lights
        i32 shaft = -1;          // its ShaftJob, if it draws one
        f32 lodDist = 0;         // mf_ShadowLodDist (+0xC4)
        u8 maxLevel = 0;         // +0x92
        f32 biasTexels = 0;      // bAD / 64 x tan(bigAlpha): / resolution = the bias +0xD4 (= +0xD8)
        u32 resolution = 0;      // this frame's, 0 when the light has no shadow map (+0x93 < 0)
        bool redraw = false;     // the resolution changed since the map was drawn
        f32 fade = 1;            // +0x98
        f32 shaftColor[4] = {};  // the shaft's f4_Color before the fade
        f32 shaftPerMultiplier[4] = {};  // the same for a multiplier of 1 (a scene light's changes)
        f32 zNear = 0, zFar = 0; // the camera's clip planes (far / 100, far)
        // The sectors the caster collection reaches (0x4B4150): traversed from this map's
        // light camera with its frustum, every frame (updateShadowCasters)
        k3d::SectorView sectors;
        u64 casterSignature = 0;  // which casters that keeps, and their LOD levels shown; a change redraws the map
        u64 placementSeen = 0;    // placementSeq when it last looked at the kept casters' placements
        // What the run-time casters would draw into it this frame (updateShadowRedraws): its camera and the kept
        // casters' draws, hashed; and the same when it was last drawn
        u64 signature = 0, drawnSignature = 0;
        bool drawn = false;       // drawnSignature is a drawn map's
    };
    std::vector<ShadowJob> shadowJobs;
    // Lights an event track turns (eve/track_list.h, the Ravens Flat disco lights): their axes at load
    // and how many loops of the track have been applied.
    struct SpinningLight {
        u32 light = 0;          // in lights
        i32 shadow = -1;        // its ShadowJob
        core::Vec3 axes[3];     // the object's X, Y and Z axes at load
        eve::EventSpin spin;
        f32 bigAlpha = 0, farRadius = 0;
        i64 loops = -1;
    };
    std::vector<SpinningLight> spinningLights;
    std::vector<id<MTLTexture>> spotMasks;  // projected textures of shadowed spots (GpuLight.normalAtt.z - 1)
    id<MTLTexture> shadowMaps;
    bool shadowsDirty = false;
    RenderOptions options;
    std::vector<SettingsSource> sources;
    // setRenderParams: each block's settings as they were when the block was last resolved into the sources (by the
    // block's file key; emptied with the sources), and the keys it has handled in the current call
    std::unordered_map<u32, wor::RenderSettings> resolvedBlocks;
    std::vector<u32> resolvedThisCall;
    // setRenderParams' view; `updated` false: the static mix of the sources applied at load
    k3d::RenderParamsManager::View renderParams;
    // k3d::Scene::renderParams' index -> the place of its volume in `sources` (-1: not a source)
    std::vector<i32> volumeSources;
    id<MTLTexture> noiseTexture;
    u32 frameIndex = 0;
    // [I] T21: render-frame stand-in for 0x529FF0's update frame stamp (also the frame of frameBuffers)
    u64 shFrameStamp = 0;
    // The buffers the frame makes for itself (palettes, particle, trail, effect and sprite vertices), recycled
    FrameBuffers frameBuffers;
    // The view's precomputed-light factors this frame (its settings' +0xB0..+0xBC, 0x480D30), which
    // the visual's update gives each render instance by its group (0x529FF0, the instance's +0xC0)
    // and its constants scale the lightmap's scale and offset or the SH by (0x5AF630)
    f32 precompFactors[4] = {1, 1, 1, 1};
    f32 precompFactor(const DrawItem& d) const;
    static void scalePrecomp(DrawUniforms& u, f32 factor);
    // ZD_PROFILE (debug.profile): made the first time it's on and kept, since the frames in flight
    // report to it; `profiler` is it while it's on, null otherwise
    std::unique_ptr<GpuProfiler> profilerStore;
    GpuProfiler* profiler = nullptr;

    // The benchmark runs' offscreen frames (bench_support.mm): the three targets standing in for the
    // window's three drawables and the command buffers still on the GPU
    id<MTLTexture> benchTargets[3] = {};
    id<MTLCommandBuffer> benchFlight[3] = {};
    u64 benchFrames = 0;

    // Every pass goes through these: a label for GPU captures, and timestamps when profiling.
    id<MTLRenderCommandEncoder> beginPass(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* d, const char* label) {
        if (profiler) profiler->attach(d, label);
        id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:d];
        e.label = @(label);
        return e;
    }
    id<MTLComputeCommandEncoder> beginCompute(id<MTLCommandBuffer> cb, const char* label) {
        id<MTLComputeCommandEncoder> e =
            profiler ? [cb computeCommandEncoderWithDescriptor:profiler->computePass(label)] : [cb computeCommandEncoder];
        e.label = @(label);
        return e;
    }
    id<MTLBlitCommandEncoder> beginBlit(id<MTLCommandBuffer> cb, const char* label) {
        id<MTLBlitCommandEncoder> e =
            profiler ? [cb blitCommandEncoderWithDescriptor:profiler->blitPass(label)] : [cb blitCommandEncoder];
        e.label = @(label);
        return e;
    }
    // The debugging switches read every frame (renderer.h: ZD_DEBUG_VIEW, ZD_SECTION_Z, ZD_TONEMAP,
    // ZD_NO_BLOOM, ZD_NO_SFX, ZD_NO_PARTICLES, ZD_NO_REFRACTION, ZD_NO_LIGHT_CULL, ZD_NO_FRUSTUM_CULL,
    // ZD_NO_SECTORS, ZD_LOG_SECTORS, ZD_LOG_ITEMS, ZD_SMOG_SCALE, ZD_SHOW_COLLISION, ZD_SHOW_NAVMESH,
    // ZD_NAVMESH_DEPTH, ZD_PROFILE), filled from the environment in the constructor
    DebugSettings debug;

    id<MTLTexture> albedoRT, normalRT, precompRT, lightParamsRT, depthRT, hdrRT;
    id<MTLTexture> stencilRT;        // the G-buffer's stencil (kStencilFormat)
    // The G-buffer's draws: depthWrite, the stencil replaced by the draw's reference (DrawItem::stencil)
    id<MTLDepthStencilState> gbufferStencil;
    // The same without the depth test or depth writes, for a draw record whose mask lacks 0x4000 (the G-buffer
    // list's state 0: ALWAYS, no writes, 0x4BCD00, 0x5A6200)
    id<MTLDepthStencilState> gbufferStencilNoDepth;
    id<MTLTexture> copyRT;           // RenderTargetID_CopyBackBuffer: the scene under refracting objects
    id<MTLTexture> smogRT;           // smogBuffer (0x4BE2E0): per pixel the smog volumes' depth span and thickness
    id<MTLTexture> aoPosRT, aoRT, aoTempRT, aoResultRT;  // quarter-size work, full-size result; lazy
    id<MTLRenderPipelineState> aoPositionPass, aoComputePass, aoComputeAddPass, aoBlurPass, aoEdgePass, aoResolvePass;
    // Volumetric shafts (lighting/lightShaft.metal): per spot with flags 0x240 and a shadow map
    struct ShaftJob {
        f32 world[16], lightProj[16], lightPos[4], distFade[4], color[4];  // lightPos.w: the shadow map's resolution
        // f4_ModParam: x the speed modulator (x the shaft clock at draw time), y the scale modulator x 4
        f32 modParam[4];
        u32 misc[4];
    };
    std::vector<ShaftJob> shaftJobs;
    std::vector<id<MTLTexture>> shaftShapes;  // per job, its light's shape texture (+0xD4) or nil
    std::vector<id<MTLTexture>> shaftMods;    // per job, its light's modulation texture (+0xD8) or nil
    // The shafts' modulation clock (DAT_00D944C8): on each frame that draws a shaft, before the
    // first one, it advances by a tenth of TIME's dt and wraps at 100 (0x4C8510). frameDt is the
    // last advance()'s dt.
    f32 shaftClock = 0, frameDt = 0;
    id<MTLBuffer> shaftVertices, shaftIndices;
    u32 shaftIndexCount = 0;
    id<MTLRenderPipelineState> shaftPass, shaftBlurH, shaftBlurV, shaftComposite;
    id<MTLTexture> shaftRT, shaftTempRT;  // RenderTargetID_Shaft (w/4 x h/4, A2R10G10B10) and the blur's A8R8G8B8 temp
    bool shaftsThisFrame = false;
    id<MTLRenderPipelineState> smogObjectsPass, smogFinalPass;
    std::vector<DrawItem> smogItems;  // SmogRabbids volumes (their thickness scale: debug.smogScale)
    // the opaque scene's depth for soft edges (GBufferZRead), before the forward pass writes any
    id<MTLTexture> sceneDepthRT;
    // The depth the post chain reads: the G-buffer's (GBufferZRead), without the forward pass's
    // writes (refraction copies write depth): sceneDepthRT when it was copied this frame
    id<MTLTexture> postDepth;
    id<MTLTexture> sceneRT;          // tone-mapped scene, the post chain's source
    // Slot 17's downscaled scene (0x51C090), packed like the RGB10A2 scene: half, then quarter
    // size (bloomRT[0]). The bloom and DOF targets are A8R8G8B8, as on PC.
    id<MTLTexture> halfRT;
    // Remanence (slot 6, 0x5202E0): per view a half-size A8R8G8B8 accumulation buffer ("mpo_AccumulationBuffer", made
    // when the effect first runs and then kept), and the half-size scene of the last frame the downscaler kept for it
    // (0x51C460: while the effect was on); `remanenceTime` is the effect's +0x4C, the elapsed time up to the cap, which
    // the blend factor is, and `remanenceKept` the downscaler's +0x78 (the last run's mask had the effect)
    id<MTLTexture> remanenceAccum[4], remanencePrev[4];
    f32 remanenceTime = 0;
    bool remanenceKept = false;
    id<MTLRenderPipelineState> remanenceFirst, remanenceBlend;
    id<MTLTexture> aaRT, postRT;     // the post chain's pass 0 (AA) and pass 1 outputs when more passes follow
    id<MTLTexture> bloomRT[3];       // quarter size: downscaled scene, then the brightpass/blur ping-pong
    id<MTLTexture> zoomBlurRT;   // quarter size, packed scene RGB and opacity
    id<MTLTexture> dofRT, dofTempRT; // half size: DOF_result, DOF_temp
    id<MTLTexture> lensRT;           // half size, A8R8G8B8: lens flares (0x4BAC30's po_TempBloomTex, format 0)
    u32 bloomWidth = 0, bloomHeight = 0;
    int bloomResult = 0;             // which bloomRT holds the finished bloom
    bool bloomFeedbackPrev = false;  // feedback was on last frame (0x4BAC30 kept its bloom)
    id<MTLSamplerState> linearWrapSampler;
    // ZD_SRGB_COLOR_MAPS=1 also decodes the colour maps (the Wii U / gamma-pipeline look)
    bool srgbAllGammaTextures = false;
    bool firstLayerOnly = false;     // ZD_FIRST_LAYER=1 draws only the first active layer of each material (debug)
    u32 targetWidth = 0, targetHeight = 0;
    // Sector visibility (k3d/visibility.h, the view traversal 0x47DDD0): each frame the sectors
    // the camera reaches and through which volumes; an item (draw, light, particle system, lens
    // flare) shows only when one of its object's sectors is reached with it inside the volume
    // (0x47D820). ZD_NO_SECTORS=1 turns it off (debug.sectors); ZD_LOG_SECTORS=1 logs the camera's
    // sectors and what it sees whenever they change (debug.logSectors).
    const k3d::SectorSystem* sectorSystem = nullptr;
    k3d::SectorView sectorView;       // this frame's
    std::vector<k3d::SectorList> sectorLists{k3d::SectorList{}};  // DrawItem::sectors; 0 is sector 0 alone
    std::unordered_map<u32, k3d::SectorList> objectSectors;       // by object key: particles and flares
    std::vector<k3d::SectorList> lightSectors;  // per light in `lights`
    std::vector<u32> lightObjects;              // per light: its object (logs)
    std::string loggedHiddenLights;
    std::vector<i32> lightPair;       // per light: the sector pair (traversal order) it joins the view's lists through
    std::vector<u8> lightHidden;      // per light: not collected by the view this frame (its sectors, its viewports)
    // Per light: its item's viewport bits (+0x1C, the .lig's m_viewportVisibilityInitValue at its
    // reset, 0x505910), which the view's collection tests like a draw's (0x47D820: viewSees). Every
    // shipped light has 0xFFFF, so the minimap's picture in picture (0x100000) collects none
    std::vector<u32> lightViewports;
    std::vector<k3d::SectorList> flareSectors;  // per lens flare
    // ZD_LOG_ITEMS=1 (or =text: the items whose object's name contains it; debug.logItems): each
    // run-time item's parts as collected (LOD level, volume, G-buffer and shadow routes), whether
    // the main view draws each and why not, and whether each redrawn spot shadow map keeps it,
    // every frame
    bool logItem(u32 objectKey) const;
    void logItemDraw(const DrawItem& d, const char* pass, const Frustum& frustum) const;
    std::string sectorStatus, loggedSectors;

    bool sectorVisible(const DrawItem& d) const { return sectorVisible(d, sectorView); }
    // The view being drawn's masks (its display entry's +0x374 / +0x378, the CAM view's displays
    // +0x16C / +0x170, 0x614B80): a draw is collected when its viewport bits hold every bit of the
    // first and none of the second (0x47D820). Zero both (no session: every draw)
    u32 viewRequired = 0, viewExcluded = 0;
    // An item's viewport bits against them: every item the view collects is tested (0x47D820, the
    // sectors' lists hold the draws, the lights, the particle systems, the lens flares...). An item
    // whose file has none takes the render item's default, 0xFFFF (0x4C27D0's +0x88, 0x4D06D0's +0x1C)
    static constexpr u32 kItemViewports = 0xFFFF;
    bool viewSees(u32 viewports) const {
        return (viewports & viewRequired) == viewRequired && (viewports & viewExcluded) == 0;
    }
    bool viewShown(const DrawItem& d) const { return viewSees(d.viewports); }
    // A shadow map's caster: collected from the view being drawn (0x4B4150 runs 0x47DDD0 on the
    // current view, DAT_00D93DCC, with its masks: viewShown) in a sector the map reaches. (The second
    // mask's 0x40 for a light whose +0x91 is 2 or 3, 0x4B3F30, applies to no shipped light: T221)
    bool casterKept(const DrawItem& d, const k3d::SectorView& sectors) const {
        return viewShown(d) && sectorVisible(d, sectors);
    }
    bool sectorVisible(const DrawItem& d, const k3d::SectorView& view) const {
        // Tested with the item's world bounds (the mesh box through its matrix, scale included), like
        // the game's box volume test (0xB70D30: the .geo's stored box through the item's matrix); the
        // unscaled farthest-vertex sphere culled scaled objects at the view's edges (the Palace's
        // paintings are scaled up to 2.58). A hidden item (its visual taken out of the visibility
        // manager, 0x63F550) is in no view.
        if (d.hidden) return false;
        return view.accepts(sectorLists[d.sectors], d.center, d.radius);
    }

    // The level objects the engine's world runs (Renderer::setObjectPlacements, scene.mm): their
    // scene draws, found on their first placement, and what was applied to them last.
    struct PlacedObject {
        std::vector<DrawItem*> items;
        core::Mat4 transform;     // the matrix its draws have
        k3d::SectorList sectors;  // the sectors its draws are in
        u32 sectorList = 0;       // its own entry in sectorLists once its sectors changed (0: none yet)
        std::vector<u32> hidden;  // its hidden visuals
        std::vector<std::pair<u32, u32>> viewports;  // its visuals' viewport bits, as placed last
    };
    std::unordered_map<u32, PlacedObject> placedObjects;
    // The scene's omni items carried by a placed hierarchy child (door indicators).
    // Every shipped door-child light is omni; their .lig values stay fixed as the
    // hierarchy updates the item's position and sectors (0x62F250, 0x63F550).
    std::unordered_map<u32, std::vector<size_t>> placedOmniLights;
    // The static scene's registered lights still obey their level OBJ's render control.
    std::unordered_map<u32, std::vector<size_t>> placedStaticLights;
    // The scene's lens flares by their object (indices into flares): their registration and
    // intensity follow the object's lens flare modifiers (setObjectPlacements)
    std::unordered_map<u32, std::vector<size_t>> placedFlares;
    std::vector<u32> sceneLightMasks;
    // Per light: its .lig, its colour and the multiplier it's drawn with (the .lig's for a scene
    // light until its level object's light modifier changes it: setObjectPlacements, scene.mm)
    struct LightSource {
        u32 ligKey = 0;
        core::Vec3 rgb;
        f32 multiplier = 0;
    };
    std::vector<LightSource> lightSources;
    void staticLightMultiplierSet(size_t index, f32 multiplier);
    // The scene's lightmaps by .vii (its worlds' .lml entries: a visual instance's +0xC0), which a
    // run-time item drawing a level visual (a posed skin, a material animation) takes as the scene's
    // draw does (0x5297C0, visual_items.mm)
    struct LightmapKeys {
        u32 key = 0;      // the lightmap (an RNM entry's slot 1)
        u32 rnm[2] = {};  // an RNM entry's slots 2 and 3
    };
    std::unordered_map<u32, LightmapKeys> viiLightmaps;
    // A render instance's lightmap set (0x5297C0): the plain lightmap, or the three RNM maps (all three or none), with
    // the constants (PS_LMScale / PS_LMOffset from the first, lmScale.w 1, or 2 for an RNM set) set in `du`
    struct LightmapSet {
        id<MTLTexture> lightmap = nil;  // plain, or RNM1
        id<MTLTexture> rnm[2] = {nil, nil};  // RNM2, RNM3
    };
    LightmapSet lightmapSet(const LightmapKeys& keys, k3d::Assets& assets, DrawUniforms& du);
    u64 placementSeq = 0;  // counts the draws setObjectPlacements has moved (DrawItem::placedAt)
    void setObjectPlacements(const std::vector<k3d::ObjectPlacement>& placements);
    void placeItem(DrawItem& d, const core::Mat4& m);
    u32 sectorListIndex(const k3d::SectorList& s);
    void updateSectors(const Camera& cam, const core::Mat4& vp, f32 aspect, bool capture);

    // Shader libraries: one per shaders/<dir>/<name>.metal, as the game compiles each .fx on its
    // own (CMakeLists.txt builds shaders/<dir>/<name>.metallib in ZOMBI.app's Contents/Resources). Each
    // loads once, on its first function.
    std::string shaderDir;
    std::unordered_map<std::string, id<MTLLibrary>> shaderLibraries;

    id<MTLFunction> fn(const char* file, const char* name);
    id<MTLLibrary> shaderLibrary(const char* file);  // the library of shaders/<file>.metal
    id<MTLComputePipelineState> makeCompute(id<MTLFunction> f);
    id<MTLRenderPipelineState> makePipeline(id<MTLFunction> vs, id<MTLFunction> fs,
                                            std::initializer_list<MTLPixelFormat> colors, MTLPixelFormat depth,
                                            MTLVertexDescriptor* vd, bool blend = false,
                                            MTLPixelFormat stencil = MTLPixelFormatInvalid);
    id<MTLRenderPipelineState> makeDecalPipeline(id<MTLFunction> vs, MTLVertexDescriptor* vd, u32 blendMode, u32 targets);
    id<MTLRenderPipelineState> makeSfxPipeline(id<MTLFunction> vs, id<MTLFunction> fs, MTLPixelFormat color,
                                               u32 blendMode, MTLVertexDescriptor* vd);
    Impl(id<MTLDevice> dev, const std::string& shaderDir);

    static MTLPixelFormat kDepthFormatMtl() { return MTLPixelFormat(kDepthFormat); }

    id<MTLTexture> makeShadowMaps(u32 slices);
    id<MTLTexture> uploadTexture(const k3d::TextureData& t, bool srgb = false);
    id<MTLTexture> texture(u32 texKey, k3d::Assets& assets);
    id<MTLSamplerState> textureSampler(u32 texKey, k3d::Assets& assets);
    void uploadVideoPlanes(VideoTexture& video, const bink::Frame* frame);
    void encodeVideo(id<MTLCommandBuffer> cb);
    void encodeFullScreenVideo(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h);
    void encodeBootImage(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h);
    // 0x4B8F70 -> 0x4B9C20: the view's border, two bars over its finished image (view_settings.mm)
    void encodeBorder(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h);
    static bool neverInSceneColour(const k3d::MaterialLayer& layer);
    std::vector<int> drawnLayers(u32 mtaKey, k3d::Assets& assets);
    std::vector<const GpuMaterial*> refractionLayers(u32 mtaKey, k3d::Assets& assets);
    std::vector<const GpuMaterial*> ldrBloomLayers(u32 mtaKey, k3d::Assets& assets);
    std::vector<int> postProcessMaskLayers(u32 mtaKey, k3d::Assets& assets);
    std::vector<int> castShadowOnlyLayers(u32 mtaKey, k3d::Assets& assets);
    const GpuMaterial* gpuMaterial(u32 mtaKey, int layerIndex, k3d::Assets& assets);
    static void curveTable(const k3d::Curve* c, f32 value, f32 out[3][4]);
    void setupSfx(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets);
    void updateSfx(SfxMaterial& m, f32 dt);
    void setupRefraction(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets);
    void setupProjector(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets);
    void setupSky(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets);
    void setupDecal(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets);
    void addEnvLight(const k3d::SceneLight& sl, k3d::Assets& assets);

    static bool isEnvLight(const GpuLight& g) { return g.misc[0] >= 6 && g.misc[0] <= 8; }

    static f32 lightReach(const GpuLight& g);
    static f32 boxReach(const GpuLight& g);
    void cullLights(id<MTLCommandBuffer> cb, const std::vector<GpuLight>& frameLights, const Camera& cam,
                    const core::Mat4& proj, u32 w, u32 h);
    static GpuLight makeLight(const k3d::Light& l, core::Vec3 position, core::Vec3 direction);

    // The frame's lights are the scene's (setLights, once) followed by the run-time objects'
    // registered light items (Renderer::setLightItems, collectLightItems every frame): `lights`
    // and its per-light vectors, the shadow jobs, the projected textures and the shafts start
    // with the scene's, `sceneLights` of each.
    struct SceneLightCounts {
        size_t lights = 0, shadowJobs = 0, spotMasks = 0, shaftJobs = 0;
    } sceneLights;
    std::vector<k3d::LightItem> lightItems;
    k3d::Assets* assets = nullptr;  // setScene's, for the items' textures
    u32 shadowSlices = 1;           // shadowMaps' slices
    void recordLight(const k3d::SceneLight& sl, const k3d::Light& l);
    void addLight(const k3d::SceneLight& sl, const k3d::Light& l, k3d::Assets& assets);
    void collectLightItems();

    // The run-time objects' visual items (Renderer::setVisualItems; visual_items.mm): the
    // first-person body's parts, skinned with this frame's palettes. Their draws are made every
    // frame (collectVisualItems) into lists of their own, which the G-buffer and the spot shadow
    // maps draw after the scene's. A draw with a depth range (draw mask 0x100) draws with the
    // viewport's MaxZ below 1 (0x5A5B80), and the frame's depth readers then take a copy with the
    // range undone (zReadRT, encodeGBufferDepth).
    std::vector<k3d::VisualItem> visualItems;
    std::unordered_map<u32, GpuMesh> skinnedMeshes;  // by visual key: the skinned meshes' GPU data with blend
    std::vector<DrawItem> itemOpaque, itemMask, itemShadowSolid, itemShadowMasked;
    std::vector<DrawItem> itemPostProcessMask;  // their active PostProcessMask layers (the post-process mask list)
    std::vector<DrawItem> itemBlend;      // their forward SplashRabbids, forward BasicRabbids and Projector layers
    std::vector<DrawItem> itemSfxOpaque;  // their SplashRabbids layers of blend mode 0 (tech_GBuffer)
    std::vector<DrawItem> itemDecals;     // their CrackDirt layers (tech_CrackDirt_GM), after the scene's
    size_t sceneSectorLists = 1;   // sectorLists' size after setScene (the items' lists come after)
    bool itemDepthRange = false;   // a drawn item has a depth range this frame
    id<MTLRenderPipelineState> gbufferOpaqueSkinned, gbufferMaskSkinned, shadowSkinned, shadowMaskSkinned;
    id<MTLRenderPipelineState> sfxForwardSkinned[5];  // SfxMat's FW_vs_Main_Skinning, by blend mode
    id<MTLRenderPipelineState> sfxGBufferSkinned;     // FW_vs_Main_Skinning with GM_ps_Main
    id<MTLRenderPipelineState> forwardBasicSkinned[5];       // basic.metal's FW_vs_Main_Skinning, by blend mode 1..4
    id<MTLRenderPipelineState> decalPipelinesSkinned[3][8];  // GM_vs_Main_Skinning's, as decalPipelines
    id<MTLRenderPipelineState> projForward[5], projForwardSkinned[5];  // ProjectorMaterial's, by blend mode
    // A Projector layer's draw in the forward pass (projector_material.mm)
    void drawProjector(id<MTLRenderCommandEncoder> enc, const DrawItem& d, const Camera& cam, FrameStats& stats);
    id<MTLRenderPipelineState> gbufferDepthPass;  // zd/core/gbufferDepth.metal
    id<MTLDepthStencilState> depthAlwaysWrite;     // its depth: always written
    MTLVertexDescriptor* skinnedVertexDescriptor;
    // The depth the G-buffer's readers take (GBufferZRead's): depthRT, or zFixRT when the frame
    // drew items with a depth range
    id<MTLTexture> zReadRT, zFixRT;
    void collectVisualItems(f32 cameraDepthFactor);
    const GpuMesh* uploadSkinnedMesh(u32 key, const k3d::RenderMesh& mesh);
    // A run-time item's draw: drawItem, with the blend stream and palette of a skinned one and its
    // depth range over the viewport `w` x `h`.
    // `y0`: the viewport's top (a sun cascade's place in its atlas)
    void drawVisualItem(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats, bool bindTextures, u32 w, u32 h,
                        u32 y0 = 0);
    void encodeGBufferDepth(id<MTLCommandBuffer> cb);

    // The texture projectors (texture_projection.mm, the pass 0x4BD490; docs/gameplay/gore.md 6.3):
    // setTextureProjectors' copy, painted into the albedo and the light parameters after the
    // CrackDirt decals, before the lights
    std::vector<k3d::TextureProjector> textureProjectors;
    id<MTLRenderPipelineState> textureProjectionPass;
    id<MTLSamplerState> textureProjectionSampler;  // sampler state 8: bilinear, address 4
    // The stencil volume's draws (core/utils.fx tech_QuadStencil and tech_GeomStencil, colour
    // writes off) and their depth-stencil states: (0, 6) the rectangle's bit 0x02 cleared,
    // (1, 7) the volume inverting it where its faces fail the depth test, (0, 5) the projection's
    // test (0x4ABA00's table, renderer +0x14FC)
    id<MTLRenderPipelineState> quadStencilPass, geomStencilPass;
    id<MTLDepthStencilState> stencilClearVolume, stencilVolume, stencilProjection;
    id<MTLBuffer> boxMeshVertices, boxMeshIndices;  // the renderer's box mesh (+0x2F48, 0x4CE130(2.0))
    void setupTextureProjection();
    void setTextureProjectors(const std::vector<k3d::TextureProjector>& projectors);
    void encodeTextureProjection(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const core::Mat4& vp, FrameStats& stats);

    void buildShaftMesh();
    void collectForwardLights(const std::vector<GpuLight>& frameList, const Frustum& frustum);
    // `box`: the draw's volume is a box, tested as its world box (0x4CF280's path with the volume flag +4 bit 0 clear,
    // the lights' vt+0x4C); without, the bounding sphere (center, radius)
    ForwardLights pickForwardLights(core::Vec3 center, f32 radius, u8 mask, const core::Vec3* box = nullptr) const;
    // The pick for a scene draw: its box when it has one, else its bounding sphere
    ForwardLights pickForwardLightsFor(const DrawItem& d) const;
    void setLights(const k3d::Scene& scene, k3d::Assets& assets);
    static bool isBlank(const k3d::TextureData& t);
    ViewSettings resolveSettings(const wor::RenderSettings& rs, k3d::Assets& assets);
    void setViewSettings(const k3d::Scene& scene, k3d::Assets& assets);
    static ViewSettings neutralSettings();
    static f32 volumeWeight(const SettingsSource& v, core::Vec3 p);

    struct Weighted {
        const SettingsSource* src;
        f32 w;
    };

    static f32 layerWeights(std::vector<Weighted>& vols);

    static f32 lerp(f32 a, f32 b, f32 t) { return a + (b - a) * t; }
    static u32 lerpBytes(u32 a, u32 b, f32 t);
    static void blendGroup(u32 group, const ViewSettings& from, const ViewSettings& to, f32 b, ViewSettings& out,
                           const ViewSettings& neutral);
    static void compositeGroup(u32 group, const std::vector<Weighted>& vols, ViewSettings& c);
    // The settings of the view being drawn (viewIndex: its CAM view, 0 the TV's) at its camera `p`
    ViewSettings settingsAt(core::Vec3 p);
    void settingsFromFades(ViewSettings& s, f32* coverage, int* winnerPriority);
    ViewSettings blockSettings(u32 key, const std::vector<k3d::RenderParamsManager::Share>& shares, u32 group,
                               const ViewSettings& base, const ViewSettings& neutral);
    ViewSettings originSettings(const k3d::RenderParamsManager::Origin* origin, u32 group, const ViewSettings& base,
                                const ViewSettings& neutral);
    void settingsFromSources(core::Vec3 p, ViewSettings& s, f32* coverage, int* winnerPriority);
    u32 viewIndex = 0;  // the view being drawn's index (encodeDisplayView's display entry's)
    void makeNoiseTexture();

    // ZD_PICK=x,y (with --screenshot): every draw visible at that pixel after the frame, nearest
    // opaque surface and the transparent draws in front of it, in draw order.
    const big::Library* library = nullptr;
    MTLVertexDescriptor* gbufferVertexDescriptor;
    id<MTLRenderPipelineState> pickPipeline;
    void pick(const Camera& cam, u32 w, u32 h, u32 x, u32 y, const std::vector<DrawItem>& extra);
    void pickWithMeshParticles(const Camera& cam, u32 w, u32 h, u32 x, u32 y);

    // ZD_SHOW_COLLISION (debug.mm, debug.collision): COB and live MOTION shapes over the finished
    // frame. 0 off, 1 depth-tested, 2 through everything. COB geometry is cached; its placement
    // and the dynamic shapes are read each enabled frame.
    const cob::World* collisionWorld = nullptr;
    const mot::World* dynamicCollisionWorld = nullptr;
    bool collisionBuilt = false;
    bool ensureCollision();
    struct CollisionMesh {
        id<MTLBuffer> vertices;  // three per triangle, mesh space, with the face's tint
        u32 count = 0;
        f32 model[16];           // the COB object's matrix
        size_t instanceIndex = 0; // current COB placement; no cached object pointer
    };
    std::vector<CollisionMesh> collisionMeshes;
    CollisionMesh dynamicCollisionMesh; // rebuilt from live shapes only while col_show is enabled
    id<MTLRenderPipelineState> collisionPipeline;
    id<MTLDepthStencilState> collisionDepthTest, collisionDepthAlways;
    void setCollision(const cob::World* world);
    // ZD_SHOW_NAVMESH (debug.mm, debug.navMesh and navLayer): a navmesh layer's triangles and a
    // path over the finished frame, with the collision overlay's pipeline; built the first frame
    // they're drawn, and again for another layer or path
    const pilot::NavMeshManager* navMeshes = nullptr;
    std::vector<core::Vec3> navPathPoints;
    u64 navActorRevision = 0;
    i64 navBuiltLayer = -1;  // the layer navMesh holds, -1 none
    CollisionMesh navMesh, navPath;
    void setNavMesh(const pilot::NavMeshManager* meshes, const std::vector<core::Vec3>& path);
    bool ensureNavMesh();
    void encodeNavMesh(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w, u32 h);
    bool makeCollisionPipeline();
    // The FIRe players over the frame, in order (fire.mm, Renderer::setFire)
    std::vector<fire::Player*> firePlayers;
    // The later display entries (Renderer::setDisplays)
    std::vector<Renderer::Display> displays;
    std::unique_ptr<FirePass> firePass;
    // The FIRe device, made on first use (the loader's prewarm, or the first display)
    FirePass& fireDevice();
    // The loader's prewarm makes the pipelines FIRe draws with, one a call: true once they are all made (they
    // are the same for every level state, so once is enough)
    bool prepareFirePipelines();
    bool firePrepared = false;
    static constexpr f32 kFullRect[4] = {0, 0, 1, 1};
    // The players over the frame in a view's rectangle of the window (x, y, width, height)
    void encodeFire(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h,
                    const std::vector<fire::Player*>& players, const f32 rect[4], const f32* clip = nullptr);
    id<MTLRenderPipelineState> strPipeline;
    // STR's 2D text of a viewport in its view's rectangle (view 0's: the whole window)
    void encodeStr(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h, u32 viewport = 0,
                   const f32 rect[4] = kFullRect);
    // The host's drawing over the finished frame (Renderer::setOverlay: the developer console)
    Renderer::Overlay overlay;
    Renderer::Overlay debugOverlay;  // Renderer::setDebugOverlay: the developer features' text
    void encodeCollision(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w, u32 h);
    void setScene(const k3d::Scene& scene, k3d::Assets& assets);
    bool prepareSceneResources(const k3d::Scene& scene, k3d::Assets& assets, u64 generation);

    // A LOD set's instance: its box in the world, its levels, and the level shown (0x537810).
    struct LodGroup {
        core::Vec3 center;       // the set's box centre, in the world
        f32 halfDiagonal = 0;    // half the box's diagonal, in the world
        f32 distances[6] = {};   // where level i takes over from level i - 1
        bool levels[6] = {};
        u8 current = 0;
        bool castsShadow = false;
    };
    std::vector<LodGroup> lodGroups;

    bool updateLods(core::Vec3 camera, f32 fovY);
    // The AO's compute passes (0x51A6B0) into aoResultRT, for ZD_AO_LYNGAME only (ZOMBI skips them)
    void encodeAmbientOcclusion(id<MTLCommandBuffer> cb, const Camera& cam, const FrameUniforms& fu, u32 w, u32 h);

    bool lodShown(const DrawItem& d) const { return d.lodGroup < 0 || lodGroups[d.lodGroup].current == d.lodLevel; }
    f32 viewFovY = 1.05f;  // the main camera's vertical field of view (camera +0x84), for the LOD measure

    void addInstance(const k3d::DrawInstance& inst, u32 meshKey, const std::vector<u32>& partMaterials,
                     const std::vector<u8>& partNoMaterial, i32 lodGroup, u8 lodLevel, k3d::Assets& assets);
    id<MTLTexture> makeTarget(MTLPixelFormat format, u32 w, u32 h);
    void ensureTargets(u32 w, u32 h);
    static bool litForward(const DrawItem& d);
    static void setForwardLights(DrawUniforms& u, const ForwardLights& fl, bool boxEnv);
    // `precomp`: the draw's precomputed-light factor (precompFactor)
    SfxUniforms sfxUniforms(const SfxMaterial& m, const DrawUniforms& du, const ForwardLights& fl, bool viewFog,
                            f32 precomp = 1) const;
    void bindSfx(id<MTLRenderCommandEncoder> enc, const SfxMaterial& m, const SfxUniforms& u, id<MTLTexture> lightmap,
                 id<MTLTexture> copy);
    id<MTLTexture> forwardEnvMap(u32 lightPlusOne) const;
    static void setCull(id<MTLRenderCommandEncoder> enc, const DrawItem& d);

    // The view the draws go to, as projection x view in double: each draw's position transform is
    // its model matrix combined with it on the CPU, as the game's VS_Object_param.m_matWorldViewProj
    // (CommonReg.fxh GET_INSTANCE_POS*), so the vertex shader never works with world coordinates
    // hundreds of metres out. Transforming to the world first and then by the view-projection on
    // the GPU loses about a centimetre of depth at 13 m (the near plane is 0.03), enough for a
    // decal a few millimetres off its wall to fight with the surfaces around it as the camera moves.
    f64 passViewProj[16] = {};

    void setPassViewProj(const core::Mat4& proj, const core::Mat4& view);
    void worldViewProj(const f32 model[16], f32 out[16]) const;
    void passInverseViewProj(f32 out[16]) const;
    // For a caller that sets textures and the skinning's vertex slots on the encoder itself first (the
    // G-buffer pass, the sun's map, the refraction pass); drawIndexedCached for one that sets all through
    // EncoderState (encoder_state.h)
    void drawIndexed(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats);
    void drawIndexedCached(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats);
    void drawItems(id<MTLRenderCommandEncoder> enc, const std::vector<DrawItem>& items, FrameStats& stats,
                   bool bindTextures, const Frustum* frustum = nullptr);
    bool visible(const Frustum& frustum, const DrawItem& d) const;
    void drawItem(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats, bool bindTextures);
    template <typename QuadPass>
    void encodeDownscale(QuadPass& quadPass, id<MTLTexture> source);
    // Slot 6 (0x5202E0): the half-size accumulation draw, from this frame's half-size scene (halfRT) and the last one's
    void encodeRemanence(id<MTLCommandBuffer> cb, FrameUniforms& fu, const ViewSettings& vs, bool prevKept);
    template <typename QuadPass>
    void encodeDof(QuadPass& quadPass, const ViewSettings& vs);
    // afterBrightpass runs between the brightpass and the blurs (the LDR bloom batch buffer is added there)
    template <typename QuadPass, typename AfterBrightpass>
    void encodeBloom(QuadPass& quadPass, const ViewSettings& vs, AfterBrightpass&& afterBrightpass);
    id<MTLTexture> rawTexture(u32 texKey, k3d::Assets& assets);
    id<MTLTexture> restoredDirt(u32 texKey, k3d::Assets& assets);
    void placeLensFlare(GpuLensFlare& flare, const core::Mat4& matrix);
    void setLensFlares(const k3d::Scene& scene, k3d::Assets& assets);
    void encodeLensFlareQueries(id<MTLCommandBuffer> cb, const FrameUniforms& fu);
    bool encodeLensFlares(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const core::Mat4& vp, const Camera& cam,
                          u32 w, u32 h);
    void advance(f32 dt);
    static constexpr f32 kMaxFrameTime = 0.16666667f;

    void encodeForward(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Camera& cam, const Frustum& frustum,
                       id<MTLBuffer> frameLights, const std::vector<DrawItem>& meshBlend,
                       const std::vector<ParticleDraw>& particleDraws, id<MTLBuffer> particleVertices,
                       const std::vector<TrailDraw>& trailDraws, id<MTLBuffer> trailVertices,
                       const std::vector<EffectDraw>& effectDraws, id<MTLBuffer> effectVertices,
                       const std::vector<GpuSpriteDraw>& spriteDraws, id<MTLBuffer> spriteVertices, FrameStats& stats);
    // The LDR bloom batch buffer (ldr_bloom.mm): drawn before the bloom's brightpass, added to its result
    bool encodeLdrBloomBatch(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Frustum& frustum, const ViewSettings& vs);
    void encodeLdrBloomComposite(id<MTLCommandBuffer> cb, id<MTLTexture> target);
    // The post chain's mask pass (post_process_mask.mm, 0x4B8950): draws the mask list into PostProcessMaskTex when the
    // colour remap, box blur or fullscreen colour run and a mask object is in view, and says which of them read it
    // (fu.mask) and which the mask leaves out. Returns whether the texture exists
    bool encodePostProcessMask(id<MTLCommandBuffer> cb, FrameUniforms& fu, const Frustum& frustum, const ViewSettings& vs,
                               u32 w, u32 h);
    void setupPostProcessMask(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets);
    void setupLdrBloom(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets);
    bool encodeRefraction(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Frustum& frustum,
                          const std::vector<DrawItem>& meshItems, const std::vector<ParticleDraw>& particleDraws,
                          id<MTLBuffer> particleVertices, FrameStats& stats);
    void drawParticles(id<MTLRenderCommandEncoder> enc, const ParticleDraw& p, id<MTLBuffer> vertices, FrameStats& stats);
    id<MTLBuffer> buildParticles(const Camera& cam, std::vector<vfx::ParticleVertex>& vertices,
                                 std::vector<vfx::ParticleBatch>& batches, std::vector<ParticleDraw>& draws,
                                 std::vector<ParticleDraw>& refractionDraws);
    const GpuMesh& uploadMesh(u32 key, const k3d::Assets::Mesh& mesh);
    void setupMeshParticles(EmitterGpu& g, const vfx::Emitter& e, k3d::Assets& assets);
    void buildMeshParticles(std::vector<DrawItem>& opaqueOut, std::vector<DrawItem>& maskOut, std::vector<DrawItem>& blendOut,
                            std::vector<DrawItem>& sfxOpaqueOut, std::vector<DrawItem>* refractionOut = nullptr);
    void setParticles(const vfx::ParticleWorld* world, k3d::Assets& assets);
    void setRuntimeParticles(const std::vector<vfx::ParticleItem>& items);
    void updateSpinningLights(f32 time);
    void updateShadowLevels(core::Vec3 camera);
    void updateShadowCasters();
    // Which maps the run-time casters (the items' visuals, SplashRabbids casters) make draw again this frame
    void updateShadowRedraws();
    u64 shadowItemHash(const DrawItem& d) const;
    u64 shadowSfxHash(const SfxCaster& c) const;
    std::vector<u64> itemShadowSolidHash, itemShadowMaskedHash, shadowSfxHashes;  // (scratch: updateShadowRedraws)
    bool shadowLightCollected(const ShadowJob& s) const;
    void lightSwitchedOn(size_t index);

    // Each map is drawn into the top-left resolution x resolution corner of its slice; the lookups
    // clamp to that corner, as the original's clamp sampler (sampler state 13: bilinear, compare) does
    // on its own texture. The spot shadow bias (0x4B4290 -> 0x5A8770, shadowMap.fx
    // vs_Main_ShadowMapDB): the casters move away from the light by 15 x +0xD4 of their distance to
    // it (c9.x = +0x200 x 3, with +0x200 = +0xD4 x 5), plus a slope-scaled depth bias of +0xD8; the
    // lookups compare without any bias. The other term, max'd with it, is 2e-5 of the caster's view
    // depth from the player's camera (c9.w = +0xDC x 0.2): it only wins beyond ~200 m and would tie
    // the maps to the camera, so it's left out. The per-draw factor both are scaled by (0x5A6580:
    // the element's times the instance's) isn't traced; taken as 1.
    struct ShadowUniforms {
        f32 viewProj[16];
        f32 light[4];    // xyz: the light's position, w: the relative push away from it
        f32 ortho[4];    // the sun's cascades: xyz the light's direction, w 1 (sun.mm); 0 for spots
        f32 cameraZ[4];  // the player's camera view-depth row (the ortho bias's view distance)
        f32 bias[4];     // c9 of the ortho bias: x the least push, w per metre of view depth
    };
    // rabbids/SfxMat.metal SfxShadowUniforms: a SplashRabbids caster's constants
    struct SfxShadowUniforms {
        f32 viewProj[16], light[4];
        u32 mode[4];
        f32 time[4];
        f32 ortho[4], cameraZ[4], bias[4];
    };

    void renderShadowMaps(id<MTLCommandBuffer> cb, FrameStats& stats);

    // The view's sun (sun.mm): a type-9 light, drawn only when it's the view's (0x4AEF60, 0x4B0330),
    // with its four cascades (0x49DA40) drawn into the sun shadow buffer (0x49C210 type 3: 512 x
    // 2048) and its shadow mask (0x4AFB60) drawn over the screen. The candidates are the scene's
    // suns (rendered from load; their objects' placements switch and scale them) and the registered
    // light items' (a level light a script renders, SUN_Thunder).
    struct SunCandidate {
        k3d::SceneLight placed;
        f32 multiplier = 0;     // LIG +0xB0 now
        u32 flags = 0;          // LIG +0xA4 now
        bool visible = true;    // its object shows its lights (a scene sun's, setObjectPlacements)
    };
    std::vector<SunCandidate> sceneSuns;  // setLights
    // sun.mm's SunLightConsts and SunShadowConsts (lighting/deferredLight.metal, include/Shadows.h)
    struct SunLightConsts {
        f32 dir[4];
        f32 color[4];
        u32 flags[4];
    };
    struct SunShadowConsts {
        f32 toLightSpace[3][4];
        f32 projScale[2][4];
        f32 vpOffset[2][4];
        f32 vpValidMad[4];
        f32 vpOffset12[4];
        f32 vpOffset34[4];
        f32 jittering1[4];
        f32 jittering2[4];
        u32 viewports[4];
    };
    // A cascade of the sun's shadow buffer (its 0x140-byte record, +0x5C): its view, its ortho
    // box, its viewport and its caster bias
    struct SunCascade {
        core::Mat4 view;            // +0x00: the light's view (rows X, Z, Y, 0x506E10)
        f32 left = 0, right = 0, bottom = 0, top = 0, zNear = 0, zFar = 0;  // +0xF4.. +0x100, +0xEC, +0xF0
        f32 texScale[2] = {}, texOffset[2] = {};  // +0x80 / +0x94, +0xB0 / +0xB4: ortho NDC -> atlas
        f32 projScale[2] = {}, projOffset[2] = {};  // +0x10C / +0x110, +0x114 / +0x118
        f32 biasBase = 0, biasSlope = 0, biasDist = 0;  // +0xD4, +0xD8, +0xDC
        f32 sizeThreshold = 0;      // +0x11C: the casters' least view distance (renderSunShadowMap)
        u32 viewportY = 0;          // +0xC4 (x +0xC0 is 0; width and height +0xC8, +0xCC)
        core::Mat4 viewProj;        // ortho x view, for the casters
        k3d::SectorView sectors;    // its caster collection (0x4B4150)
    };
    struct SunState {
        bool drawn = false;         // this frame has a view's sun in the deferred list
        bool shadowed = false;      // ... with its shadow (flag 0x40, 0x4B4950 found a buffer)
        SunCandidate light;
        SunLightConsts consts{};
        SunShadowConsts shadow{};
        SunCascade cascades[4];
        u32 cascadeCount = 0;
        bool update[4] = {};        // +0x6C: the cascades redrawn this frame
        u32 rotation = 0;           // +0x70: the round-robin of the cascades not redrawn every frame
        id<MTLTexture> map;         // RenderTargetID_ShadowMap of the sun buffer: 512 x 2048 depth
        id<MTLTexture> mask;        // RenderTargetID_DS2LightingShadow: the screen's shadow mask
    } sun;
    static constexpr u32 kSunShadowWidth = 512, kSunShadowHeight = 2048;  // 0x49C210, type 3
    id<MTLRenderPipelineState> sunMaskPass;   // lighting/shadowFiltering.metal
    id<MTLRenderPipelineState> sunClearPass;  // a cascade viewport's depth clear (lighting/shadowMap.metal)
    void pickSun(const Camera& cam);  // the view's sun this frame (0x505A40)
    void setupSunShadow(const Camera& cam, f32 aspect);  // 0x49DA40, 0x4B3BF0
    void renderSunShadowMap(id<MTLCommandBuffer> cb, const Camera& cam, FrameStats& stats);  // 0x4B3F30 -> 0x4B3A90
    void encodeSunShadowMask(id<MTLCommandBuffer> cb, const FrameUniforms& fu, u32 w, u32 h);  // 0x4AFB60

    // The far culling of a capture view (0x47E0A0, 0x4A5B70): an object whose box lies entirely
    // beyond min(view +0x358, far - near) x 1.05 along the view axis isn't collected. The main
    // view's +0x358 is 100000 (0x475BE0), so only captures (+0x358 = the light's distance) use it.
    struct DepthCull {
        f32 distance = 0;  // 0: off
        core::Vec3 origin, axis;
    } depthCull;
    // The view's object distance scale (view +0x2F0, 0x47C7B0) while a view with the items' own view
    // distances on (visibility flag 8: the main view, the minimap's and an environment capture, not a
    // shadow map's caster collection) is drawn: min(projection _11, _22) x 0.6553853 x the settings'
    // +0xE0 / 100 for a perspective view; 0 off
    f32 itemViewScale = 0;
    f32 objectDistanceScale = 1;  // the settings' +0xE0 / 100 (view +0x2F0 of an orthographic view)
    // 0x47D820: an item's far distance is min(the view's, its +0x64 x the view's scale); it is
    // collected when its volume isn't entirely beyond that along the view axis from the near plane
    bool itemBeyondView(const DrawItem& d) const;

    std::vector<u32> envSlot;  // per light, this frame: its slot in frameEnvMaps + 1 (0: not drawn)
    u32 envSlotOf(u32 light) const { return light < envSlot.size() ? envSlot[light] : 0; }

    // The scene's targets at another size, for the captures: swapped with the view's while a
    // capture draws (encodeScene only uses these).
    struct SceneTargets {
        id<MTLTexture> albedo, normal, precomp, lightParams, depth, hdr, copy, smog, shaft, shaftTemp, sceneDepth, stencil;
    } captureTargets;
    void swapSceneTargets(SceneTargets& t);
    void prepareEnvLights(id<MTLCommandBuffer> cb, const Camera& cam, u32 w, u32 h, const ViewSettings& vs, FrameStats& stats);
    static void envFaceAxes(u32 face, core::Vec3& right, core::Vec3& up, core::Vec3& forward);

    // lighting/environmentLight.metal EnvFaceUniforms
    struct EnvFaceUniforms {
        f32 axisX[4], axisY[4], axisZ[4];
        f32 filter[4];
        f32 envColor[4];
        f32 contSat[4];
        u32 size[4];
    };

    void captureEnvLight(id<MTLCommandBuffer> cb, const EnvLight& e, id<MTLTexture> target, const ViewSettings& vs,
                         FrameStats& stats);
    FrameStats encode(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w, u32 h);
    // A view of the level into `output` (0x47FD00 for a display entry): its settings, clip planes,
    // sectors, sun, environment lights, scene and post chain. `display`: a later display entry's (the
    // run-time visuals, the shadow levels and maps, the LOD levels as the main view left them)
    void encodeView(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w, u32 h,
                    bool display, FrameStats& stats);
    // A display entry with its own view (Renderer::Display::scene): its view with its masks and render
    // parameters at the window's size into displayTarget, then drawn into its rectangle of `output`
    void encodeDisplayView(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Renderer::Display& d, u32 w,
                           u32 h, FrameStats& stats);

    // The camera's clip planes (camera +0x118, +0x11C): the settings' camera block (group 0x10),
    // set every frame in encode. The camera's defaults (0x4A08B0) until the first frame.
    f32 clipNear = 0.05f, clipFar = 10000.0f;

    // The particles' and mesh particles' K3D_material_Refraction draws of this frame, built with
    // the scene's particles and drawn by the post chain's refraction effect.
    struct SceneRefraction {
        std::vector<DrawItem> meshes;
        std::vector<ParticleDraw> particles;
        id<MTLBuffer> particleVertices = nil;
    };

    FrameUniforms encodeScene(id<MTLCommandBuffer> cb, const Camera& cam, u32 w, u32 h, const ViewSettings& vs,
                              const std::vector<GpuLight>& frameLightList, bool capture, FrameStats& stats, core::Mat4& vp,
                              SceneRefraction* refraction = nullptr);
    void encodePost(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w, u32 h,
                    const ViewSettings& vs, FrameUniforms& fu, const core::Mat4& vp, const SceneRefraction& refraction,
                    FrameStats& stats);
    bool renderToPng(const Camera& cam, u32 w, u32 h, const std::string& path, u32 frames);
    bool renderSequenceToPngs(const std::vector<Camera>& cams, u32 w, u32 h, const std::vector<std::string>& paths,
                              const std::function<void(size_t)>& beforeFrame);
    void captureOutput(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* pass, const std::string& path);
    static bool writePng(const std::string& path, void* pixels, u32 w, u32 h, bool rgba);
    void dumpEnvCaptures(const std::string& prefix);
    // ZD_SHADOW_DUMP=prefix[:text] (debug.mm): each spot shadow map as the last frame left it (of
    // the lights whose object's name contains the text), its depths stretched over their range
    void dumpShadowMaps(const std::string& spec);
    // ZD_SHADOW_HASH=file (debug.mm): every frame, after its shadow pass, a hash of each spot shadow map's texels
    // (the maps the lighting pass reads) as the frame's command buffer completes, one line per map in the file:
    // frame, slice, resolution, hash. Two builds that leave the same maps give the same lines
    void hashShadowMaps(id<MTLCommandBuffer> cb, const char* path);
};

}  // namespace render
