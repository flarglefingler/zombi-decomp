#include "render/renderer.h"
#include "render/metal/gpu_profiler.h"

#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <vector>

#include "core/log.h"
#include "core/random.h"
#include "vfx/particles.h"

// Frame structure, after the game's deferred renderer:
//   1. shadow maps for shadow-casting spot lights (static scene: rendered once)
//   2. G-buffer: albedo, normal, precomputed lighting (lightmap, or SH + ambient)
//   3. lighting: precomputed lighting * albedo + every live omni/spot light (0x4AEF60)
//   4. forward: alpha-blended materials over the lit scene
//   5. tone mapping (hdr_Rendering.fx) into the output
namespace render {

static bool hasAxes(const Camera& c) { return c.up.x != 0 || c.up.y != 0 || c.up.z != 0; }

core::Vec3 Camera::forward() const {
    if (hasAxes(*this)) return core::normalize(look);
    return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
}

core::Vec3 Camera::right() const { return core::normalize(core::cross(forward(), hasAxes(*this) ? up : core::Vec3{0, 0, 1})); }

core::Mat4 Camera::view() const {
    return core::Mat4::lookAt(position, position + forward(), hasAxes(*this) ? up : core::Vec3{0, 0, 1});
}

namespace {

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
    f32 lighting[4];        // x: world light factor, y: environment intensity
    f32 post[4];            // x: saturation, y, z: f4_NoiseParams.xy, w: 1 = colour remap
    f32 noiseTransform[4];  // noise UV scale xy, offset zw
    f32 vignette[4];        // f4_VignettingParams (x unused: no blend), 0 strength = off
    f32 bloom[4];           // x: 1 = ENABLE_BLOOM, y: 1 = ENABLE_LENSFLARE, z: 1 = ENABLE_BLOOM_DEPTH_FOG
    f32 chromatic[4];       // chromaticAberrationParams.f4_Param0: x green scale, y blue scale; w: 1 = on
    f32 cameraForward[4];   // xyz: for view depth (GBufferZRead)
    f32 fogCoef[4];         // bloomDepthFogParams.curveCoefDir
    f32 fogOffset[4];       // bloomDepthFogParams.curveOffset
    f32 fogParams[4];       // bloomDepthFogParams.params: saturation, bloom merge scale, density, strength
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

LightBounds sphereBounds(core::Vec3 center, f32 radius) {
    LightBounds b;
    b.min = b.max = center;
    b.radius = radius;
    return b;
}

LightBounds coneBounds(core::Vec3 apex, core::Vec3 axis, f32 length, f32 angle) {
    LightBounds b;
    b.box = true;
    axis = core::normalize(axis);
    const f32 r1 = length * std::sin(angle), d1 = length * std::cos(angle);
    const f32 r2 = angle <= 1e-7f ? 0.0f : r1 - (length - d1) / std::tan(angle);
    const core::Vec3 span{std::sqrt(std::max(0.0f, 1.0f - axis.x * axis.x)), std::sqrt(std::max(0.0f, 1.0f - axis.y * axis.y)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.z * axis.z))};
    b.min = b.max = apex;
    const std::pair<f32, f32> discs[2] = {{d1, r1}, {length, r2}};
    for (auto [d, r] : discs) {
        const core::Vec3 c = apex + axis * d;
        b.min = {std::min(b.min.x, c.x - span.x * r), std::min(b.min.y, c.y - span.y * r), std::min(b.min.z, c.z - span.z * r)};
        b.max = {std::max(b.max.x, c.x + span.x * r), std::max(b.max.y, c.y + span.y * r), std::max(b.max.z, c.z + span.z * r)};
    }
    return b;
}

// Whether a light's bounds reach a draw's bounding sphere. Sphere against sphere is 0xB66E20
// (strictly closer than the sum of the radii). The cone's box against the sphere is 0xB79420,
// which keeps the original's slip: a sphere beyond the box's +x face restarts the squared
// distance instead of adding to it (known-bugs.md), so that test passes a little more often.
bool reaches(const LightBounds& b, core::Vec3 c, f32 r) {
    if (!b.box) {
        const core::Vec3 d = c - b.min;
        const f32 s = b.radius + r;
        return core::dot(d, d) < s * s;
    }
    f32 t = b.min.x - c.x, d2 = t > 0 ? t * t : 0.0f;
    if ((t = b.min.y - c.y) > 0) d2 += t * t;
    if ((t = b.min.z - c.z) > 0) d2 += t * t;
    if ((t = c.x - b.max.x) > 0) d2 = t * t;
    if ((t = c.y - b.max.y) > 0) d2 += t * t;
    if ((t = c.z - b.max.z) > 0) d2 += t * t;
    return d2 < r * r;
}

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
constexpr u32 kShadowSize = 1024;
constexpr u32 kMaxEnvMaps = 10;  // shaders/lighting/deferredLight.metal: the environment lights drawn per frame (0x4B1980)
constexpr u32 kEnvCaptureSize = 128;  // RenderTargetID_EnvLight's first level (0x4B2C90)
constexpr u32 kMaxSpotMasks = 8;  // shaders/include/Shadows.h
constexpr u32 kWiiUVignetteStandIn = 0x68061C0F;  // vignette_DA.tex (RDP_FrontGates), the game's one non-blank vignette

// Deliberate differences from the PC build, each logged in docs/deviations.md.
struct RenderOptions {
    bool restoreVignette = true;  // replace the PC build's blank LGT_vignette with vignette_DA (ZD_PC_VIGNETTE=1 to disable)
    bool normalMaps = true;       // use normal maps in the G-buffer like the Wii U (ZD_PC_NORMALS=1 for the PC's vertex normals)
    bool restoreLensDirt = true;  // undo the PC's crushed lens dirt texture (ZD_PC_LENS_DIRT=1 to keep it)
    f32 lensDirtStrength = 1;     // multiplies the restored dirt (ZD_LENS_DIRT_STRENGTH)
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

// shaders/lighting/lensFlare.metal FlareQuery: one flare's occlusion box (tech_LensFlare_OcclQuery).
struct FlareQueryUniforms {
    f32 box[8][4];   // corners, world space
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
    core::Vec3 position;
    f32 box[8][4];                       // occlusion box corners, world space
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
    f32 envIntensity = 1;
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
    f32 vignetteStrength = 0, vignetteCenter = 0.5f, vignetteWidth = 0.5f;
    f32 bloomThreshold[4] = {0.75f, 0.75f, 0.75f, 0.65f};
    f32 bloomWeight = 1, bloomAlphaWeight = 1, bloomAspect = 1;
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
    u32 fullscreenColor = 0;               // +0x2E8, bytes R, G, B, A (group 0x8000000)
    f32 fullscreenRgba[4] = {};            // the same as floats, as the cross-fade blends it
    // The camera block (group 0x10, copied whole from the group's winner, 0x6A6940): the clip
    // planes, the view's object distance (+0x358) and the objects' distance scale (+0x2F0).
    wor::RenderSettings::Camera camera;
    u32 refractionFlags = 0;               // +0x16C (group 0x200): 2 REFRACTION_MASK, 8 half size
};

// One source of render settings: a world modifier (global) or a render-parameter volume
// (weighted by where the camera is in its boxes).
struct SettingsSource {
    ViewSettings settings;
    u8 priority = 0;
    u8 layer = 0;              // volumes stack by layer (+4)
    u32 groups = 0;            // wor::RenderSettings::groups
    bool volume = false;
    core::Mat4 worldToLocal;   // volumes: the object's inverse transform (the boxes are in its scaled space)
    f32 nearBox[3] = {}, farBox[3] = {};
};

// Parameter groups (wor::RenderSettings::groups) the engine resolves.
namespace Group {
constexpr u32 kColours = 0x2;         // ambient, light factor, environment intensity, rim colour
constexpr u32 kFog = 0x4;
constexpr u32 kCamera = 0x10;          // clip planes and object distances (+0xD4..+0xF8)
constexpr u32 kBloom = 0x80;           // also the depth fog, radius and feedback
constexpr u32 kDof = 0x100;
constexpr u32 kRefraction = 0x200;     // effect bit 0x8 and the flags +0x16C
constexpr u32 kAntiAliasing = 0x40;     // enables slot 1 from settings +0x1DC, not the mask bit
constexpr u32 kFullscreenColor = 0x8000000;
constexpr u32 kGrade = 0x400;         // colour remap + saturation
constexpr u32 kNoise = 0x800;
constexpr u32 kVignette = 0x4000000;
constexpr u32 kChromatic = 0x10000000;
}  // namespace Group

struct GpuMesh {
    id<MTLBuffer> vertices;
    id<MTLBuffer> indices;
    std::vector<k3d::MeshPart> parts;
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

// shaders/postprocess/refraction_3DPass.metal RefractionUniforms
struct RefractionUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 uvMat[4][4];
    f32 atlas[4];
    f32 bumpParams[4];
    u32 features[4];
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
    id<MTLTexture> uv1Params;  // nil: no specular
    id<MTLTexture> rgbao;      // nil: no AO / self-illumination
    id<MTLTexture> normalMap;  // nil: vertex normal
    k3d::AlphaMode alpha = k3d::AlphaMode::Opaque;
    u32 blendMode = 1;                   // forward BasicRabbids: +0x58, blend states 0x25..0x28
    u32 forwardFlags = 0;                // forward BasicRabbids: the +0x50 flags FW_ps_Main reads (DrawUniforms.forward.x)
    f32 alphaThreshold = 0.5f;
    bool shadowMask = false;  // the spot shadow maps alpha-test it (flag 0x40 and a diffuse; 0x4FF6A0, 0x500D50)
    f32 diffuseMultiplier[4] = {1, 1, 1, 1};
    f32 rimParams[4] = {4, 1, 0.5f, 0};  // f4_RimParams
    u32 features[4] = {};                // DrawUniforms.features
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
    id<MTLTexture> lightmap;  // nil: SH or ambient only
    DrawUniforms uniforms;
    core::Vec3 center;        // for back-to-front sorting of blended draws
    f32 radius = 0;           // bounding sphere around the world box, for frustum culling
    u32 objectKey = 0, mtaKey = 0;  // where it comes from (ZD_PICK)
    int layer = 0;
    u8 zList = 3;            // the .vii's u8_ZList: the transparent list sorts by it first
    u8 cull = 0;             // 0 none, 1 back faces, 2 back faces of a mirrored instance (0x5A8540)
    u8 lightMask = 0xFF;     // the .vii's light mask, for picking forward lights
    bool castsShadow = true; // the .vii's draw mask 0x400000
    u8 spotShadow = 0;       // how it reaches the spot shadow maps: 0 not, 1 the mesh's depth batch, 2 its material
    f32 bvRadius = 0;        // the geometry's bounding sphere (0xB66420: the farthest vertex from the box
                             // centre), which the forward pick uses unscaled (0xB669F0); 0: use radius
    i32 lodGroup = -1;       // a level of a LOD set's instance (Renderer lodGroups), drawn when it's the one picked
    u8 lodLevel = 0;
    u32 sectors = 0;         // its object's sectors: index into Impl::sectorLists (0: sector 0)
};

MTLPixelFormat metalFormat(k3d::PixelFormat f) {
    switch (f) {
        case k3d::PixelFormat::A8R8G8B8: return MTLPixelFormatBGRA8Unorm;
        case k3d::PixelFormat::DXT1: return MTLPixelFormatBC1_RGBA;
        case k3d::PixelFormat::DXT3: return MTLPixelFormatBC2_RGBA;
        case k3d::PixelFormat::DXT5: return MTLPixelFormatBC3_RGBA;
        case k3d::PixelFormat::BC4: return MTLPixelFormatBC4_RUnorm;
        case k3d::PixelFormat::BC5: return MTLPixelFormatBC5_RGUnorm;
        case k3d::PixelFormat::L8: return MTLPixelFormatR8Unorm;
        case k3d::PixelFormat::A8L8: return MTLPixelFormatRG8Unorm;
    }
    return MTLPixelFormatInvalid;
}

// The sRGB variant for textures the engine samples with D3DSAMP_SRGBTEXTURE (0x5A9630).
MTLPixelFormat srgbFormat(MTLPixelFormat f) {
    switch (f) {
        case MTLPixelFormatBGRA8Unorm: return MTLPixelFormatBGRA8Unorm_sRGB;
        case MTLPixelFormatBC1_RGBA: return MTLPixelFormatBC1_RGBA_sRGB;
        case MTLPixelFormatBC2_RGBA: return MTLPixelFormatBC2_RGBA_sRGB;
        case MTLPixelFormatBC3_RGBA: return MTLPixelFormatBC3_RGBA_sRGB;
        case MTLPixelFormatR8Unorm: return MTLPixelFormatR8Unorm_sRGB;
        case MTLPixelFormatRG8Unorm: return MTLPixelFormatRG8Unorm_sRGB;
        default: return f;  // BC4 / BC5 have no sRGB form
    }
}

void copyMatrix(const core::Mat4& m, f32 out[16]) { std::copy(std::begin(m.m), std::end(m.m), out); }

}  // namespace

struct Renderer::Impl {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> gbufferOpaque, gbufferMask, lighting, shadow, shadowMask;
    id<MTLRenderPipelineState> forwardBasic[5];  // rabbids/basic.metal tech_Forward, by blend mode 1..4
    id<MTLRenderPipelineState> scenePass, downscale, bloomBrightpass, bloomBlur, postPass, flarePass;
    id<MTLRenderPipelineState> dofFirst, dofBorder, dofBlur;
    id<MTLRenderPipelineState> aaPass, postPassHdr, chromaticPass, fogPass, skyPass;
    id<MTLComputePipelineState> flareVisibilityPass;
    id<MTLComputePipelineState> dirtRestorePass;  // cs_restore_lens_dirt
    std::unordered_map<u32, id<MTLTexture>> restoredDirts;  // deviations.md #3, by texture key
    id<MTLRenderPipelineState> flareQueryPass;
    id<MTLBuffer> flareHits;        // per flare: 1 when a pixel of its box passed the depth test this frame
    id<MTLBuffer> flareVisibility;  // one float per flare, kept across frames (0xC13C60's +0x84)
    bool flareFirstFrame = true;    // the flares' flag 0x40, set on load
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
    std::unordered_map<u64, GpuMaterial> materials;  // by (layer << 32) | .mta key
    GpuMaterial fallbackMaterial;
    std::vector<DrawItem> opaque, mask, decals, blend, skies;
    std::vector<DrawItem> sfxOpaque;  // SplashRabbids blend mode 0 (tech_GBuffer)
    // The refraction list (view80+0x1244, pass bit 0x10): the K3D_material_Refraction layers
    std::vector<DrawItem> refractionItems;
    id<MTLRenderPipelineState> refractionPass, refractionParticlePass;  // refraction_3DPass.fx tech_Refraction
    id<MTLTexture> perturbationRT;   // RefractionPerturbationTex (A8R8G8B8, full size)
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
    };
    std::unordered_map<const vfx::Emitter*, EmitterGpu> emitterGpu;
    std::shared_ptr<const k3d::Light> probeCloud;  // for the particles' SH
    id<MTLBuffer> quadIndices;       // 6 per quad: 0 1 2, 0 2 3
    u32 quadIndexCapacity = 0;       // quads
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
    id<MTLBuffer> lightBuffer;
    id<MTLComputePipelineState> lightCullPass;
    id<MTLBuffer> tileMasks;  // cs_cull_lights' output: per 16x16 tile, a bit per light
    bool lightCulling = true;  // ZD_NO_LIGHT_CULL=1: every light on every pixel, as before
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
        f32 zNear = 0, zFar = 0; // the camera's clip planes (far / 100, far)
        // The sectors the caster collection reaches from the light (0x4B4150), found when the map
        // is drawn (renderShadowMaps)
        k3d::SectorView sectors;
    };
    std::vector<ShadowJob> shadowJobs;
    // Lights an event track turns (k3d/events.h, the Ravens Flat disco lights): their axes at load
    // and how many loops of the track have been applied.
    struct SpinningLight {
        u32 light = 0;          // in lights
        i32 shadow = -1;        // its ShadowJob
        core::Vec3 axes[3];     // the object's X, Y and Z axes at load
        k3d::EventSpin spin;
        f32 bigAlpha = 0, farRadius = 0;
        i64 loops = -1;
    };
    std::vector<SpinningLight> spinningLights;
    std::vector<id<MTLTexture>> spotMasks;  // projected textures of shadowed spots (GpuLight.normalAtt.z - 1)
    id<MTLTexture> shadowMaps;
    bool shadowsDirty = false;
    RenderOptions options;
    std::vector<SettingsSource> sources;
    id<MTLTexture> noiseTexture;
    u32 frameIndex = 0;
    std::unique_ptr<GpuProfiler> profiler;  // ZD_PROFILE=1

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
    u32 debugView = 0;  // ZD_DEBUG_VIEW: 1 precomputed only, 2 lights only, 3 albedo, 4 normals, 7 flares, 8 lights per tile
    f32 sectionCut = 1e30f;  // ZD_SECTION_Z: drop geometry above this height
    bool toneMap = false;  // ZD_TONEMAP: the old Reinhard stand-in; the PC build never draws hdr_Rendering.fx

    id<MTLTexture> albedoRT, normalRT, precompRT, lightParamsRT, depthRT, hdrRT;
    id<MTLTexture> copyRT;           // RenderTargetID_CopyBackBuffer: the scene under refracting objects
    id<MTLTexture> smogRT;           // smogBuffer (0x4BE2E0): per pixel the smog volumes' depth span and thickness
    // Volumetric shafts (lighting/lightShaft.metal): per spot with flags 0x240 and a shadow map
    struct ShaftJob {
        f32 world[16], lightProj[16], lightPos[4], distFade[4], color[4];  // lightPos.w: the shadow map's resolution
        f32 modParam[4];  // f4_ModParam: x the speed modulator (x the shaft clock at draw time), y the scale modulator x 4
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
    std::vector<DrawItem> smogItems;  // SmogRabbids volumes
    f32 smogThicknessScale = 1;      // ZD_SMOG_SCALE: PS_Smog3D.f4_Params.y, which the game never sets (known-bugs.md #14)
    id<MTLTexture> sceneDepthRT;     // the opaque scene's depth for soft edges (GBufferZRead), before the forward pass writes any
    // The depth the post chain reads: the G-buffer's (GBufferZRead), without the forward pass's
    // writes (refraction copies write depth): sceneDepthRT when it was copied this frame
    id<MTLTexture> postDepth;
    id<MTLTexture> sceneRT;          // tone-mapped scene, the post chain's source
    // Slot 17's downscaled scene (0x51C090), packed like the RGB10A2 scene: half, then quarter
    // size (bloomRT[0]). The bloom and DOF targets are A8R8G8B8, as on PC.
    id<MTLTexture> halfRT;
    id<MTLTexture> aaRT, postRT;     // the post chain's pass 0 (AA) and pass 1 outputs when more passes follow
    id<MTLTexture> bloomRT[3];       // quarter size: downscaled scene, then the brightpass/blur ping-pong
    id<MTLTexture> dofRT, dofTempRT; // half size: DOF_result, DOF_temp
    id<MTLTexture> lensRT;           // half size: lens flares (0x4BAC30's po_TempBloomTex)
    u32 bloomWidth = 0, bloomHeight = 0;
    int bloomResult = 0;             // which bloomRT holds the finished bloom
    bool bloomFeedbackPrev = false;  // feedback was on last frame (0x4BAC30 kept its bloom)
    id<MTLSamplerState> linearWrapSampler;
    bool noBloom = false;            // ZD_NO_BLOOM (debug)
    bool frustumCulling = true;      // ZD_NO_FRUSTUM_CULL=1 draws everything (debug)
    bool srgbAllGammaTextures = false;  // ZD_SRGB_COLOR_MAPS=1 also decodes the colour maps (the Wii U / gamma-pipeline look)
    bool firstLayerOnly = false;     // ZD_FIRST_LAYER=1 draws only the first active layer of each material (debug)
    bool noSfx = false;              // ZD_NO_SFX=1 skips the forward SplashRabbids draws (debug)
    bool noParticles = false;        // ZD_NO_PARTICLES=1 skips the particle draws (debug)
    bool noRefraction = false;       // ZD_NO_REFRACTION=1 skips the refraction post effect (debug, comparisons)
    u32 targetWidth = 0, targetHeight = 0;
    // Sector visibility (k3d/visibility.h, the view traversal 0x47DDD0): each frame the sectors
    // the camera reaches and through which volumes; an item (draw, light, particle system, lens
    // flare) shows only when one of its object's sectors is reached with it inside the volume
    // (0x47D820). ZD_NO_SECTORS=1 turns it off; ZD_LOG_SECTORS=1 logs the camera's sectors and
    // what it sees whenever they change.
    const k3d::SectorSystem* sectorSystem = nullptr;
    k3d::SectorView sectorView;       // this frame's
    std::vector<k3d::SectorList> sectorLists{k3d::SectorList{}};  // DrawItem::sectors; 0 is sector 0 alone
    std::unordered_map<u32, k3d::SectorList> objectSectors;       // by object key: particles and flares
    std::vector<k3d::SectorList> lightSectors;  // per light in `lights`
    std::vector<u32> lightObjects;              // per light: its object (logs)
    std::string loggedHiddenLights;
    std::vector<u8> lightHidden;      // per light: its sectors aren't seen this frame
    std::vector<k3d::SectorList> flareSectors;  // per lens flare
    bool sectorsEnabled = true;
    bool logSectors = false;
    std::string sectorStatus, loggedSectors;

    bool sectorVisible(const DrawItem& d) const { return sectorVisible(d, sectorView); }
    bool sectorVisible(const DrawItem& d, const k3d::SectorView& view) const {
        return view.accepts(sectorLists[d.sectors], d.center, d.bvRadius > 0 ? d.bvRadius : d.radius);
    }
    u32 sectorListIndex(const k3d::SectorList& s) {
        if (s.count == 1 && s.sector[0] == 0) return 0;
        sectorLists.push_back(s);
        return u32(sectorLists.size() - 1);
    }

    // 0x47D990 for a view's camera (between the camera's clip planes), and the lights it leaves
    // out. The main view's result also goes to the window title and the log.
    void updateSectors(const Camera& cam, const core::Mat4& vp, bool capture) {
        if (sectorSystem && sectorsEnabled && !sectorSystem->empty()) {
            k3d::SectorCamera sc = k3d::SectorCamera::fromViewProj(vp, cam.position, clipNear, clipFar);
            // DAT_00D93CA4: 1.05 x the view's object distance or the clip range, whichever is less
            // (depthCull's distance while a view is drawn)
            if (depthCull.distance > 0) sc.farDistance = depthCull.distance;
            sectorSystem->traverse(sc, sectorView);
        } else {
            sectorView = k3d::SectorView{};
        }
        if (!capture) sectorStatus = sectorSystem && sectorsEnabled ? sectorSystem->describe(sectorView) : "";
        if (logSectors && sectorSystem && !sectorSystem->empty() && !capture) {
            std::string list;
            for (size_t s = 1; s < sectorView.first.size(); s++)
                if (sectorView.first[s] >= 0) list += " " + sectorSystem->name(u16(s));
            const std::string line = sectorStatus + (list.empty() ? "" : ":" + list);
            if (line != loggedSectors) {
                LOG_INFO("sectors: %s", line.c_str());
                loggedSectors = line;
            }
        }
        // A light is an item of its object's sectors too (0x63F550), tested with its volume
        lightHidden.assign(lights.size(), 0);
        if (sectorView.everything) return;
        std::vector<f32> envReach(lights.size(), 0.0f);
        std::vector<u8> isEnv(lights.size(), 0);
        for (const EnvLight& e : envLights) {
            if (e.light >= lights.size()) continue;
            isEnv[e.light] = 1;
            envReach[e.light] = e.reach;
        }
        for (size_t i = 0; i < lights.size() && i < lightSectors.size(); i++) {
            const GpuLight& g = lights[i];
            const core::Vec3 pos{g.position[0], g.position[1], g.position[2]};
            bool seen;
            if (isEnv[i]) {  // an environment light: its reach, or everywhere (the infinite type: sector 0)
                seen = envReach[i] < 0 ? sectorView.sees(lightSectors[i]) : sectorView.accepts(lightSectors[i], pos, envReach[i]);
            } else if (g.misc[0] == 6) {
                seen = sectorView.accepts(lightSectors[i], pos, boxReach(g));
            } else if (i < lightBounds.size() && lightBounds[i].box) {  // a spot: its cone's box (0xB79080 not traced)
                seen = sectorView.acceptsBox(lightSectors[i], lightBounds[i].min, lightBounds[i].max);
            } else if (i < lightBounds.size() && lightBounds[i].radius > 0) {  // an omni light: its far sphere
                seen = sectorView.accepts(lightSectors[i], lightBounds[i].min, lightBounds[i].radius);
            } else {
                seen = sectorView.accepts(lightSectors[i], pos, i < lightRadius.size() ? lightRadius[i] : 0.0f);
            }
            lightHidden[i] = !seen;
        }
        if (logSectors && !capture && library) {  // ZD_LOG_SECTORS: the lights left out, when that changes
            std::string names;
            for (size_t i = 0; i < lightHidden.size() && i < lightObjects.size(); i++)
                if (lightHidden[i]) names += " " + library->nameOf(lightObjects[i]);
            if (names != loggedHiddenLights) {
                LOG_INFO("lights of unreached sectors:%s", names.empty() ? " none" : names.c_str());
                loggedHiddenLights = names;
            }
        }
    }

    // Shader libraries: one per shaders/<dir>/<name>.metal, as the game compiles each .fx on its
    // own (CMakeLists.txt builds shaders/<dir>/<name>.metallib next to the executables). Each
    // loads once, on its first function.
    std::string shaderDir;
    std::unordered_map<std::string, id<MTLLibrary>> shaderLibraries;

    // A shader function: fn("rabbids/basic", "GM_vs_Main") is GM_vs_Main in rabbids/basic.metal.
    id<MTLFunction> fn(const char* file, const char* name) {
        auto it = shaderLibraries.find(file);
        if (it == shaderLibraries.end()) {
            NSError* error = nil;
            NSURL* url = [NSURL fileURLWithPath:@((shaderDir + "/" + file + ".metallib").c_str())];
            id<MTLLibrary> lib = [device newLibraryWithURL:url error:&error];
            if (!lib) throw core::LoadError(core::format("shader library %s: %s", file, error.localizedDescription.UTF8String));
            it = shaderLibraries.emplace(file, lib).first;
        }
        id<MTLFunction> f = [it->second newFunctionWithName:@(name)];
        if (!f) throw core::LoadError(core::format("shader library %s has no function %s", file, name));
        return f;
    }

    id<MTLComputePipelineState> makeCompute(id<MTLFunction> f) {
        NSError* error = nil;
        id<MTLComputePipelineState> p = [device newComputePipelineStateWithFunction:f error:&error];
        if (!p) throw core::LoadError(core::format("pipeline %s: %s", f.name.UTF8String, error.localizedDescription.UTF8String));
        return p;
    }

    id<MTLRenderPipelineState> makePipeline(id<MTLFunction> vs, id<MTLFunction> fs,
                                            std::initializer_list<MTLPixelFormat> colors, MTLPixelFormat depth,
                                            MTLVertexDescriptor* vd, bool blend = false) {
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = vs;
        pd.fragmentFunction = fs;
        pd.vertexDescriptor = vd;
        int i = 0;
        for (MTLPixelFormat f : colors) pd.colorAttachments[i++].pixelFormat = f;
        pd.depthAttachmentPixelFormat = depth;
        if (blend) {
            auto* c = pd.colorAttachments[0];
            c.blendingEnabled = YES;
            c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            c.sourceAlphaBlendFactor = MTLBlendFactorOne;
            c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        }
        NSError* error = nil;
        id<MTLRenderPipelineState> p = [device newRenderPipelineStateWithDescriptor:pd error:&error];
        if (!p)
            throw core::LoadError(core::format("pipeline %s/%s: %s", vs.name.UTF8String, fs ? fs.name.UTF8String : "-",
                                               error.localizedDescription.UTF8String));
        return p;
    }

    // CrackDirt blend states (0x4EF9A0): alpha blend, additive, or multiply; each target
    // written (RGB only) only when the decal has the matching texture.
    id<MTLRenderPipelineState> makeDecalPipeline(MTLVertexDescriptor* vd, u32 blendMode, u32 targets) {
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = fn("rabbids/basic", "GM_vs_Main");
        pd.fragmentFunction = fn("material/crackDirt", "ps_CrackDirt_GBufferMonoPass");
        pd.vertexDescriptor = vd;
        const MTLPixelFormat formats[4] = {kAlbedoFormat, kNormalFormat, kPrecompFormat, kLightParamsFormat};
        const u32 targetBit[4] = {1, 4, 0, 2};  // albedo, normal, precomputed lighting, light params
        for (int i = 0; i < 4; i++) {
            auto* c = pd.colorAttachments[i];
            c.pixelFormat = formats[i];
            bool on = targetBit[i] && (targets & targetBit[i]);
            c.writeMask = on ? (MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue) : MTLColorWriteMaskNone;
            if (!on) continue;
            c.blendingEnabled = YES;
            switch (blendMode) {
                case 0: c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                        c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha; break;
                case 1: c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                        c.destinationRGBBlendFactor = MTLBlendFactorOne; break;
                default: c.sourceRGBBlendFactor = MTLBlendFactorZero;
                         c.destinationRGBBlendFactor = MTLBlendFactorSourceColor; break;
            }
        }
        pd.depthAttachmentPixelFormat = kDepthFormatMtl();
        NSError* error = nil;
        id<MTLRenderPipelineState> p = [device newRenderPipelineStateWithDescriptor:pd error:&error];
        if (!p) throw core::LoadError(core::format("decal pipeline: %s", error.localizedDescription.UTF8String));
        return p;
    }

    // SplashRabbids blend states 0x25..0x28 (0x4ABA00): colour by blend mode, alpha Zero /
    // InvSrcAlpha; mode 0 = blend state 0 (no blending).
    id<MTLRenderPipelineState> makeSfxPipeline(id<MTLFunction> vs, id<MTLFunction> fs, MTLPixelFormat color,
                                               u32 blendMode, MTLVertexDescriptor* vd) {
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = vs;
        pd.fragmentFunction = fs;
        pd.vertexDescriptor = vd;
        pd.depthAttachmentPixelFormat = kDepthFormatMtl();
        auto* c = pd.colorAttachments[0];
        c.pixelFormat = color;
        if (blendMode != 0) {
            static const MTLBlendFactor src[5] = {MTLBlendFactorOne, MTLBlendFactorSourceAlpha, MTLBlendFactorOne,
                                                  MTLBlendFactorSourceAlpha, MTLBlendFactorOne};
            static const MTLBlendFactor dst[5] = {MTLBlendFactorZero, MTLBlendFactorOneMinusSourceAlpha,
                                                  MTLBlendFactorOneMinusSourceAlpha, MTLBlendFactorOne, MTLBlendFactorOne};
            c.blendingEnabled = YES;
            c.sourceRGBBlendFactor = src[blendMode];
            c.destinationRGBBlendFactor = dst[blendMode];
            c.sourceAlphaBlendFactor = MTLBlendFactorZero;
            c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        }
        NSError* error = nil;
        id<MTLRenderPipelineState> p = [device newRenderPipelineStateWithDescriptor:pd error:&error];
        if (!p)
            throw core::LoadError(core::format("pipeline %s/%s: %s", vs.name.UTF8String, fs.name.UTF8String,
                                               error.localizedDescription.UTF8String));
        return p;
    }

    Impl(id<MTLDevice> dev, const std::string& shaderDir) : device(dev), shaderDir(shaderDir) {
        profiler = GpuProfiler::create(device);
        queue = [device newCommandQueue];
        if (const char* v = std::getenv("ZD_DEBUG_VIEW")) debugView = u32(std::atoi(v));
        if (const char* v = std::getenv("ZD_SECTION_Z")) sectionCut = f32(std::atof(v));
        toneMap = std::getenv("ZD_TONEMAP") != nullptr;
        noBloom = std::getenv("ZD_NO_BLOOM") != nullptr;
        lightCulling = std::getenv("ZD_NO_LIGHT_CULL") == nullptr;
        frustumCulling = std::getenv("ZD_NO_FRUSTUM_CULL") == nullptr;
        sectorsEnabled = std::getenv("ZD_NO_SECTORS") == nullptr;
        logSectors = std::getenv("ZD_LOG_SECTORS") != nullptr;
        if (const char* v = std::getenv("ZD_SMOG_SCALE")) smogThicknessScale = f32(std::atof(v));
        srgbAllGammaTextures = std::getenv("ZD_SRGB_COLOR_MAPS") != nullptr;
        firstLayerOnly = std::getenv("ZD_FIRST_LAYER") != nullptr;
        noSfx = std::getenv("ZD_NO_SFX") != nullptr;
        noParticles = std::getenv("ZD_NO_PARTICLES") != nullptr;
        envCapture = std::getenv("ZD_NO_ENV_CAPTURE") == nullptr;
        noRefraction = std::getenv("ZD_NO_REFRACTION") != nullptr;
        if (std::getenv("ZD_PC_VIGNETTE")) options.restoreVignette = false;
        if (std::getenv("ZD_PC_NORMALS")) options.normalMaps = false;
        if (std::getenv("ZD_PC_LENS_DIRT")) options.restoreLensDirt = false;
        if (const char* v = std::getenv("ZD_LENS_DIRT_STRENGTH")) options.lensDirtStrength = f32(std::atof(v));

        MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
        const NSUInteger offsets[6] = {offsetof(k3d::Vertex, position), offsetof(k3d::Vertex, normal),
                                       offsetof(k3d::Vertex, uv0), offsetof(k3d::Vertex, uv1),
                                       offsetof(k3d::Vertex, tangent), offsetof(k3d::Vertex, color)};
        const MTLVertexFormat formats[6] = {MTLVertexFormatFloat3, MTLVertexFormatFloat3, MTLVertexFormatFloat2,
                                            MTLVertexFormatFloat2, MTLVertexFormatFloat4, MTLVertexFormatFloat4};
        for (int i = 0; i < 6; i++) {
            vd.attributes[i].format = formats[i];
            vd.attributes[i].offset = offsets[i];
            vd.attributes[i].bufferIndex = 0;
        }
        vd.layouts[0].stride = sizeof(k3d::Vertex);
        gbufferVertexDescriptor = vd;

        auto gbuf = {kAlbedoFormat, kNormalFormat, kPrecompFormat, kLightParamsFormat};
        const MTLPixelFormat noDepth = MTLPixelFormatInvalid;
        id<MTLFunction> quad = fn("core/utils", "vs_Copy");  // the full-screen passes' vertex stage
        id<MTLFunction> basicGM = fn("rabbids/basic", "GM_vs_Main");
        gbufferOpaque = makePipeline(basicGM, fn("rabbids/basic", "GM_ps_Main"), gbuf, kDepthFormatMtl(), vd);
        gbufferMask = makePipeline(basicGM, fn("rabbids/basic", "GM_ps_Main_AlphaTest"), gbuf, kDepthFormatMtl(), vd);
        for (u32 b = 1; b < 5; b++)
            forwardBasic[b] = makeSfxPipeline(fn("rabbids/basic", "FW_vs_Main"), fn("rabbids/basic", "FW_ps_Main"), kHdrFormat, b, vd);
        skyPass = makePipeline(fn("material/skyMat", "vs_SkyMatMain"), fn("material/skyMat", "ps_SkyMatMain"), {kHdrFormat},
                               kDepthFormatMtl(), vd);
        lighting = makePipeline(quad, fn("lighting/deferredLight", "ps_Main_Lighting2D"), {kHdrFormat}, noDepth, nil);
        envPackPass = makePipeline(quad, fn("zd/lighting/environmentLight", "fs_env_pack"), {MTLPixelFormatRGB10A2Unorm}, noDepth,
                                   nil);
        envFilterPass = makePipeline(quad, fn("lighting/environmentLight", "EnvFilterMainPS"), {MTLPixelFormatRGB10A2Unorm},
                                     noDepth, nil);
        envCopyPass = makePipeline(quad, fn("lighting/environmentLight", "EnvCopyMainPS"), {MTLPixelFormatRGBA8Unorm}, noDepth, nil);
        lightCullPass = makeCompute(fn("zd/lighting/lightCulling", "cs_cull_lights"));
        tileMasks = [device newBufferWithLength:4 options:MTLResourceStorageModePrivate];
        scenePass = makePipeline(quad, fn("postprocess/hdr_Rendering", "ps_FinalRendering"), {kHdrFormat}, noDepth, nil);
        downscale = makePipeline(quad, fn("postprocess/postprocess_downscale", "PS_Downscale2x2"), {kPackedFormat}, noDepth, nil);
        bloomBrightpass = makePipeline(quad, fn("postprocess/postprocess_bloom", "PS_BloomBrightpass"), {kLdrFormat}, noDepth, nil);
        bloomBlur = makePipeline(quad, fn("postprocess/postprocess_utils", "PS_LogBlur"), {kLdrFormat}, noDepth, nil);
        dofFirst = makePipeline(quad, fn("postprocess/postprocess_main", "PS_DOF_FirstPass"), {kLdrFormat}, noDepth, nil);
        aaPass = makePipeline(quad, fn("postprocess/postprocess_main", "PS_EdgeSmooth"), {kHdrFormat}, noDepth, nil);
        {
            // Fog blend: src * (1 - a) + dst * a (InvSrcAlpha / SrcAlpha), RGB only
            MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
            pd.vertexFunction = quad;
            pd.fragmentFunction = fn("core/fog", "ps_Fog_Smog");
            auto* c = pd.colorAttachments[0];
            c.pixelFormat = kHdrFormat;
            c.blendingEnabled = YES;
            c.sourceRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            c.destinationRGBBlendFactor = MTLBlendFactorSourceAlpha;
            c.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
            NSError* error = nil;
            fogPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
            if (fogPass) {  // Smog Final: the same blend (state 42)
                pd.fragmentFunction = fn("rabbids/smog", "ps_2D");
                smogFinalPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
            }
            if (fogPass && smogFinalPass) {  // Smog Objects (0x4FCCC0's blend state): max, max, max, add
                MTLRenderPipelineDescriptor* sd = [MTLRenderPipelineDescriptor new];
                sd.vertexFunction = fn("rabbids/smog", "vs_3D");
                sd.fragmentFunction = fn("rabbids/smog", "ps_3D");
                sd.vertexDescriptor = vd;
                auto* a = sd.colorAttachments[0];
                a.pixelFormat = MTLPixelFormatRGBA16Float;  // A16B16G16R16F
                a.blendingEnabled = YES;
                a.rgbBlendOperation = MTLBlendOperationMax;
                a.alphaBlendOperation = MTLBlendOperationAdd;
                a.sourceRGBBlendFactor = a.destinationRGBBlendFactor = MTLBlendFactorOne;
                a.sourceAlphaBlendFactor = a.destinationAlphaBlendFactor = MTLBlendFactorOne;
                smogObjectsPass = [device newRenderPipelineStateWithDescriptor:sd error:&error];
            }
            if (!fogPass) throw core::LoadError(std::string("fog pipeline: ") + error.localizedDescription.UTF8String);
        }
        postPassHdr = makePipeline(quad, fn("postprocess/postprocess_main", "PS_Main"), {kHdrFormat}, noDepth, nil);
        chromaticPass = makePipeline(quad, fn("postprocess/postprocess_main", "PS_Main_ChromaticAberration"),
                                     {MTLPixelFormat(kColorFormat)}, noDepth, nil);
        dofBorder = makePipeline(quad, fn("postprocess/postprocess_main", "PS_DOF_BorderPass"), {kLdrFormat}, noDepth, nil);
        dofBlur = makePipeline(quad, fn("postprocess/postprocess_main", "PS_DOF_BlurPass"), {kLdrFormat}, noDepth, nil);
        postPass = makePipeline(quad, fn("postprocess/postprocess_main", "PS_Main"), {MTLPixelFormat(kColorFormat)}, noDepth, nil);
        {
            // Blend state 14 (0x4ABA00): SrcAlpha / One
            MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
            pd.vertexFunction = fn("lighting/lensFlare", "VS_Main");
            pd.fragmentFunction = fn("lighting/lensFlare", "PS_LensFlare_Render");
            auto* c = pd.colorAttachments[0];
            c.pixelFormat = kHdrFormat;
            c.blendingEnabled = YES;
            c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            c.destinationRGBBlendFactor = MTLBlendFactorOne;
            c.sourceAlphaBlendFactor = MTLBlendFactorOne;
            c.destinationAlphaBlendFactor = MTLBlendFactorOne;
            NSError* error = nil;
            flarePass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
            if (!flarePass) throw core::LoadError(std::string("flare pipeline: ") + error.localizedDescription.UTF8String);
            MTLRenderPipelineDescriptor* qd = [MTLRenderPipelineDescriptor new];
            qd.vertexFunction = fn("lighting/lensFlare", "VS_3D");
            qd.fragmentFunction = fn("lighting/lensFlare", "PS_LensFlare_OcclQuery");
            qd.depthAttachmentPixelFormat = kDepthFormatMtl();
            flareQueryPass = [device newRenderPipelineStateWithDescriptor:qd error:&error];
            if (!flareQueryPass) throw core::LoadError(std::string("flare query pipeline: ") + error.localizedDescription.UTF8String);
            flareVisibilityPass = makeCompute(fn("zd/lighting/lensFlare", "cs_flare_visibility"));
            dirtRestorePass = makeCompute(fn("zd/lighting/lensFlare", "cs_restore_lens_dirt"));
        }
        id<MTLFunction> sfxForwardPs = fn("rabbids/SfxMat", "FW_ps_Main");
        id<MTLFunction> sfxOnlyRefractPs = fn("rabbids/SfxMat", "FW_ps_OnlyRefract");
        id<MTLFunction> sfxCopyPs = fn("rabbids/SfxMat", "BackBufferCopy_ps_Main");
        id<MTLFunction> sfxGBufferPs = fn("rabbids/SfxMat", "GM_ps_Main");
        id<MTLFunction> sfxVs = fn("rabbids/SfxMat", "FW_vs_Main");
        for (u32 b = 0; b < 5; b++) sfxForward[b] = makeSfxPipeline(sfxVs, sfxForwardPs, kHdrFormat, b, vd);
        sfxOnlyRefract = makeSfxPipeline(sfxVs, sfxOnlyRefractPs, kHdrFormat, 0, vd);
        sfxCopy = makeSfxPipeline(sfxVs, sfxCopyPs, kHdrFormat, 0, vd);
        sfxGBuffer = makePipeline(sfxVs, sfxGBufferPs, gbuf, kDepthFormatMtl(), vd);
        {
            // vfx::ParticleVertex
            MTLVertexDescriptor* pvd = [MTLVertexDescriptor vertexDescriptor];
            const NSUInteger poff[5] = {offsetof(vfx::ParticleVertex, position), offsetof(vfx::ParticleVertex, uv),
                                        offsetof(vfx::ParticleVertex, normal), offsetof(vfx::ParticleVertex, life),
                                        offsetof(vfx::ParticleVertex, color)};
            const MTLVertexFormat pfmt[5] = {MTLVertexFormatFloat3, MTLVertexFormatFloat2, MTLVertexFormatFloat3,
                                             MTLVertexFormatFloat, MTLVertexFormatUChar4Normalized};
            for (int i = 0; i < 5; i++) {
                pvd.attributes[i].format = pfmt[i];
                pvd.attributes[i].offset = poff[i];
                pvd.attributes[i].bufferIndex = 0;
            }
            pvd.layouts[0].stride = sizeof(vfx::ParticleVertex);
            id<MTLFunction> psfxVs = fn("rabbids/SfxMat", "FW_vs_Main_Particle");
            for (u32 b = 0; b < 5; b++) psfxForward[b] = makeSfxPipeline(psfxVs, sfxForwardPs, kHdrFormat, b, pvd);
            psfxOnlyRefract = makeSfxPipeline(psfxVs, sfxOnlyRefractPs, kHdrFormat, 0, pvd);
            psfxCopy = makeSfxPipeline(psfxVs, sfxCopyPs, kHdrFormat, 0, pvd);
            psfxGBuffer = makePipeline(psfxVs, sfxGBufferPs, gbuf, kDepthFormatMtl(), pvd);
            refractionParticlePass = makePipeline(fn("postprocess/refraction_3DPass", "vs_Refraction_Particle"),
                                                  fn("postprocess/refraction_3DPass", "ps_Refraction"), {kLdrFormat},
                                                  kDepthFormatMtl(), pvd);
        }
        // Blend state 0: opaque, every channel written (the list's begin 0x4C9B60)
        refractionPass = makePipeline(fn("postprocess/refraction_3DPass", "vs_Refraction"),
                                      fn("postprocess/refraction_3DPass", "ps_Refraction"), {kLdrFormat}, kDepthFormatMtl(), vd);
        shadow = makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB"), nil, {}, kShadowFormat, vd);
        shadowMask = makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB_Mask"),
                                  fn("lighting/shadowMap", "ps_Main_ShadowMapDB_Mask"), {}, kShadowFormat, vd);
        shadowSfxPass = makePipeline(fn("rabbids/SfxMat", "ZOnly_vs_Main"), fn("rabbids/SfxMat", "ZOnly_ps_Main"), {}, kShadowFormat,
                                     vd);
        {
            // Shafts: the slices screen-blended (0x10: INVDESTCOLOR / ONE), no culling
            MTLVertexDescriptor* sv = [MTLVertexDescriptor vertexDescriptor];
            for (int a = 0; a < 4; a++) {  // position, normal, UV0, UV1 (buildShaftMesh)
                sv.attributes[a].format = a < 2 ? MTLVertexFormatFloat3 : MTLVertexFormatFloat2;
                sv.attributes[a].offset = a < 2 ? 12 * a : 24 + 8 * (a - 2);
                sv.attributes[a].bufferIndex = 0;
            }
            sv.layouts[0].stride = 40;
            MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
            pd.vertexFunction = fn("lighting/lightShaft", "vs_Main_Shaft");
            pd.fragmentFunction = fn("lighting/lightShaft", "ps_Main_Shaft");
            pd.vertexDescriptor = sv;
            auto* c = pd.colorAttachments[0];
            c.pixelFormat = MTLPixelFormatRGB10A2Unorm;
            c.blendingEnabled = YES;
            c.sourceRGBBlendFactor = MTLBlendFactorOneMinusDestinationColor;
            c.destinationRGBBlendFactor = MTLBlendFactorOne;
            c.sourceAlphaBlendFactor = MTLBlendFactorOneMinusDestinationAlpha;
            c.destinationAlphaBlendFactor = MTLBlendFactorOne;
            NSError* error = nil;
            shaftPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
            if (!shaftPass) throw core::LoadError(std::string("shaft pipeline: ") + error.localizedDescription.UTF8String);
            shaftBlurH = makePipeline(quad, fn("lighting/lightShaft", "ps_Main_ShaftBlur"), {MTLPixelFormatRGBA8Unorm}, noDepth, nil);
            shaftBlurV = makePipeline(quad, fn("lighting/lightShaft", "ps_Main_ShaftBlur"), {MTLPixelFormatRGB10A2Unorm}, noDepth, nil);
            // The composite (0x4C7FA0): core/utils.fx tech_MulConst
            shaftComposite = makePipeline(quad, fn("core/utils", "ps_MulConst_Shaft"), {kHdrFormat}, kDepthFormatMtl(), nil);
            buildShaftMesh();
        }
        for (u32 b = 0; b < 3; b++)
            for (u32 t = 0; t < 8; t++) decalPipelines[b][t] = makeDecalPipeline(vd, b, t);

        MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
        dd.depthCompareFunction = MTLCompareFunctionLess;
        dd.depthWriteEnabled = YES;
        depthWrite = [device newDepthStencilStateWithDescriptor:dd];
        dd.depthWriteEnabled = NO;
        dd.depthCompareFunction = MTLCompareFunctionAlways;
        depthAlways = [device newDepthStencilStateWithDescriptor:dd];
        dd.depthCompareFunction = MTLCompareFunctionLessEqual;
        depthDecal = [device newDepthStencilStateWithDescriptor:dd];
        dd.depthWriteEnabled = YES;
        depthLessEqualWrite = [device newDepthStencilStateWithDescriptor:dd];
        dd.depthWriteEnabled = NO;
        dd.depthCompareFunction = MTLCompareFunctionAlways;
        depthOff = [device newDepthStencilStateWithDescriptor:dd];

        MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
        sd.minFilter = MTLSamplerMinMagFilterLinear;
        sd.magFilter = MTLSamplerMinMagFilterLinear;
        sd.mipFilter = MTLSamplerMipFilterLinear;
        sd.sAddressMode = MTLSamplerAddressModeRepeat;
        sd.tAddressMode = MTLSamplerAddressModeRepeat;
        sd.maxAnisotropy = 8;
        sampler = [device newSamplerStateWithDescriptor:sd];

        MTLSamplerDescriptor* ss = [MTLSamplerDescriptor new];
        ss.minFilter = MTLSamplerMinMagFilterLinear;
        ss.magFilter = MTLSamplerMinMagFilterLinear;
        ss.sAddressMode = MTLSamplerAddressModeClampToEdge;
        ss.tAddressMode = MTLSamplerAddressModeClampToEdge;
        ss.compareFunction = MTLCompareFunctionLessEqual;
        shadowSampler = [device newSamplerStateWithDescriptor:ss];

        // The post noise sampler (view+0x1428, 0x4823C0): point filtering, wrap.
        MTLSamplerDescriptor* ps = [MTLSamplerDescriptor new];
        ps.minFilter = MTLSamplerMinMagFilterNearest;
        ps.magFilter = MTLSamplerMinMagFilterNearest;
        ps.sAddressMode = MTLSamplerAddressModeRepeat;
        ps.tAddressMode = MTLSamplerAddressModeRepeat;
        pointWrapSampler = [device newSamplerStateWithDescriptor:ps];

        MTLSamplerDescriptor* cs = [MTLSamplerDescriptor new];
        cs.minFilter = MTLSamplerMinMagFilterLinear;
        cs.magFilter = MTLSamplerMinMagFilterLinear;
        cs.sAddressMode = MTLSamplerAddressModeClampToEdge;
        cs.tAddressMode = MTLSamplerAddressModeClampToEdge;
        clampSampler = [device newSamplerStateWithDescriptor:cs];

        // State 5 (bilinear, wrap): the bloom and DOF results in the main pass.
        MTLSamplerDescriptor* lw = [MTLSamplerDescriptor new];
        lw.minFilter = MTLSamplerMinMagFilterLinear;
        lw.magFilter = MTLSamplerMinMagFilterLinear;
        lw.sAddressMode = MTLSamplerAddressModeRepeat;
        lw.tAddressMode = MTLSamplerAddressModeRepeat;
        linearWrapSampler = [device newSamplerStateWithDescriptor:lw];

        MTLTextureDescriptor* wd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                      width:1 height:1 mipmapped:NO];
        white = [device newTextureWithDescriptor:wd];
        const u32 px = 0xFFFFFFFF;
        [white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&px bytesPerRow:4];
        fallbackMaterial.diffuse = white;

        MTLTextureDescriptor* cd = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                         size:1 mipmapped:NO];
        blackCube = [device newTextureWithDescriptor:cd];
        const u32 black = 0xFF000000;
        for (int f = 0; f < 6; f++) {
            [blackCube replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 slice:f withBytes:&black
                         bytesPerRow:4 bytesPerImage:4];
        }

        shadowMaps = makeShadowMaps(1);
        makeNoiseTexture();
        GpuLight none{};
        lightBuffer = [device newBufferWithBytes:&none length:sizeof(none) options:MTLResourceStorageModeShared];
    }

    static MTLPixelFormat kDepthFormatMtl() { return MTLPixelFormat(kDepthFormat); }

    id<MTLTexture> makeShadowMaps(u32 slices) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor new];
        d.textureType = MTLTextureType2DArray;
        d.pixelFormat = kShadowFormat;
        d.width = kShadowSize;
        d.height = kShadowSize;
        d.arrayLength = std::max(slices, 1u);
        d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        d.storageMode = MTLStorageModePrivate;
        return [device newTextureWithDescriptor:d];
    }

    id<MTLTexture> uploadTexture(const k3d::TextureData& t, bool srgb = false) {
        const auto& base = t.levels[0];
        if (k3d::isBlockCompressed(t.format) && (base.width % 4 || base.height % 4)) return nil;
        const MTLPixelFormat format = srgb ? srgbFormat(metalFormat(t.format)) : metalFormat(t.format);
        MTLTextureDescriptor* d = t.faces == 6
            ? [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:format size:base.width mipmapped:NO]
            : [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                  width:base.width
                                                                 height:base.height
                                                              mipmapped:NO];
        d.mipmapLevelCount = t.mips;
        d.usage = MTLTextureUsageShaderRead;
        if (t.format == k3d::PixelFormat::L8 || t.format == k3d::PixelFormat::BC4) {
            d.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                      MTLTextureSwizzleOne);
        } else if (t.format == k3d::PixelFormat::A8L8) {
            d.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                      MTLTextureSwizzleGreen);
        }
        id<MTLTexture> tex = [device newTextureWithDescriptor:d];
        for (size_t i = 0; i < t.levels.size(); i++) {
            const auto& l = t.levels[i];
            NSUInteger rowBytes = k3d::isBlockCompressed(t.format)
                                      ? NSUInteger(std::max(1u, (l.width + 3) / 4)) * k3d::blockBytes(t.format)
                                      : NSUInteger(l.width) * k3d::bytesPerPixel(t.format);
            [tex replaceRegion:MTLRegionMake2D(0, 0, l.width, l.height)
                   mipmapLevel:i % t.mips
                         slice:i / t.mips
                     withBytes:l.pixels.data()
                   bytesPerRow:rowBytes
                 bytesPerImage:0];
        }
        return tex;
    }

    id<MTLTexture> texture(u32 texKey, k3d::Assets& assets) {
        auto it = textures.find(texKey);
        if (it == textures.end()) {
            id<MTLTexture> tex = nil;
            // D3DSAMP_SRGBTEXTURE comes from the GPU texture's flags & ((device+0x256C & 0x80 | 0x40) << 22)
            // (0x5A9630). 0x54E170 gives .tex flag 0x2 (lightmaps and RNM maps only) GPU flag 0x10000000
            // and .tex flag 0x100000 (colour maps) 0x20000000. Device flag 0x80 (the gamma-correct
            // pipeline) is never set on PC, so only lightmaps are decoded; colour maps are sampled as
            // stored (see lighting.md, Gamma).
            if (auto t = assets.texture(texKey)) {
                const bool srgb = (t->desc.flags & 0x2) || (srgbAllGammaTextures && (t->desc.flags & 0x100000));
                tex = uploadTexture(t->data, srgb);
            }
            it = textures.emplace(texKey, tex).first;
        }
        return it->second;
    }

    // Undecoded classes the engine draws as a white opaque stand-in when they're a base layer.
    // The ones below never draw into the scene colour (a shadow caster, the post chain's
    // refraction and mask buffers, smog volumes), so they're skipped instead.
    static bool neverInSceneColour(const std::string& className) {
        return className == "CastShadowOnly" || className == "PostProcessMask" || className == "Refraction" ||
               className == "SmogRabbids";
    }

    // The layers of a material that draw: every active layer, each its own draw (the layer
    // loop 0x5A6EA0 skips layers whose draw flag 0x4D3DE0 cleared, i.e. inactive ones). A layer
    // of a class the engine doesn't decode draws as a white opaque stand-in when it's the base
    // layer (as before), and not at all otherwise. -1 = the fallback material (no .mta).
    std::vector<int> drawnLayers(u32 mtaKey, k3d::Assets& assets) {
        std::vector<int> out;
        auto m = mtaKey ? assets.material(mtaKey) : nullptr;
        if (!m || m->layers.empty()) {
            out.push_back(-1);
            return out;
        }
        for (size_t i = 0; i < m->layers.size(); i++) {
            const k3d::MaterialLayer& l = m->layers[i];
            if (l.inactive) continue;
            if (!l.classDecoded && (i != 0 || neverInSceneColour(l.className))) continue;
            if (l.isClass("Refraction")) continue;  // the perturbation texture only (refractionLayers)
            out.push_back(int(i));
            if (firstLayerOnly) break;
        }
        return out;
    }

    // The layers of a material in the refraction list: the active K3D_material_Refraction layers
    // with a distortion map (their pass mask, 0x4F4FB0, has 0x10 only then: 0x4F48D0 clears
    // +0x108 without a map).
    std::vector<const GpuMaterial*> refractionLayers(u32 mtaKey, k3d::Assets& assets) {
        std::vector<const GpuMaterial*> out;
        auto m = mtaKey ? assets.material(mtaKey) : nullptr;
        if (!m) return out;
        for (size_t i = 0; i < m->layers.size(); i++) {
            const k3d::MaterialLayer& l = m->layers[i];
            if (l.inactive || !l.isClass("Refraction")) continue;
            const GpuMaterial* g = gpuMaterial(mtaKey, int(i), assets);
            if (g->refraction) out.push_back(g);
        }
        return out;
    }

    const GpuMaterial* gpuMaterial(u32 mtaKey, int layerIndex, k3d::Assets& assets) {
        if (!mtaKey || layerIndex < 0) return &fallbackMaterial;
        const u64 cacheKey = (u64(u32(layerIndex)) << 32) | mtaKey;
        if (auto it = materials.find(cacheKey); it != materials.end()) return &it->second;
        GpuMaterial gm = fallbackMaterial;
        auto m = assets.material(mtaKey);
        if (m && size_t(layerIndex) < m->layers.size()) {
            const k3d::MaterialLayer& layer = m->layers[layerIndex];
            gm.alpha = layer.alpha;
            if (const k3d::MaterialLayer* b = layer.isClass("BasicRabbids") ? &layer : nullptr) {
                gm.alphaThreshold = b->alphaThreshold;
                if (b->blendMode >= 1 && b->blendMode <= 4) gm.blendMode = b->blendMode;
                namespace F = k3d::BasicRabbidsFlags;
                gm.forwardFlags = b->classFlags & (F::kSmog | F::kFog | F::kDiffuseLighting | F::kSpecularLighting | F::kBoxEnv);
                b->diffuseMultiplier(gm.diffuseMultiplier);
                gm.rimParams[0] = b->rimPower();
                gm.rimParams[1] = b->rimMul();
                gm.rimParams[2] = b->rim[2];
                gm.rimParams[3] = b->specCubeIntensity();
                gm.features[2] = (b->classFlags & k3d::BasicRabbidsFlags::kRim) ? 1 : 0;
                // key builder 0x4FFDC0: USE_INSTANCECOLOR2 wins over USE_INSTANCECOLOR
                if (b->classFlags & k3d::BasicRabbidsFlags::kInstanceColor2) {
                    gm.features2[0] = 4;
                } else if (b->classFlags & k3d::BasicRabbidsFlags::kInstanceColor) {
                    gm.features2[0] = 2;
                }
                if (u32 key = b->normalMapKey()) {  // the G-buffer drops it with ZD_PC_NORMALS (drawItem)
                    if (auto t = assets.texture(key)) {
                        gm.normalMap = texture(key, assets);
                        // USE_NORMALMAP_BC5 when the map is BC5 (key builder 0x4FFDC0)
                        if (gm.normalMap) gm.features[3] = t->data.format == k3d::PixelFormat::BC5 ? 2 : 1;
                    }
                }
                if (u32 key = b->rgbaoKey()) {
                    gm.rgbao = texture(key, assets);
                    if (gm.rgbao) {
                        gm.features[0] = b->rgbaoMode;
                        gm.features[1] = (b->classFlags & k3d::BasicRabbidsFlags::kUv2Details) ? 1 : 0;
                    }
                }
                if (u32 texKey = b->uv1ParamsKey()) gm.uv1Params = texture(texKey, assets);
            }
            if (layer.isClass("SmogRabbids")) {
                gm.smog = true;
                gm.smogMode = layer.smog.mode;
                gm.smogNoise[0] = layer.smog.noiseScale;
                gm.smogNoise[1] = layer.smog.noiseSpeed;
                gm.smogNoise[2] = layer.smog.noiseIntensity;
            }
            if (layer.isClass("CrackDirt") && layer.classVersion >= 7) {
                setupDecal(gm, layer, assets);
            } else if (layer.isClass("SkyMat")) {
                setupSky(gm, layer, assets);
            } else if (layer.isClass("SplashRabbids")) {
                setupSfx(gm, layer, assets);
            } else if (layer.isClass("Refraction")) {
                setupRefraction(gm, layer, assets);
            } else if (!layer.textureSlots.empty() && layer.textureSlots[0]) {
                if (id<MTLTexture> tex = texture(layer.textureSlots[0], assets)) gm.diffuse = tex;
            }
            // The layer's spot shadow mask (the class's +0x34, read by 0x4D3DE0): an alpha-tested
            // layer's diffuse (0x4FF6A0, 0x500D50), which the shadow pass tests with USE_MASK
            if (layer.isClass("BasicRabbids") || layer.isClass("SplashRabbids")) {
                const u32 flags = layer.isClass("SplashRabbids") ? layer.splash.flags : layer.classFlags;
                gm.shadowMask = (flags & 0x40) && layer.slotKey(0) != 0;
            }
        }
        return &materials.emplace(cacheKey, gm).first->second;
    }

    // 0x502560: a curve as 3 x float4 for ComputeCurve: its first five samples (the last one
    // repeated) as four linear segments. x is the sample's own 0..1 position, y is scaled to the
    // curve's range; without a curve, the value at x = 0, 0.25, 0.5, 0.75, 1.
    static void curveTable(const k3d::Curve* c, f32 value, f32 out[3][4]) {
        f32 x[5] = {0, 0.25f, 0.5f, 0.75f, 1}, y[5] = {value, value, value, value, value};
        if (c && !c->samples.empty()) {
            for (size_t i = 0; i < 5; i++) {
                const k3d::Curve::Sample& s = c->samples[std::min(i, c->samples.size() - 1)];
                x[i] = s.x;
                y[i] = s.y * (c->maxY - c->minY) + c->minY;
            }
        }
        for (int k = 0; k < 4; k++) {
            const f32 dx = x[k + 1] - x[k];
            const f32 slope = std::fabs(dx) > 1e-7f ? (y[k + 1] - y[k]) / dx : 0.0f;
            out[0][k] = slope;
            out[1][k] = y[k] - x[k] * slope;
        }
        out[2][0] = x[1], out[2][1] = x[2], out[2][2] = x[3], out[2][3] = 0;
    }

    // SplashRabbids: the textures, defines and constants of its compile step (0x5017C0) and key
    // builder (0x503250).
    void setupSfx(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets) {
        auto sm = std::make_shared<SfxMaterial>();
        SfxMaterial& m = *sm;
        const k3d::SplashParams& p = m.p = l.splash;
        m.frozen = l.inactive;
        const u32 flags = p.flags, blend = p.blendMode;
        namespace F = k3d::SplashFlags;
        m.lit = (flags & (F::kDiffuseLighting | F::kSpecularLighting)) != 0;
        m.refraction = (blend == 1 || blend == 3) && p.refractionIntensity > 0 && l.slotKey(3);
        m.onlyRefract = m.refraction && p.onlyRefract;
        u32& f = m.features;

        // Textures: the diffuse only when enabled (else the default white); the normal map when
        // enabled and lit, or for the G-buffer; the refraction layer 2 whenever it has a key.
        m.diffuse = white;
        if (u32 key = l.slotKey(0)) {
            if (id<MTLTexture> t = texture(key, assets)) m.diffuse = t;
        }
        m.normal = m.encoded = m.refract1 = m.refract2 = white;
        if (u32 key = l.slotKey(1); key && (m.lit || blend == 0)) {
            if (auto t = assets.texture(key)) {
                if (id<MTLTexture> tex = texture(key, assets)) {
                    m.normal = tex;
                    f |= Sfx::kBump;
                    if (t->data.format == k3d::PixelFormat::BC5) f |= Sfx::kBc5;  // format byte 32
                }
            }
        }
        if (u32 key = l.slotKey(2)) {
            if (id<MTLTexture> t = texture(key, assets)) {
                m.encoded = t;
                f |= Sfx::kEncoded;
            }
        }
        if (m.refraction) {
            if (id<MTLTexture> t = texture(l.textureSlots[3], assets)) m.refract1 = t;
            f |= Sfx::kRefraction1;
            if (l.textureSlots[4]) {  // its enable flag is ignored (0x5017C0: +0xD8 != 0)
                if (id<MTLTexture> t = texture(l.textureSlots[4], assets)) m.refract2 = t;
                f |= Sfx::kRefraction2;
            }
            if (blend == 3) f |= Sfx::kRefractionAddAlpha;
            if (p.refractionMask) f |= Sfx::kRefractionMask;
        }

        // Defines
        if (flags & F::kAnimatedTexture) {
            f |= Sfx::kAnimatedTexture;
            if (flags & F::kAnimatedBlend) f |= Sfx::kAnimatedBlend;
            if (p.animLines != 1.0f) f |= Sfx::kAnimatedLines;
        }
        if (flags & F::kParticleTime) f |= Sfx::kParticleTime;
        // USE_UV_TRANSFORM: the draw's UV block has a mapper with modifiers (or planar), 0x5A5190
        if (p.uv[0].transforms() || (m.refraction && (p.uv[1].transforms() || (l.textureSlots[4] && p.uv[2].transforms()))))
            f |= Sfx::kUvTransform;
        // USE_PLANAR1 / USE_PLANAR2 (0x5A49D0 from 0x5A57C0's per-mapper flags): mapper 0, and
        // mapper 1 (the refraction layers; mapper 2 has no define and follows mapper 1's). The
        // identity and world gizmos are projected (UvMapper::planarProjected; the world one per
        // draw in sfxUniforms), the unshipped others would stay on the mesh UVs.
        if (p.uv[0].planarProjected()) f |= Sfx::kPlanar1;
        if (m.refraction && p.uv[1].planarProjected()) f |= Sfx::kPlanar2;
        if (flags & F::kAlphaTest) f |= Sfx::kAlphaTest;
        if (flags & F::kNoVertexRgb) f |= Sfx::kNoVertexRgb;
        if (p.spriteLighting == 1 || p.spriteLighting == 2) f |= Sfx::kSpriteHalfNormal;
        if (p.spriteLighting == 2) f |= Sfx::kSpriteNoNormal;
        if (p.noiseIntensity[0] != 0) f |= Sfx::kNoiseX;
        if (p.noiseIntensity[1] != 0) f |= Sfx::kNoiseY;
        if (p.noiseIntensity[2] != 0) f |= Sfx::kNoiseZ;
        if (p.uv2Details) f |= Sfx::kUv2Details;
        if (flags & F::kNearFade) f |= Sfx::kNearFade;
        if (flags & F::kAngularFade) f |= Sfx::kAngularFade;
        if (blend != 0) {  // tech_Forward only
            if (flags & F::kDiffuseLighting) f |= Sfx::kDiffuseLighting;
            if (flags & F::kSpecularLighting) f |= Sfx::kSpecularLighting;
            if ((flags & F::kBoxEnv) && (flags & F::kSpecularLighting)) f |= Sfx::kBoxEnv;
            if (flags & F::kLightingToAlpha) f |= Sfx::kLightingToAlpha;
            if (flags & F::kInstanceColor) f |= Sfx::kInstanceColor;
            if (flags & F::kDepthTransparency) f |= Sfx::kDepthTransparency;
        }
        if (m.onlyRefract)  // tech_OnlyRefract strips the lighting, bump and encoded defines
            f &= ~(Sfx::kDiffuseLighting | Sfx::kSpecularLighting | Sfx::kBump | Sfx::kEncoded | Sfx::kBoxEnv);

        // VS_MatConst
        const f32 cols = p.animColumns, lines = p.animLines;
        m.anim[0] = cols * lines, m.anim[1] = 1.0f / cols;
        m.anim[2] = (flags & F::kClockPeriod) ? p.period : 256.0f, m.anim[3] = p.animSpeed;
        m.animLines[0] = lines, m.animLines[1] = 1.0f / lines, m.animLines[2] = 1.0f / (cols * lines);
        for (int k = 0; k < 3; k++) {
            m.noiseSpeed[k] = p.noiseSpeed[k];
            m.noiseIntensity[k] = p.noiseIntensity[k];
            m.noiseScale[k] = p.noiseScale[k] * 0.15915494f;  // 1 / 2 pi
        }
        m.noiseIntensity[3] = (flags & F::kNoisePositive) ? 0.0f : -100000.0f;
        m.noiseScale[3] = (flags & F::kNoiseVertexRed) ? 1.0f : 0.0f;
        m.fades[0] = 1.0f / p.nearFade;
        m.fades[1] = -std::max(p.angularFade, 1.0f);
        for (int k = 0; k < 4; k++)
            if (p.curves[k].key) m.curves[k] = assets.curve(p.curves[k].key);
        if (flags & F::kParticleTime) {
            for (int k = 0; k < 4; k++) curveTable(m.curves[k].get(), p.curves[k].value, &m.curveTables[3 * k]);
        }
        // PS_MatConst
        m.params[0][0] = p.specIntensity * (blend != 0 ? 4.0f : 1.0f);
        m.params[0][1] = p.specPower * (blend == 0 ? 0.01f : 1.0f);
        m.params[0][2] = p.cubeBlur;
        m.params[0][3] = p.cubeIntensity * 0.25f;
        m.params[1][0] = 1.0f / cols, m.params[1][1] = -1.0f;
        m.params[1][2] = p.selfIllum, m.params[1][3] = p.depthFactor;
        std::copy(l.slotParams[0].color, l.slotParams[0].color + 4, m.color);
        m.refractParam[0] = l.slotParams[4].color[3];
        m.refractParam[1] = p.refractionIntensity;

        updateSfx(m, 0);
        gm.sfx = sm;
        gm.alpha = l.alpha;
        sfxMaterials.push_back(sm);
    }

    // 0x503580, once per frame: the material clock (+0x50), wrapped at 256 s or the period,
    // and f4_Curves from the curves at that clock. With USE_PARTICLE_TIME f4_Curves is zero (the
    // shader evaluates the curves per vertex). The UV matrices come from the UV clock.
    void updateSfx(SfxMaterial& m, f32 dt) {
        namespace F = k3d::SplashFlags;
        const k3d::SplashParams& p = m.p;
        if (p.flags & F::kParticleTime) {
            std::fill(m.curvesNow, m.curvesNow + 4, 0.0f);
        } else {
            if (!m.frozen) {
                if (p.flags & F::kClockRuns) m.clock += dt;
                const f32 wrap = (p.flags & F::kClockPeriod) ? p.period : 256.0f;
                if (wrap > 0)
                    while (m.clock > wrap) m.clock -= wrap;
            }
            for (int k = 0; k < 4; k++) {
                if (m.curves[k]) {
                    m.curvesNow[k] = m.curves[k]->evaluate(m.clock);
                } else {
                    m.curvesNow[k] = k < 2 ? p.curves[k].value : p.curves[k].value * m.clock;
                }
            }
        }
        for (int i = 0; i < 3; i++) k3d::uvMatrix(p.uv[i], uvClock, m.uvMat[i]);
    }

    // K3D_material_Refraction's draw setup (0x4F48D0): no draw without a distortion map (+0x100,
    // enabled by +0x108). The mask goes on sampler 1 when it's set and enabled (+0x10C) and not
    // read from the distortion map's alpha, else Internal/White (view+0x5C, 0x4818C0: 2x2, bytes
    // 0xFF). USE_DISTO_ALPHA_CHANNEL_MASK when +0x110 is set or the mask is the distortion map
    // itself with no UV modifier on either mapper, and the map is A8R8G8B8 or DXT5 (format 0 or
    // 0xB); no shipped layer has it. USE_UV_TRANSFORM when either mapper transforms (0x4F4850,
    // 0x5A5190); USE_ANIMATED_TEXTURE / _BLEND from +0x124.
    void setupRefraction(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets) {
        const k3d::MaterialLayer::Refraction& f = l.refraction;
        auto bumpTex = l.slotKey(0) ? assets.texture(l.textureSlots[0]) : nullptr;
        id<MTLTexture> bump = bumpTex ? texture(l.textureSlots[0], assets) : nil;
        if (!bump) return;
        auto r = std::make_shared<RefractionMaterial>();
        r->bump = bump;
        r->mask = white;
        const bool sameMap = l.slotKey(1) && l.textureSlots[1] == l.textureSlots[0] && f.uv[0].modifiers.empty() &&
                             f.uv[1].modifiers.empty();
        const k3d::PixelFormat fmt = bumpTex->data.format;
        const bool alphaMask = (f.alphaMask || sameMap) && (fmt == k3d::PixelFormat::A8R8G8B8 || fmt == k3d::PixelFormat::DXT5);
        if (alphaMask) {
            r->features |= Refr::kAlphaMask;
        } else if (u32 key = l.slotKey(1)) {
            if (id<MTLTexture> t = texture(key, assets)) r->mask = t;
        }
        if (f.uv[0].transforms() || f.uv[1].transforms()) r->features |= Refr::kUvTransform;
        if (f.animFlags & 1) {
            r->features |= Refr::kAnimatedTexture;
            if (f.animFlags & 2) r->features |= Refr::kAnimatedBlend;
        }
        r->intensity = f.intensity;
        r->columns = f.animColumns;
        r->speed = f.animSpeed;
        r->uv[0] = f.uv[0];
        r->uv[1] = f.uv[1];
        // refraction_3DPass.metal takes the mesh UVs: the PC cache has no variant with USE_PLANAR1/2,
        // and no shipped Refraction mapper is planar with a gizmo the engine projects (refract.mta's
        // has gizmo 2), so uvMatrix must not return a planar mapper's position rows here.
        for (k3d::UvMapper& m : r->uv)
            if (m.planarProjected()) m.type = 0;
        gm.refraction = std::move(r);
    }

    // SkyMat: the shader key (0x4D6C20) and PS_ElemConst (0x4D6740). There's no sun light in
    // what the engine draws, so the sun direction is the default (0, 0, 1).
    void setupSky(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets) {
        const k3d::MaterialLayer::Sky& s = l.sky;
        gm.sky = true;
        auto set = [&](int reg, f32 x, f32 y, f32 z, f32 w) {
            gm.skyConst[reg][0] = x, gm.skyConst[reg][1] = y, gm.skyConst[reg][2] = z, gm.skyConst[reg][3] = w;
        };
        auto setColor = [&](int reg, const f32 c[4]) { set(reg, c[0], c[1], c[2], c[3]); };
        setColor(0, s.colorUp);
        setColor(1, s.colorDown);
        const f32 range = s.slope[1] - s.slope[0];
        set(2, 1.0f / range, -s.slope[0] / range, 0, 0);
        set(3, 0, 0, 1, 0);
        set(4, s.sunColor[0], s.sunColor[1], s.sunColor[2], s.sunIntensity);
        set(5, s.haloColor[0], s.haloColor[1], s.haloColor[2], s.haloIntensity);
        set(6, s.sunPower, s.haloPower, 1.0f + 2.0f * s.sunHardness, -s.sunHardness);
        set(7, s.colorBack[0], s.colorBack[1], s.colorBack[2], s.backPower);
        for (int i = 0; i < 4; i++) {
            set(8 + 2 * i, 0, 0, s.layers[i].scale[0], s.layers[i].scale[1]);  // the scroll never advances
            setColor(9 + 2 * i, s.layers[i].color);
            if (s.textureEnable[i] && s.textures[i]) {
                gm.skyLayers[i] = texture(s.textures[i], assets);
                if (gm.skyLayers[i]) gm.skyFlags |= 1u << i;
            }
        }
        if (s.sunHaloEnable && s.sunIntensity > 0.001f) gm.skyFlags |= 0x10;
        if (s.sunHaloEnable && s.haloIntensity > 0.001f) gm.skyFlags |= 0x20;
        const bool back = std::fabs(s.colorBack[0] - 1) > 0.01f || std::fabs(s.colorBack[1] - 1) > 0.01f ||
                          std::fabs(s.colorBack[2] - 1) > 0.01f;
        if (back && s.backEnable) gm.skyFlags |= 0x40;
        if (std::getenv("ZD_LOG_SKY"))
            LOG_INFO("sky material: flags %X, layer 0 texture %08X (%s)", gm.skyFlags, s.textures[0], gm.skyLayers[0] ? "loaded" : "none");
    }

    // CrackDirt: the textures, key flags and constants its draw setup (0x4EFF50) picks.
    void setupDecal(GpuMaterial& gm, const k3d::MaterialLayer& l, k3d::Assets& assets) {
        const auto& cd = l.crackDirt;
        gm.decal = true;
        auto slotTexture = [&](int i) -> std::shared_ptr<const k3d::Assets::Texture> {
            if (!l.textureSlots[i] || !l.slotParams[i].enabled) return nullptr;
            return assets.texture(l.textureSlots[i]);
        };
        if (auto t = slotTexture(0)) {  // USE_DIFFUSE (+ DXT1_DIFFUSE)
            gm.diffuse = texture(l.textureSlots[0], assets);
            gm.decalTargets |= 1;
            gm.features2[1] |= 1;
            gm.features2[3] = t->data.format == k3d::PixelFormat::DXT1 ? 1 : 0;
        }
        if (slotTexture(2)) {  // USE_SPECULAR
            gm.uv1Params = texture(l.textureSlots[2], assets);
            gm.decalTargets |= 2;
            gm.features2[1] |= 2;
        }
        if (auto t = slotTexture(3)) {  // USE_BUMP (+ USE_NORMALMAP_BC5)
            gm.normalMap = texture(l.textureSlots[3], assets);
            gm.decalTargets |= 4;
            gm.features[3] = t->data.format == k3d::PixelFormat::BC5 ? 2 : 1;
        }
        l.diffuseMultiplier(gm.decalDiffuse);
        if ((gm.decalTargets & 2) && !(gm.decalTargets & 1)) gm.decalDiffuse[0] = gm.decalDiffuse[1] = 1;
        gm.decalSpecular[0] = -1;
        gm.decalSpecular[1] = cd.hardnessCenter - cd.hardnessWidth;
        gm.decalSpecular[2] = cd.hardnessCenter + cd.hardnessWidth;
        gm.decalSpecular[3] = cd.noiseScale;
        gm.decalAlpha[0] = cd.noiseOffset;
        gm.decalAlpha[1] = cd.noiseStrength;
        gm.decalAlpha[2] = -1;
        gm.decalAlpha[3] = cd.alpha;
        gm.fadeNear = cd.fadeNear;
        gm.fadeFar = cd.fadeFar;
        gm.uvScale[0] = cd.uvScale[0];
        gm.uvScale[1] = cd.uvScale[1];
        if (cd.blendMode == 5) gm.decalBlend = 1;
        if (cd.blendMode == 0xB) {
            gm.decalBlend = 2;
            gm.features2[2] = 1;  // UNBIAS_ALBEDO
        }
    }

    // An environment light: box (0x4B1490, a cubemap applied inside a box), spheric (0x4B30E0,
    // inside a sphere) or infinite (0x4B1AB0, everywhere). The cubemap is picked per frame
    // (prepareEnvLights: misc.z).
    void addEnvLight(const k3d::SceneLight& sl, k3d::Assets& assets) {
        const k3d::Light& l = *sl.light;
        GpuLight g{};
        g.position[0] = sl.position.x;
        g.position[1] = sl.position.y;
        g.position[2] = sl.position.z;
        g.normalAtt[0] = l.env.twist;  // the intensity is the view's (FrameUniforms.lighting.y)
        if (l.type == k3d::LightType::BoxEnv) {
            const core::Vec3 nearE = l.boxNear, farE = l.boxFar;
            g.info[0] = std::min(nearE.x, farE.x - 0.001f);
            g.info[1] = std::min(nearE.y, farE.y - 0.001f);
            g.info[2] = std::min(nearE.z, farE.z - 0.001f);
            g.direction[0] = farE.x;
            g.direction[1] = farE.y;
            g.direction[2] = farE.z;
            core::Mat4 toBox;  // rows: the object's unit axes
            for (int axis = 0; axis < 3; axis++) {
                core::Vec3 a = core::normalize({sl.transform.at(0, axis), sl.transform.at(1, axis), sl.transform.at(2, axis)});
                toBox.at(axis, 0) = a.x;
                toBox.at(axis, 1) = a.y;
                toBox.at(axis, 2) = a.z;
            }
            copyMatrix(toBox, g.shadowViewProj);
        } else if (l.type == k3d::LightType::SphericEnv) {
            // f4_LightInfo.xy (0x4B30E0): on the squared distance, 1 inside near', 0 at far
            const f32 farR = l.farRadius, nearR = std::min(l.nearRadius, farR - 0.001f);
            g.info[0] = -1.0f / (farR * farR - nearR * nearR);
            g.info[1] = -(g.info[0] * farR * farR);
        }
        g.misc[0] = u32(l.type);
        g.misc[1] = l.flags;
        EnvLight e;
        e.light = u32(lights.size());
        e.data = sl.light;
        e.name = assets.library().nameOf(sl.objectKey);
        if (l.env.cubemap) {
            if (id<MTLTexture> cube = texture(l.env.cubemap, assets); cube && cube.textureType == MTLTextureTypeCube)
                e.baked = cube;
        }
        e.capturePosition = sl.position + l.env.offset;
        e.reach = l.type == k3d::LightType::BoxEnv ? boxReach(g) : l.type == k3d::LightType::SphericEnv ? l.farRadius : -1.0f;
        envLights.push_back(e);
        lights.push_back(g);
    }

    static bool isEnvLight(const GpuLight& g) { return g.misc[0] >= 6 && g.misc[0] <= 8; }

    // How far from its position a deferred light can add anything, for culling (< 0: nowhere).
    static f32 lightReach(const GpuLight& g) {
        if (isEnvLight(g)) {  // nothing without a map this frame
            if (g.misc[2] == 0) return -1.0f;
            if (g.misc[0] == 6) return boxReach(g);
            if (g.misc[0] == 7) return std::sqrt(g.info[1] / -g.info[0]);  // far
            return 1e30f;  // infinite
        }
        return -g.info[1] / g.info[0];  // omni, spot: the far radius (distance attenuation is 0 beyond)
    }

    // A box environment light's reach: the farthest corner of its outer box.
    static f32 boxReach(const GpuLight& g) {
        {
            core::Mat4 toBox;
            std::copy(g.shadowViewProj, g.shadowViewProj + 16, toBox.m);
            const core::Mat4 fromBox = toBox.inverse();
            const core::Vec3 origin = fromBox.transformPoint({0, 0, 0});
            f32 reach = 0;
            for (int c = 0; c < 8; c++) {
                const core::Vec3 corner{(c & 1) ? g.direction[0] : -g.direction[0], (c & 2) ? g.direction[1] : -g.direction[1],
                                        (c & 4) ? g.direction[2] : -g.direction[2]};
                reach = std::max(reach, core::length(fromBox.transformPoint(corner) - origin));
            }
            return reach;
        }
    }

    // Per 16x16 tile, the lights that reach it (zd/lighting/lightCulling.metal), for ps_Main_Lighting2D.
    void cullLights(id<MTLCommandBuffer> cb, const std::vector<GpuLight>& frameLights, const Camera& cam,
                    const core::Mat4& proj, u32 w, u32 h) {
        const u32 count = u32(std::min<size_t>(frameLights.size(), kMaxCulledLights));
        const u32 words = (count + 31) / 32;
        const u32 tilesX = (w + kLightTileSize - 1) / kLightTileSize, tilesY = (h + kLightTileSize - 1) / kLightTileSize;
        const NSUInteger bytes = std::max<NSUInteger>(NSUInteger(tilesX) * tilesY * words * sizeof(u32), 4);
        if (tileMasks.length < bytes) tileMasks = [device newBufferWithLength:bytes options:MTLResourceStorageModePrivate];
        if (count == 0) return;

        // Bounding spheres in view space, a little larger than the lights' reach so that depth
        // precision never drops a pixel the light touches.
        const core::Mat4 view = cam.view();
        std::vector<std::array<f32, 4>> bounds(count);
        for (u32 i = 0; i < count; i++) {
            const GpuLight& g = frameLights[i];
            const core::Vec3 c = view.transformPoint({g.position[0], g.position[1], g.position[2]});
            f32 reach = lightReach(g);
            if (i < lightRenderMask.size() && !(lightRenderMask[i] & 0x4000)) reach = -1;  // forward list only
            if (i < lightHidden.size() && lightHidden[i]) reach = -1;  // in no sector the view reaches
            bounds[i] = {c.x, c.y, c.z, reach < 0 ? -1.0f : reach * 1.01f + 0.05f + std::fabs(c.z) * 0.002f};
        }
        LightCullUniforms cu{};
        cu.proj[0] = proj.at(0, 0);
        cu.proj[1] = proj.at(1, 1);
        cu.proj[2] = proj.at(2, 2);  // depth = (A z + B) / -z, so view depth -z = B / (depth + A)
        cu.proj[3] = proj.at(2, 3);
        cu.viewport[0] = f32(w);
        cu.viewport[1] = f32(h);
        cu.viewport[2] = 1.0f / f32(w);
        cu.viewport[3] = 1.0f / f32(h);
        cu.counts[0] = count;
        cu.counts[1] = words;
        cu.counts[2] = tilesX;
        cu.counts[3] = lightCulling ? 1 : 0;
        id<MTLComputeCommandEncoder> ce = beginCompute(cb, "light culling");
        [ce setComputePipelineState:lightCullPass];
        [ce setBytes:&cu length:sizeof(cu) atIndex:0];
        if (bounds.size() * sizeof(bounds[0]) <= 4096) {
            [ce setBytes:bounds.data() length:bounds.size() * sizeof(bounds[0]) atIndex:1];
        } else {
            [ce setBuffer:[device newBufferWithBytes:bounds.data() length:bounds.size() * sizeof(bounds[0])
                                             options:MTLResourceStorageModeShared]
                   offset:0
                  atIndex:1];
        }
        [ce setBuffer:tileMasks offset:0 atIndex:2];
        [ce setTexture:depthRT atIndex:0];
        [ce dispatchThreadgroups:MTLSizeMake(tilesX, tilesY, 1) threadsPerThreadgroup:MTLSizeMake(kLightTileSize, kLightTileSize, 1)];
        [ce endEncoding];
    }

    // An omni or spot light's constants (0x4AF640 / 0x4AFD20), without its shadow map.
    static GpuLight makeLight(const k3d::Light& l, core::Vec3 position, core::Vec3 direction) {
        GpuLight g{};
        f32 intensity = std::fabs(l.multiplier);  // flag 8 lights also take the view's light factor (shader)
        core::Vec3 rgb = l.rgb();
        g.position[0] = position.x;
        g.position[1] = position.y;
        g.position[2] = position.z;
        g.position[3] = l.shadowParams[0];
        g.color[0] = rgb.x * intensity;
        g.color[1] = rgb.y * intensity;
        g.color[2] = rgb.z * intensity;
        g.color[3] = 1.0f;  // shadow distance fade: computed per frame by the engine, not decoded
        // Distance attenuation: full up to near, zero at far.
        f32 farR = std::max(l.nearRadius + 0.0001f, l.farRadius);
        g.info[0] = -1.0f / (farR - l.nearRadius);
        g.info[1] = farR / (farR - l.nearRadius);
        if (l.type == k3d::LightType::Spot) {
            f32 little = std::min(l.littleAlpha, l.bigAlpha - 0.001f);
            f32 cosLittle = std::cos(little), cosBig = std::cos(l.bigAlpha);
            g.info[2] = 1.0f / (cosLittle - cosBig);
            g.info[3] = -cosBig / (cosLittle - cosBig);
        }
        g.direction[0] = direction.x;
        g.direction[1] = direction.y;
        g.direction[2] = direction.z;
        g.direction[3] = l.shadowParams[1];
        g.normalAtt[0] = l.normalAttFactor;
        g.misc[0] = u32(l.type);
        g.misc[1] = l.flags;
        g.misc[3] = l.multiplier < 0 ? 1 : 0;
        return g;
    }

    // --- Viewer torch (temporary, not part of the engine; see docs/engine.md) ---------------
    // The player's torch lights from the game data: PC_SpotLight_Low.lig (normal) and
    // PC_SpotLight.lig (high beam), both projecting FlashLight_DA.tex, with the small omni fill
    // around the player, PC_SpotLight_FPS_Low.lig / PC_SpotLight_FPS.lig. Held at the camera.
    static constexpr u32 kTorchLights[2] = {0x00000652, 0x44D0529C};
    static constexpr u32 kTorchFills[2] = {0x00000654, 0x44D05523};
    static constexpr u32 kTorchCookie = 0x68047BBC;
    std::shared_ptr<const k3d::Light> torchLights[2], torchFills[2];
    id<MTLTexture> torchCookie;
    u32 torchMode = 0;  // 0 off, 1 normal, 2 high beam

    void loadTorch(k3d::Assets& assets) {
        for (int i = 0; i < 2; i++) {
            try {
                torchLights[i] = assets.light(kTorchLights[i]);
                torchFills[i] = assets.light(kTorchFills[i]);
            } catch (const core::LoadError&) {
                torchLights[i] = torchFills[i] = nullptr;
            }
        }
        torchCookie = rawTexture(kTorchCookie, assets);
    }

    // The torch's fill light around the player, or nothing when it's off.
    std::optional<GpuLight> torchFill(const Camera& cam) const {
        if (torchMode == 0 || !torchFills[torchMode - 1]) return std::nullopt;
        return makeLight(*torchFills[torchMode - 1], cam.position, cam.forward());
    }

    // The torch as an extra spot light, or nothing when it's off.
    std::optional<GpuLight> torchLight(const Camera& cam) const {
        if (torchMode == 0 || !torchLights[torchMode - 1]) return std::nullopt;
        const k3d::Light& l = *torchLights[torchMode - 1];
        const core::Vec3 forward = cam.forward(), right = cam.right();
        const core::Vec3 up = core::normalize(core::cross(right, forward));
        // A little to the right of and below the eye, like a torch held at the shoulder.
        const core::Vec3 pos = cam.position + right * 0.2f - up * 0.15f;
        GpuLight g = makeLight(l, pos, forward);
        // No torch shadow map. Like every torch light it has flag 8, so it's scaled by the world
        // light factor, which the RDP_FlashLight volumes set per area (with colour maps sampled
        // raw, that matches retail captures of the Front Swamp crypt).
        g.misc[1] &= ~k3d::LightFlags::kCastShadows;
        // The cookie is projected like a spot's shadow mask, over the cone.
        core::Mat4 view = core::Mat4::lookAt(pos, pos + forward, up);
        core::Mat4 proj = core::Mat4::perspective(2.0f * l.bigAlpha, 1.0f, 0.05f, std::max(l.farRadius, 0.1f));
        copyMatrix(proj * view, g.shadowViewProj);
        return g;
    }
    // -----------------------------------------------------------------------------------------

    // K3D_ShaftVisual (0x4C6190), spot part, in light space (axis +Y, apex at the origin): 20
    // planes through the apex at x = -1..1, 20 at z = -1..1, and 40 squares across the axis at
    // y = 0.025..1; 360 vertices, 200 triangles, each with its plane's normal.
    // Each slice also gets the modulation texture's coordinates: UV0 a fixed pattern over the
    // slice (planes: apex 0.5, 0; middle 0.125 and 0.375, 0.5; far end 0.25 and 0.75, 1; squares:
    // 0.5 -+ half their size) shifted by a random walk, and UV1 its scroll direction, cycling
    // through (2, 0), (-1, 2), (-1, -2). After each slice the walk moves by (r * 2 - 1) * 0.025 in
    // u and v, r two entries of the random table (core::randomTable) at its shared cursor. The
    // original builds the mesh once, at the renderer's start (0x484060); that nothing reads the
    // table before it, so the cursor is 0, is inferred (the other readers run in game).
    void buildShaftMesh() {
        constexpr int kFloats = 10;  // position, normal, UV0, UV1
        std::vector<f32> v;
        std::vector<u32> idx;
        core::RandomTable& rnd = core::randomTable();
        const f32 dirs[3][2] = {{2, 0}, {-1, 2}, {-1, -2}};
        f32 walkU = 0, walkV = 0;
        u32 dir = 0;
        auto add = [&](f32 x, f32 y, f32 z, f32 u, f32 uvV) {
            v.insert(v.end(), {x, y, z, 0, 0, 0, walkU + u, walkV + uvV, dirs[dir][0], dirs[dir][1]});
        };
        auto nextSlice = [&]() {
            dir = (dir + 1) % 3;
            walkU = (rnd.next() * 2.0f - 1.0f) * 0.025f + walkU;
            walkV = (rnd.next() * 2.0f - 1.0f) * 0.025f + walkV;
        };
        for (int plane = 0; plane < 2; plane++) {
            for (int i = 0; i < 20; i++) {
                const f32 t = f32(i) / 19.0f * 2.0f - 1.0f;
                const u32 b = u32(v.size() / kFloats);
                add(0, 0, 0, 0.5f, 0.0f);
                if (plane == 0) {
                    add(t * 0.5f, 0.5f, -0.5f, 0.125f, 0.5f), add(t * 0.5f, 0.5f, 0.5f, 0.375f, 0.5f);
                    add(t, 1, -1, 0.25f, 1.0f), add(t, 1, 1, 0.75f, 1.0f);
                } else {
                    add(-0.5f, 0.5f, t * 0.5f, 0.125f, 0.5f), add(0.5f, 0.5f, t * 0.5f, 0.375f, 0.5f);
                    add(-1, 1, t, 0.25f, 1.0f), add(1, 1, t, 0.75f, 1.0f);
                }
                idx.insert(idx.end(), {b, b + 1, b + 2, b + 1, b + 3, b + 2, b + 2, b + 3, b + 4});
                nextSlice();
            }
        }
        for (int i = 0; i < 40; i++) {
            const f32 a = f32(i + 1) * 0.025f, h = a * 0.5f;
            const u32 b = u32(v.size() / kFloats);
            add(-a, a, -a, 0.5f - h, 0.5f - h), add(a, a, -a, h + 0.5f, 0.5f - h);
            add(-a, a, a, 0.5f - h, h + 0.5f), add(a, a, a, h + 0.5f, h + 0.5f);
            idx.insert(idx.end(), {b, b + 1, b + 2, b + 2, b + 1, b + 3});
            nextSlice();
        }
        for (size_t t = 0; t < idx.size(); t += 3) {  // flat: one normal per slice
            core::Vec3 p[3];
            for (int k = 0; k < 3; k++)
                p[k] = {v[idx[t + k] * kFloats], v[idx[t + k] * kFloats + 1], v[idx[t + k] * kFloats + 2]};
            const core::Vec3 n = core::normalize(core::cross(p[1] - p[0], p[2] - p[0]));
            for (int k = 0; k < 3; k++) {
                f32* vn = &v[idx[t + k] * kFloats + 3];
                vn[0] = n.x, vn[1] = n.y, vn[2] = n.z;
            }
        }
        shaftVertices = [device newBufferWithBytes:v.data() length:v.size() * sizeof(f32) options:MTLResourceStorageModeShared];
        shaftIndices = [device newBufferWithBytes:idx.data() length:idx.size() * sizeof(u32) options:MTLResourceStorageModeShared];
        shaftIndexCount = u32(idx.size());
    }

    // The view's forward list for this frame (collectForwardLights): the torch, when it's on, then
    // the scene's lights with render mask 0x8000 whose bounding volume (0x506800: a spot's is the
    // box around its cone, not a sphere of its far radius) reaches the view frustum, in scene
    // order. That the collection culls lights by that volume and in that order is inferred; its
    // visibility traversal isn't traced.
    void collectForwardLights(const std::vector<GpuLight>& frameList, const std::vector<const k3d::Light*>& torch,
                              const Frustum& frustum) {
        viewForward.clear();
        viewForwardLights = &frameList;
        for (u32 k = 0; k < torch.size(); k++) {  // appended after the scene's lights; render mask 0xC000
            if (!(torch[k]->editableRenderMask & 0x8000)) continue;
            const GpuLight& g = frameList[lights.size() + k];
            const core::Vec3 pos{g.position[0], g.position[1], g.position[2]};
            const LightBounds b = torch[k]->type == k3d::LightType::Spot
                                      ? coneBounds(pos, {g.direction[0], g.direction[1], g.direction[2]}, torch[k]->farRadius,
                                                   torch[k]->bigAlpha)
                                      : sphereBounds(pos, torch[k]->farRadius);
            viewForward.push_back({u32(lights.size()) + k, b, torch[k]->lightMask});
        }
        for (u32 i = 0; i < lights.size() && i < lightRenderMask.size(); i++) {
            if (!(lightRenderMask[i] & 0x8000)) continue;
            if (i < lightHidden.size() && lightHidden[i]) continue;  // not collected: its sectors aren't reached
            const GpuLight& g = lights[i];
            const LightBounds& b = lightBounds[i];
            if (g.misc[0] == 7 || g.misc[0] == 8) continue;  // not forward lights (see pickForwardLights)
            if (g.misc[0] == 6) {
                if (!frustum.overlaps({g.position[0], g.position[1], g.position[2]}, boxReach(g))) continue;
            } else if (b.box ? !frustum.overlapsBox(b.min, b.max) : !frustum.overlaps(b.min, b.radius)) {
                continue;
            }
            viewForward.push_back({i, b, lightMaskOf[i]});
        }
    }

    // The forward lights of a draw (0x4CF280): the view's forward list in order, keeping the
    // lights that share a bit of the draw's light mask (the .vii's) and whose bounding volume
    // reaches its bounding sphere (the geometry's sphere, 0xB669F0; see LightBounds): the first
    // 3 omni, 6 spot and 2 box environment lights. Of the two environment lights, those without a
    // cubemap this frame are then dropped (0x4CEA10). The picker also takes infinite environment
    // lights (type 8) for those slots, and one of them replaces the others (0x4CEA10, BOX_ENV1
    // alone: BOX_ENV_INFINITE); no shipped infinite light is in the forward list and the PC cache
    // has no such variant, so the engine leaves them out (collectForwardLights).
    ForwardLights pickForwardLights(core::Vec3 center, f32 radius, u8 mask) const {
        ForwardLights fl;
        u32 omni[3], spot[6], envCount = 0, envKept = 0;
        u32 omniCount = 0, spotCount = 0;
        for (const ForwardCandidate& c : viewForward) {
            if (!(c.mask & mask)) continue;
            const u32 i = c.index;
            const GpuLight& g = (*viewForwardLights)[i];
            const core::Vec3 pos{g.position[0], g.position[1], g.position[2]};
            if (g.misc[0] == 6) {  // box environment light: the sphere against its outer box
                if (envCount == 2) continue;
                core::Mat4 toBox;
                std::copy(g.shadowViewProj, g.shadowViewProj + 16, toBox.m);
                const core::Vec3 q = toBox.transformPoint(center) - toBox.transformPoint(pos);
                const f32 a[3] = {std::fabs(q.x), std::fabs(q.y), std::fabs(q.z)};
                f32 outside = 0;
                for (int k = 0; k < 3; k++) outside += std::pow(std::max(a[k] - g.direction[k], 0.0f), 2.0f);
                if (outside > radius * radius) continue;
                envCount++;
                if (i < envCubeOf.size() && envCubeOf[i]) fl.env[envKept++] = i + 1;
                continue;
            }
            if (!reaches(c.bounds, center, radius)) continue;
            if (g.misc[0] == 4) {
                if (spotCount < 6) spot[spotCount++] = i;
            } else if (omniCount < 3) {
                omni[omniCount++] = i;
            }
        }
        for (u32 k = 0; k < omniCount; k++) fl.index[fl.omni++] = omni[k];
        for (u32 k = 0; k < spotCount; k++) fl.index[fl.omni + fl.spot++] = spot[k];
        return fl;
    }

    void setLights(const k3d::Scene& scene, k3d::Assets& assets) {
        lights.clear();
        shadowJobs.clear();
        envLights.clear();
        for (EnvCube& c : envPool) c.lastUsed = 0, c.serial++;  // every capture is stale
        lightRadius.clear();
        lightRenderMask.clear();
        lightMaskOf.clear();
        lightBounds.clear();
        lightSectors.clear();
        lightObjects.clear();
        shaftJobs.clear();
        shaftShapes.clear();
        shaftMods.clear();
        spotMasks.clear();
        spinningLights.clear();
        size_t skipped = 0, dark = 0;
        for (const k3d::SceneLight& sl : scene.lights) {
            const k3d::Light& l = *sl.light;
            // The collection (0x4A93C0) keeps a light for the deferred list with render mask 0x4000,
            // for the forward list with 0x8000, and only when it's bright enough (0x506EB0)
            const core::Vec3 rgb = l.rgb();
            if ((0.299f * rgb.x + 0.587f * rgb.y + 0.114f * rgb.z) * std::fabs(l.multiplier) < 1.0f / 255.0f ||
                !(l.editableRenderMask & 0xC000)) {
                dark++;
                continue;
            }
            auto recordMasks = [&]() {
                lightRenderMask.resize(lights.size(), 0);
                lightMaskOf.resize(lights.size(), 0);
                lightSectors.resize(lights.size());
                lightRenderMask.back() = l.editableRenderMask;
                lightMaskOf.back() = l.lightMask;
                lightSectors.back() = sl.sectors;
                lightObjects.resize(lights.size(), 0);
                lightObjects.back() = sl.objectKey;
                lightBounds.resize(lights.size());
                if (l.type == k3d::LightType::Spot) {
                    lightBounds.back() = coneBounds(sl.position, sl.direction, l.farRadius, l.bigAlpha);
                } else if (l.type == k3d::LightType::Omni) {
                    lightBounds.back() = sphereBounds(sl.position, l.farRadius);
                }
            };
            if (l.type >= k3d::LightType::BoxEnv && l.type <= k3d::LightType::InfiniteEnv) {
                addEnvLight(sl, assets);
                recordMasks();
                continue;
            }
            if (l.type != k3d::LightType::Omni && l.type != k3d::LightType::Spot) {
                skipped++;  // box and sun lights aren't drawn yet
                LOG_INFO("renderer: light %s (type %u) not drawn yet", assets.library().nameOf(sl.objectKey).c_str(),
                         unsigned(l.type));
                continue;
            }
            GpuLight g = makeLight(l, sl.position, sl.direction);
            const f32 farR = std::max(l.nearRadius + 0.0001f, l.farRadius);
            if (l.type == k3d::LightType::Spot && (l.flags & k3d::LightFlags::kCastShadows) && !std::getenv("ZD_NO_SHADOWS")) {
                auto axis = [&](int r) {
                    return core::normalize(core::Vec3{sl.transform.m[r * 4], sl.transform.m[r * 4 + 1], sl.transform.m[r * 4 + 2]});
                };
                // The shadow camera (0x49D6C0, 0x4B4290): the light's X, Z and Y axes (0x506E10), so it
                // looks down the light's Y axis with its Z axis up; a square frustum of 2 x bigAlpha
                // (0xB63BA0) from far / 100 to far (the raw +0x1C, not far').
                const f32 far = std::max(l.farRadius, 0.01f);
                core::Mat4 view = core::Mat4::lookAt(sl.position, sl.position + sl.direction, axis(2));
                core::Mat4 proj = core::Mat4::perspective(std::min(2.0f * l.bigAlpha, 3.0f), 1.0f, far * 0.01f, far);
                core::Mat4 vp = proj * view;
                copyMatrix(vp, g.shadowViewProj);
                ShadowJob sj;
                sj.viewProj = vp;
                sj.proj = proj;
                sj.position = sl.position;
                sj.light = u32(lights.size());
                sj.lodDist = l.shadowLodDist;
                sj.maxLevel = l.b92;
                sj.biasTexels = f32(l.bAD) / 64.0f * std::tan(l.bigAlpha);
                sj.zNear = far * 0.01f;
                sj.zFar = far;
                shadowJobs.push_back(sj);
                g.misc[2] = u32(shadowJobs.size());
                g.normalAtt[1] = 0.0f;  // the resolution, per frame
                // USE_SHADOW_MASK (0x4B5060): flag 0x400 and a first texture (+0xD4) project it
                // through the shadow term
                if ((l.flags & 0x400) && l.textures[0] && spotMasks.size() < kMaxSpotMasks) {
                    if (id<MTLTexture> mask = texture(l.textures[0], assets)) {
                        spotMasks.push_back(mask);
                        g.normalAtt[2] = f32(spotMasks.size());
                    }
                }
                // A deferred spot with shadows and a shaft (0x4AEF60 gate: flags 0x240)
                if ((l.flags & (k3d::LightFlags::kCastShadows | k3d::LightFlags::kLightShaft)) ==
                        (k3d::LightFlags::kCastShadows | k3d::LightFlags::kLightShaft) &&
                    (l.editableRenderMask & 0x4000)) {
                    ShaftJob j{};
                    // 0x5063D0: the light's X and Z axes x tan(1.05 bigAlpha) x 1.05 far, Y x 1.05 far
                    const f32 length = l.farRadius * 1.05f, width = std::tan(l.bigAlpha * 1.05f) * length;
                    const core::Vec3 axes[3] = {axis(0) * width, axis(1) * length, axis(2) * width};
                    core::Mat4 world = core::Mat4::identity();
                    for (int r = 0; r < 3; r++) world.m[r * 4] = axes[r].x, world.m[r * 4 + 1] = axes[r].y, world.m[r * 4 + 2] = axes[r].z;
                    world.m[12] = sl.position.x, world.m[13] = sl.position.y, world.m[14] = sl.position.z;
                    copyMatrix(world, j.world);
                    copyMatrix(vp, j.lightProj);
                    j.lightPos[0] = sl.position.x, j.lightPos[1] = sl.position.y, j.lightPos[2] = sl.position.z;
                    j.distFade[0] = -1.0f / (farR - l.nearRadius);
                    j.distFade[1] = farR / (farR - l.nearRadius);
                    // f4_Color: colour x luminance x |multiplier| x the shadow distance fade (+0x98, set
                    // per frame) x f_ShaftIntensity x 0.05; no world light factor
                    const core::Vec3 c = l.rgb();
                    const f32 k = (0.299f * c.x + 0.587f * c.y + 0.114f * c.z) * std::fabs(l.multiplier) * l.shaft[2] * 0.05f;
                    ShadowJob& s = shadowJobs.back();
                    s.shaftColor[0] = c.x * k, s.shaftColor[1] = c.y * k, s.shaftColor[2] = c.z * k;
                    s.shaftColor[3] = f32(l.color >> 24) / 255.0f * k;
                    s.shaft = i32(shaftJobs.size());
                    j.misc[0] = u32(shadowJobs.size() - 1);
                    // The shape texture (+0xD4, samp_Attenuation) picks the variant without NO_SHAPE,
                    // the modulation texture (+0xD8, samp_ShaftMod) the one without NO_MODUL
                    id<MTLTexture> shape = l.textures[0] ? texture(l.textures[0], assets) : nil;
                    id<MTLTexture> mod = l.textures[1] ? texture(l.textures[1], assets) : nil;
                    j.misc[1] = shape ? 1 : 0;
                    j.misc[2] = mod ? 1 : 0;
                    // f4_ModParam (0x4C8510): (clock x f_ShaftSpeedModulator (+0x2C), f_ShaftScaleModulator (+0x28) x 4)
                    j.modParam[0] = l.shaft[1];
                    j.modParam[1] = l.shaft[0] * 4.0f;
                    shaftShapes.push_back(shape);
                    shaftMods.push_back(mod);
                    shaftJobs.push_back(j);
                }
            }
            if (sl.spin && l.type == k3d::LightType::Spot) {
                SpinningLight sp;
                sp.light = u32(lights.size());
                sp.shadow = g.misc[2] ? i32(g.misc[2]) - 1 : -1;
                for (int r = 0; r < 3; r++)
                    sp.axes[r] = core::normalize({sl.transform.m[r * 4], sl.transform.m[r * 4 + 1], sl.transform.m[r * 4 + 2]});
                sp.spin = *sl.spin;
                sp.bigAlpha = l.bigAlpha;
                sp.farRadius = l.farRadius;
                spinningLights.push_back(sp);
                LOG_INFO("renderer: light %08X spins by %.4f %.4f %.4f rad every %.4f s (event track)", sl.ligKey,
                         sp.spin.step.x, sp.spin.step.y, sp.spin.step.z, sp.spin.period);
            }
            lights.push_back(g);
            lightRadius.resize(lights.size(), 0.0f);
            lightRadius.back() = farR;
            recordMasks();
        }
        lightRadius.resize(lights.size(), 0.0f);
        lightBounds.resize(lights.size());
        lightSectors.resize(lights.size());
        if (!lights.empty()) {
            lightBuffer = [device newBufferWithBytes:lights.data()
                                              length:lights.size() * sizeof(GpuLight)
                                             options:MTLResourceStorageModeShared];
        }
        shadowMaps = makeShadowMaps(u32(shadowJobs.size()));
        shadowsDirty = false;  // the first frame's updateShadowLevels picks the resolutions

        size_t deferred = 0, forward = 0, captured = 0;
        for (u32 m : lightRenderMask) deferred += (m & 0x4000) != 0, forward += (m & 0x8000) != 0;
        for (const EnvLight& e : envLights) captured += e.baked == nil;
        LOG_INFO("renderer: %zu lights (%zu deferred, %zu forward; %zu with shadow maps, %zu environment lights, %zu of "
                 "them captured at run time), %zu too dark or in neither list, %zu not drawn yet",
                 lights.size(), deferred, forward, shadowJobs.size(), envLights.size(), captured, dark, skipped);
    }

    // A DXT5 texture whose every block is zero: the PC build's LGT_vignette.PC.tdt.
    static bool isBlank(const k3d::TextureData& t) {
        if (t.levels.empty()) return true;
        for (u8 b : t.levels[0].pixels) {
            if (b != 0 && b != 0xAA) return false;  // 0xAA: the index bytes of an all-zero block
        }
        return true;
    }

    ViewSettings resolveSettings(const wor::RenderSettings& rs, k3d::Assets& assets) {
        ViewSettings v;
        for (int i = 0; i < 3; i++) {
            v.ambient[i] = f32((rs.ambient >> (8 * i)) & 0xFF) / 255.0f;
            v.fillColor[i] = f32((rs.color9C >> (8 * i)) & 0xFF) / 255.0f;
            v.rimColor[i] = f32((rs.rimColor >> (8 * i)) & 0xFF) / 255.0f;
        }
        v.lightFactor = rs.lightFactor;
        v.envIntensity = rs.envIntensity;
        // ReadExposure: the adapted luminance is clamped to t_LuminanceControl.xy. Eye adaptation
        // isn't done, so the measured luminance is taken as 1 before the clamp.
        const f32* lc = rs.hdr.luminanceControl;
        f32 adapted = std::clamp(1.0f, lc[0], std::max(lc[0], lc[1]));
        v.exposure = kMiddleGray / std::max(adapted, 1e-3f);
        // Post effects run when their bit in the settings' effect mask is set and they pass their
        // own tests (0x51FA10, 0x5201C0, 0x521F10).
        const wor::PostProcessSettings& pp = rs.post;
        v.effects = pp.effects;
        const bool grade = (pp.effects & 0x10) != 0, noiseOn = (pp.effects & 0x20) != 0;
        v.saturation = grade && std::fabs(1.0f - pp.saturation) > 1.0f / 255.0f ? pp.saturation : 1.0f;
        v.noise = noiseOn && pp.noise > 1.0f / 255.0f ? pp.noise : 0.0f;
        std::copy(pp.bloomThreshold, pp.bloomThreshold + 4, v.bloomThreshold);
        v.bloomWeight = pp.bloomWeight;
        v.bloomAlphaWeight = pp.bloomAlphaWeight;
        v.bloomAspect = pp.bloomAspect;
        v.chromaticAberration = pp.chromaticAberration;
        v.refractionFlags = pp.refractionFlags;
        ViewSettings::BloomExtra& b = v.bloomExtra;
        b.radius = pp.bloomRadius;
        b.feedback = pp.bloomFeedback != 0;
        b.feedbackFactor = pp.bloomBoosterA;
        b.depthFog = pp.depthFog;
        b.fogBloomRange = pp.fogBloomRange;
        b.fogColorLow = pp.fogColorLow;
        b.fogColorHigh = pp.fogColorHigh;
        b.fogSaturation = pp.fogSaturation;
        b.mergeScale = pp.bloomMergeScale;
        b.fogDensity = pp.fogDensity;
        b.fogDepth[0] = pp.fogDepth[0];
        b.fogDepth[1] = pp.fogDepth[1];
        b.fogStrength = pp.fogStrength;
        v.aa = rs.aa;
        v.camera = rs.camera;
        v.fog.on = (rs.fog.flags & 1) != 0;
        for (int k = 0; k < 3; k++) v.fog.color[k] = f32((rs.fog.color >> (8 * k)) & 0xFF) / 255.0f;
        v.fog.density = rs.fog.density;
        v.fog.maxFog = rs.fog.maxFog;
        v.fog.smog = (rs.fog.flags & 0x20) && !(rs.fog.flags & 0x40000000);
        v.fog.smogDensity = rs.fog.smogDensity;
        v.fog.smogPower = rs.fog.smogPower;
        v.fullscreenColor = pp.fullscreenColor;
        std::copy(pp.dofNear, pp.dofNear + 2, v.dof.nearRamp);
        std::copy(pp.dofFar, pp.dofFar + 2, v.dof.farRamp);
        v.dof.blurSpread = pp.dofBlurSpread;
        v.dof.border = pp.dofBorder;
        for (int i = 0; i < 4; i++) {
            if (pp.remapCurves[i]) v.remapCurves.exact[i] = assets.curve(pp.remapCurves[i]);
            v.remap |= grade && v.remapCurves.exact[i] != nullptr;
        }
        for (int k = 0; k < 4; k++) v.fullscreenRgba[k] = f32((pp.fullscreenColor >> (8 * k)) & 0xFF) / 255.0f;
        v.bloomExtra.fogFade = pp.depthFog ? 1.0f : 0.0f;  // set by the loader (end of 0x4D4180)
        if (pp.vignetteTexture) {
            u32 key = pp.vignetteTexture;
            auto t = assets.texture(key);
            if (t && isBlank(t->data) && options.restoreVignette) {
                key = kWiiUVignetteStandIn;
                LOG_INFO("renderer: vignette %s is blank; using %s instead (deviation, see docs/deviations.md)",
                         assets.library().nameOf(pp.vignetteTexture).c_str(), assets.library().nameOf(key).c_str());
            }
            v.vignette = texture(key, assets);
            v.vignetteStrength = pp.vignetteStrength;
            v.vignetteCenter = pp.vignetteCenter;
            v.vignetteWidth = pp.vignetteWidth;
        }
        return v;
    }

    void setViewSettings(const k3d::Scene& scene, k3d::Assets& assets) {
        sources.clear();
        size_t volumes = 0, scripted = 0;
        auto add = [&](const wor::RenderParams& rp) -> SettingsSource& {
            SettingsSource& src = sources.emplace_back();
            src.settings = resolveSettings(rp.settings, assets);
            src.priority = rp.settings.priority;
            src.layer = rp.settings.layer;
            src.groups = rp.settings.groups;
            return src;
        };
        // World modifiers (global) in world order, then the object volumes. Only those applied
        // at start: the rest wait for a script (MDF_ControlApplySet). The worlds' own settings
        // blocks aren't a source; the base is the engine's defaults.
        for (const k3d::SceneRenderParams& wm : scene.worldModifiers) {
            if (wm.params.applied) add(wm.params);
            else scripted++;
        }
        for (const k3d::SceneRenderParams& rp : scene.renderParams) {
            if (!rp.params.hasBox) continue;
            if (!rp.params.applied) {
                scripted++;
                continue;
            }
            SettingsSource& v = add(rp.params);
            v.volume = true;
            v.worldToLocal = rp.transform.inverse();
            std::copy(rp.params.boxNear, rp.params.boxNear + 3, v.nearBox);
            std::copy(rp.params.boxFar, rp.params.boxFar + 3, v.farBox);
            volumes++;
        }
        LOG_INFO("renderer: render settings from %zu world modifiers and %zu volumes (%zu more wait for scripts)",
                 sources.size() - volumes, volumes, scripted);
    }

    // The neutral block (mgr+0x4310, 0x6A8AB0): what an effect fades from or to when one side
    // of a blend doesn't have it on.
    static ViewSettings neutralSettings() {
        ViewSettings n;
        std::fill(n.bloomThreshold, n.bloomThreshold + 4, 1.0f);
        n.bloomWeight = n.bloomAlphaWeight = 0;
        n.bloomAspect = 1;
        n.bloomExtra.radius = 8;
        return n;
    }

    // 0x747600: a volume's weight at the camera. Per axis of the object's scaled space, 1 inside
    // the inner box falling to 0 at the outer box; the smallest of the three.
    static f32 volumeWeight(const SettingsSource& v, core::Vec3 p) {
        const core::Vec3 q = v.worldToLocal.transformPoint(p);
        const f32 a[3] = {std::fabs(q.x), std::fabs(q.y), std::fabs(q.z)};
        f32 w = 1;
        for (int i = 0; i < 3; i++) {
            const f32 range = v.farBox[i] - v.nearBox[i];
            const f32 s = range > 0 ? std::clamp((v.farBox[i] - a[i]) / range, 0.0f, 1.0f) : (a[i] <= v.farBox[i] ? 1.0f : 0.0f);
            w = std::min(w, s);
        }
        return w;
    }

    struct Weighted {
        const SettingsSource* src;
        f32 w;
    };

    // 0x6ACED0: the volumes of one group stacked by layer, highest first, each layer only
    // covering what the ones above left. Returns the coverage; the weights become shares.
    static f32 layerWeights(std::vector<Weighted>& vols) {
        std::stable_sort(vols.begin(), vols.end(), [](const Weighted& a, const Weighted& b) { return a.src->layer > b.src->layer; });
        f32 layerSum[256] = {};
        for (const Weighted& v : vols) layerSum[v.src->layer] += v.w;
        f32 acc = 0, rem = 1;
        int cur = -1;
        for (Weighted& v : vols) {
            if (cur == -1) {
                cur = v.src->layer;
            } else if (v.src->layer < cur) {
                acc += layerSum[cur] * rem;
                rem = std::max(0.0f, 1.0f - acc);
                cur = v.src->layer;
            }
            v.w *= rem;
        }
        f32 total = 0;
        for (const Weighted& v : vols) total += v.w;
        if (total > 0)
            for (Weighted& v : vols) v.w /= total;
        return std::min(total, 1.0f);
    }

    static f32 lerp(f32 a, f32 b, f32 t) { return a + (b - a) * t; }
    static u32 lerpBytes(u32 a, u32 b, f32 t) {
        u32 out = 0;
        for (int k = 0; k < 4; k++) {
            const f32 v = lerp(f32((a >> (8 * k)) & 0xFF), f32((b >> (8 * k)) & 0xFF), t);
            out |= u32(std::clamp(int(v + 0.5f), 0, 255)) << (8 * k);
        }
        return out;
    }

    // One group of `out` from `from` towards `to` by b (0x6A6940's per-group functions). An
    // effect that's off on one side fades from or to the neutral values, and stays on until
    // the blend is done.
    static void blendGroup(u32 group, const ViewSettings& from, const ViewSettings& to, f32 b, ViewSettings& out,
                           const ViewSettings& neutral) {
        auto side = [&](const ViewSettings& v, u32 bit) -> const ViewSettings& { return (v.effects & bit) ? v : neutral; };
        auto effect = [&](u32 bit) {
            const bool on = b >= 1.0f ? (to.effects & bit) != 0 : ((from.effects | to.effects) & bit) != 0;
            out.effects = on ? (out.effects | bit) : (out.effects & ~bit);
        };
        const f32 bs = std::clamp(b, 0.0f, 1.0f);
        switch (group) {
        case Group::kColours:  // 0x6AA330
            for (int i = 0; i < 3; i++) {
                out.ambient[i] = lerp(from.ambient[i], to.ambient[i], b);
                out.fillColor[i] = lerp(from.fillColor[i], to.fillColor[i], b);
                out.rimColor[i] = lerp(from.rimColor[i], to.rimColor[i], b);
            }
            out.lightFactor = lerp(from.lightFactor, to.lightFactor, b);
            out.envIntensity = lerp(from.envIntensity, to.envIntensity, b);
            break;
        case Group::kFog: {  // 0x6AB320: the switch OR'ed until done; values fade from 0 on the side that's off
            out.fog.on = b >= 1.0f ? to.fog.on : (from.fog.on || to.fog.on);
            for (int k = 0; k < 3; k++) out.fog.color[k] = lerp(from.fog.color[k], to.fog.color[k], b);
            out.fog.density = lerp(from.fog.on ? from.fog.density : 0.0f, to.fog.on ? to.fog.density : 0.0f, b);
            out.fog.maxFog = lerp(from.fog.on ? from.fog.maxFog : 0.0f, to.fog.on ? to.fog.maxFog : 0.0f, b);
            out.fog.smog = b >= 1.0f ? to.fog.smog : (from.fog.smog || to.fog.smog);
            out.fog.smogDensity = lerp(from.fog.smogDensity, to.fog.smogDensity, b);
            out.fog.smogPower = lerp(from.fog.smogPower, to.fog.smogPower, b);
            break;
        }
        case Group::kBloom: {  // 0x487A60: switches OR'ed, values lerped
            const ViewSettings &f = side(from, 0x1), &t = side(to, 0x1);
            for (int i = 0; i < 4; i++) out.bloomThreshold[i] = lerp(f.bloomThreshold[i], t.bloomThreshold[i], b);
            out.bloomWeight = lerp(f.bloomWeight, t.bloomWeight, b);
            out.bloomAlphaWeight = lerp(f.bloomAlphaWeight, t.bloomAlphaWeight, b);
            out.bloomAspect = lerp(f.bloomAspect, t.bloomAspect, b);
            const ViewSettings::BloomExtra &fe = f.bloomExtra, &te = t.bloomExtra;
            ViewSettings::BloomExtra& oe = out.bloomExtra;
            oe.radius = lerp(fe.radius, te.radius, b);
            oe.feedback = b >= 1.0f ? te.feedback : (fe.feedback || te.feedback);
            oe.feedbackFactor = lerp(fe.feedbackFactor, te.feedbackFactor, b);
            oe.depthFog = b >= 1.0f ? te.depthFog : (fe.depthFog || te.depthFog);
            oe.fogBloomRange = lerpBytes(fe.fogBloomRange, te.fogBloomRange, b);
            oe.fogColorLow = lerpBytes(fe.fogColorLow, te.fogColorLow, b);
            oe.fogColorHigh = lerpBytes(fe.fogColorHigh, te.fogColorHigh, b);
            oe.fogSaturation = lerp(fe.fogSaturation, te.fogSaturation, b);
            oe.mergeScale = lerp(fe.mergeScale, te.mergeScale, b);
            oe.fogDensity = lerp(fe.fogDensity, te.fogDensity, b);
            oe.fogDepth[0] = lerp(fe.fogDepth[0], te.fogDepth[0], b);
            oe.fogDepth[1] = lerp(fe.fogDepth[1], te.fogDepth[1], b);
            oe.fogStrength = lerp(fe.fogStrength, te.fogStrength, b);
            oe.fogFade = lerp(fe.fogFade, te.fogFade, b);
            effect(0x1);
            break;
        }
        case Group::kDof: {  // 0x6A8D70
            const ViewSettings &f = side(from, 0x4), &t = side(to, 0x4);
            for (int i = 0; i < 2; i++) {
                out.dof.nearRamp[i] = lerp(f.dof.nearRamp[i], t.dof.nearRamp[i], b);
                out.dof.farRamp[i] = lerp(f.dof.farRamp[i], t.dof.farRamp[i], b);
            }
            out.dof.blurSpread = lerp(f.dof.blurSpread, t.dof.blurSpread, b);
            out.dof.border = lerp(f.dof.border, t.dof.border, b);
            effect(0x4);
            break;
        }
        case Group::kGrade: {  // 0x487E20 + the LUT builder 0x51F140
            const ViewSettings &f = side(from, 0x10), &t = side(to, 0x10);
            out.saturation = lerp(f.saturation, t.saturation, b);
            out.remap = b >= 1.0f ? t.remap : (f.remap || t.remap);
            out.remapCurves = t.remapCurves;
            // 16 samples per channel: y = lerp(from_c(x), to_c(x), b), then the masters the
            // same way, stored as 8-bit texels.
            for (int c = 0; c < 3; c++) {
                for (int i = 0; i < 16; i++) {
                    const f32 x = f32(i) * 0.06666667f;
                    const f32 y = lerp(f.remapCurves.eval(c, x), t.remapCurves.eval(c, x), b);
                    f32 m = std::fabs(lerp(f.remapCurves.eval(3, y), t.remapCurves.eval(3, y), b));
                    m = std::clamp(m, 0.0f, 1.0f);
                    out.remapLut[i][c] = f32(int(m * 255.0f + 0.5f)) / 255.0f;
                }
            }
            effect(0x10);
            break;
        }
        case Group::kNoise: {  // 0x6A9110
            const ViewSettings &f = side(from, 0x20), &t = side(to, 0x20);
            out.noise = lerp(f.noise, t.noise, bs);
            effect(0x20);
            break;
        }
        case Group::kAntiAliasing:  // instant
            out.aa = to.aa;
            out.effects = to.aa.enabled ? (out.effects | 0x2) : (out.effects & ~0x2u);
            break;
        case Group::kCamera:  // instant: the ten fields +0xD4..+0xF8 copied
            out.camera = to.camera;
            break;
        case Group::kVignette: {  // 0x6A94F0; a blend of two different textures isn't done yet
            const ViewSettings &f = side(from, 0x4000), &t = side(to, 0x4000);
            out.vignette = t.vignette ? t.vignette : f.vignette;
            out.vignetteStrength = lerp(f.vignetteStrength, t.vignetteStrength, bs);
            out.vignetteCenter = lerp(f.vignetteCenter, t.vignetteCenter, bs);
            out.vignetteWidth = lerp(f.vignetteWidth, t.vignetteWidth, bs);
            effect(0x4000);
            break;
        }
        case Group::kFullscreenColor: {  // 0x487FB0: a side without it has the other's colour, alpha 0
            f32 fc[4], tc[4];
            std::copy(from.fullscreenRgba, from.fullscreenRgba + 4, fc);
            std::copy(to.fullscreenRgba, to.fullscreenRgba + 4, tc);
            if (!(from.effects & 0x8000)) std::copy(tc, tc + 3, fc), fc[3] = 0;
            if (!(to.effects & 0x8000)) std::copy(fc, fc + 3, tc), tc[3] = 0;
            for (int k = 0; k < 4; k++) out.fullscreenRgba[k] = lerp(fc[k], tc[k], b);
            effect(0x8000);
            break;
        }
        case Group::kChromatic: {  // 0x487DF0
            const ViewSettings &f = side(from, 0x10000), &t = side(to, 0x10000);
            out.chromaticAberration = lerp(f.chromaticAberration, t.chromaticAberration, b);
            effect(0x10000);
            break;
        }
        case Group::kRefraction:  // 0x6A4B10: the flags switch to the incoming side's at once
            out.refractionFlags = side(to, 0x8).refractionFlags;
            effect(0x8);
            break;
        default:
            break;
        }
    }

    // The volumes' composite for one group (0x6AC490): colours, bloom and the grade are the
    // share-weighted sums of the volumes (bloom and grade only from volumes that have them on);
    // any other group a volume claims comes out neutral and off.
    static void compositeGroup(u32 group, const std::vector<Weighted>& vols, ViewSettings& c) {
        switch (group) {
        case Group::kColours:
            std::fill(c.ambient, c.ambient + 3, 0.0f);
            std::fill(c.rimColor, c.rimColor + 3, 0.0f);
            std::fill(c.fillColor, c.fillColor + 3, 0.0f);
            c.lightFactor = c.envIntensity = 0;
            for (const Weighted& v : vols) {
                const ViewSettings& s = v.src->settings;
                for (int i = 0; i < 3; i++) {
                    c.ambient[i] += v.w * s.ambient[i];
                    c.fillColor[i] += v.w * s.fillColor[i];
                    c.rimColor[i] += v.w * s.rimColor[i];
                }
                c.lightFactor += v.w * s.lightFactor;
                c.envIntensity += v.w * s.envIntensity;
            }
            break;
        case Group::kFog:  // 0x6AADC0
            c.fog = {};
            std::fill(c.fog.color, c.fog.color + 3, 0.0f);
            c.fog.smog = false;
            c.fog.smogDensity = c.fog.smogPower = 0;
            for (const Weighted& v : vols) {
                const ViewSettings::Fog& f = v.src->settings.fog;
                c.fog.on |= f.on;
                c.fog.smog |= f.smog;
                c.fog.smogDensity += v.w * f.smogDensity;
                c.fog.smogPower += v.w * f.smogPower;
                for (int k = 0; k < 3; k++) c.fog.color[k] += v.w * f.color[k];
                if (f.on) {
                    c.fog.density += v.w * f.density;
                    c.fog.maxFog += v.w * f.maxFog;
                }
            }
            break;
        case Group::kBloom: {
            ViewSettings z;  // the composite starts from zeros (0x48A7A0)
            std::fill(z.bloomThreshold, z.bloomThreshold + 4, 0.0f);
            z.bloomWeight = z.bloomAlphaWeight = z.bloomAspect = 0;
            z.bloomExtra = {};
            z.bloomExtra.radius = z.bloomExtra.feedbackFactor = 0;
            z.bloomExtra.fogSaturation = z.bloomExtra.mergeScale = z.bloomExtra.fogDensity = z.bloomExtra.fogStrength = 0;
            z.bloomExtra.fogDepth[0] = z.bloomExtra.fogDepth[1] = 0;
            f32 range[3] = {}, low[3] = {}, high[3] = {};
            for (const Weighted& v : vols) {
                const ViewSettings& s = v.src->settings;
                if (!(s.effects & 0x1)) continue;
                z.effects |= 0x1;
                for (int i = 0; i < 4; i++) z.bloomThreshold[i] += v.w * s.bloomThreshold[i];
                z.bloomWeight += v.w * s.bloomWeight;
                z.bloomAlphaWeight += v.w * s.bloomAlphaWeight;
                z.bloomAspect += v.w * s.bloomAspect;
                const ViewSettings::BloomExtra& e = s.bloomExtra;
                ViewSettings::BloomExtra& o = z.bloomExtra;
                o.radius += v.w * e.radius;
                o.feedback |= e.feedback;
                o.feedbackFactor += v.w * e.feedbackFactor;
                o.depthFog |= e.depthFog;
                for (int k = 0; k < 3; k++) {
                    range[k] += v.w * f32((e.fogBloomRange >> (8 * k)) & 0xFF);
                    low[k] += v.w * f32((e.fogColorLow >> (8 * k)) & 0xFF);
                    high[k] += v.w * f32((e.fogColorHigh >> (8 * k)) & 0xFF);
                }
                o.fogSaturation += v.w * e.fogSaturation;
                o.mergeScale += v.w * e.mergeScale;
                o.fogDensity += v.w * e.fogDensity;
                o.fogDepth[0] += v.w * e.fogDepth[0];
                o.fogDepth[1] += v.w * e.fogDepth[1];
                o.fogStrength += v.w * e.fogStrength;
                o.fogFade += v.w * e.fogFade;
            }
            auto pack = [](const f32 v[3]) {
                u32 out = 0;
                for (int k = 0; k < 3; k++) out |= u32(std::clamp(int(v[k] + 0.5f), 0, 255)) << (8 * k);
                return out;
            };
            z.bloomExtra.fogBloomRange = pack(range);
            z.bloomExtra.fogColorLow = pack(low);
            z.bloomExtra.fogColorHigh = pack(high);
            std::copy(z.bloomThreshold, z.bloomThreshold + 4, c.bloomThreshold);
            c.bloomWeight = z.bloomWeight;
            c.bloomAlphaWeight = z.bloomAlphaWeight;
            c.bloomAspect = z.bloomAspect;
            c.bloomExtra = z.bloomExtra;
            c.effects = (c.effects & ~0x1u) | (z.effects & 0x1);
            break;
        }
        case Group::kGrade: {
            ViewSettings::RemapCurves r;
            r.sampled = true;
            f32 sat = 0;
            bool any = false;
            for (const Weighted& v : vols) {
                const ViewSettings& s = v.src->settings;
                if (!(s.effects & 0x10)) continue;
                any = true;
                sat += v.w * s.saturation;
                for (int k = 0; k < 4; k++)
                    for (int i = 0; i < 16; i++) r.samples[k][i] += v.w * s.remapCurves.eval(k, f32(i) / 15.0f);
            }
            c.remapCurves = r;
            c.saturation = sat;
            c.remap = any;
            c.effects = any ? (c.effects | 0x10) : (c.effects & ~0x10u);
            break;
        }
        default: {  // claimed with the neutral values, effect off
            static const u32 effectOf[][2] = {{Group::kDof, 0x4},        {Group::kNoise, 0x20},
                                              {Group::kVignette, 0x4000}, {Group::kFullscreenColor, 0x8000},
                                              {Group::kChromatic, 0x10000}, {Group::kRefraction, 0x8}};
            const ViewSettings n = neutralSettings();
            blendGroup(group, n, n, 1.0f, c, n);
            for (const auto& e : effectOf)
                if (e[0] == group) c.effects &= ~e[1];
            if (group == Group::kAntiAliasing) c.aa.enabled = false, c.effects &= ~0x2u;
            break;
        }
        }
    }

    // 0x6A6940 for one view: per parameter group, the highest-priority global source (world
    // modifiers, over the engine's defaults), with the volumes' composite blended over it by
    // its coverage when the composite's priority is at least as high. Timed cross-fades only
    // happen when scripts switch world modifiers, so there are none here.
    ViewSettings settingsAt(core::Vec3 p) const {
        static const u32 kGroups[] = {Group::kColours,  Group::kFog,     Group::kCamera,       Group::kBloom,
                                      Group::kDof,      Group::kGrade,   Group::kNoise,        Group::kAntiAliasing,
                                      Group::kVignette, Group::kFullscreenColor, Group::kChromatic, Group::kRefraction};
        const ViewSettings base;  // the engine's defaults (mgr+0x4A70), priority 0, every group
        const ViewSettings neutral = neutralSettings();

        std::vector<Weighted> active;
        for (const SettingsSource& src : sources) {
            if (!src.volume) continue;
            const f32 w = volumeWeight(src, p);
            if (w > 0) active.push_back({&src, w});
        }
        // The composite's priority: the highest of the volumes feeding colours, fog, bloom or grade.
        int compositePriority = -1;
        for (const Weighted& v : active) {
            if (v.src->groups & (Group::kColours | 0x4 | Group::kBloom | Group::kGrade))
                compositePriority = std::max(compositePriority, int(v.src->priority));
        }

        ViewSettings s = base;
        f32 coverage[32] = {};
        int winnerPriority[32] = {};
        for (u32 group : kGroups) {
            const int g = std::countr_zero(group);
            const ViewSettings* global = &base;
            int priority = 0;
            for (const SettingsSource& src : sources) {  // ties go to the later source
                if (!src.volume && (src.groups & group) && src.priority >= priority) {
                    global = &src.settings;
                    priority = src.priority;
                }
            }
            std::vector<Weighted> vols;
            for (const Weighted& v : active)
                if (v.src->groups & group) vols.push_back(v);
            f32 c = vols.empty() ? 0.0f : layerWeights(vols);
            if (c > 0 && compositePriority >= priority) {
                ViewSettings composite = neutral;
                compositeGroup(group, vols, composite);
                blendGroup(group, *global, composite, c, s, neutral);
                winnerPriority[g] = compositePriority;
            } else {
                blendGroup(group, *global, *global, 1.0f, s, neutral);
                winnerPriority[g] = priority;
                c = 0;
            }
            coverage[g] = c;
        }
        if (const char* f = std::getenv("ZD_FOG")) {  // debug: force fog "density,max"
            s.fog.on = true;
            std::sscanf(f, "%f,%f", &s.fog.density, &s.fog.maxFog);
        }
        if (const char* f = std::getenv("ZD_FORCE_REFRACTION")) {  // debug: refraction on, with these flags
            s.effects |= 0x8;
            s.refractionFlags = u32(std::strtoul(f, nullptr, 0));
        }
        if (std::getenv("ZD_LOG_VIEW")) {
            auto info = [&](u32 group) {
                const int g = std::countr_zero(group);
                return core::format("%d%s", winnerPriority[g], coverage[g] > 0 ? core::format(" (volumes %.2f)", coverage[g]).c_str() : "");
            };
            LOG_INFO("view settings: effects %05X; priorities colours %s, bloom %s, grade %s, noise %s, vignette %s, "
                     "chromatic %s, AA %s, refraction %s (flags %X); bloom threshold %.2f %.2f %.2f %.2f weight %.2f radius %.1f, depth fog %s "
                     "(bloom x%.2f); saturation %.2f; chromatic %.2f; light factor %.2f; fog %s (density %.0f, max %.2f), colour %.2f %.2f %.2f; smog %s (density %.1f, power %.2f); "
                     "camera %s: clip %.3f..%.0f, object distance %.0f, distance scale %.0f%%",
                     s.effects, info(Group::kColours).c_str(), info(Group::kBloom).c_str(), info(Group::kGrade).c_str(),
                     info(Group::kNoise).c_str(), info(Group::kVignette).c_str(), info(Group::kChromatic).c_str(),
                     info(Group::kAntiAliasing).c_str(), info(Group::kRefraction).c_str(), s.refractionFlags, s.bloomThreshold[0], s.bloomThreshold[1], s.bloomThreshold[2],
                     s.bloomThreshold[3], s.bloomWeight, s.bloomExtra.radius, s.bloomExtra.depthFog ? "on" : "off",
                     s.bloomExtra.mergeScale, s.saturation, s.chromaticAberration, s.lightFactor, s.fog.on ? "on" : "off",
                     s.fog.density, s.fog.maxFog, s.fog.color[0], s.fog.color[1], s.fog.color[2], s.fog.smog ? "on" : "off",
                     s.fog.smogDensity, s.fog.smogPower, info(Group::kCamera).c_str(), s.camera.near, s.camera.far,
                     s.camera.objectDistance, s.camera.distanceScale);
        }
        return s;
    }

    // The noise texture (0x51FD50): 32x32, from the engine's shared generator (DAT_00D91CC0) where it
    // stands, not reseeded. Its initial 42 has already gone into the random table (0xB75A30, at
    // start), so the texture starts at the 2,049th draw at the earliest. 0x51FF60 makes it the
    // first time the noise effect needs it, so in the game any draws in between (particles,
    // scripts) move it on too; the engine has no other user of the generator yet.
    void makeNoiseTexture() {
        std::vector<u32> px(32 * 32);
        core::Rand17& rnd = core::rand17();
        auto next = [&rnd]() { return rnd.step() % 0xFF; };
        for (u32& p : px) {
            u32 a = next(), b = next(), c = next(), d = next();
            // A8R8G8B8: a, d & a, a & c, a & b
            p = (a << 24) | ((d & a) << 16) | ((a & c) << 8) | (a & b);
        }
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                     width:32 height:32 mipmapped:NO];
        noiseTexture = [device newTextureWithDescriptor:d];
        [noiseTexture replaceRegion:MTLRegionMake2D(0, 0, 32, 32) mipmapLevel:0 withBytes:px.data() bytesPerRow:32 * 4];
    }

    // ZD_PICK=x,y (with --screenshot): every draw visible at that pixel after the frame, nearest
    // opaque surface and the transparent draws in front of it, in draw order.
    const big::Library* library = nullptr;
    MTLVertexDescriptor* gbufferVertexDescriptor;
    id<MTLRenderPipelineState> pickPipeline;
    void pick(const Camera& cam, u32 w, u32 h, u32 x, u32 y, const std::vector<DrawItem>& extra) {
        if (!pickPipeline) {
            NSError* error = nil;
            MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
            pd.vertexFunction = fn("rabbids/basic", "GM_vs_Main");
            pd.fragmentFunction = fn("editor/picking_Rendering", "PS_Picking");
            pd.vertexDescriptor = gbufferVertexDescriptor;
            pd.depthAttachmentPixelFormat = kDepthFormatMtl();
            pickPipeline = [device newRenderPipelineStateWithDescriptor:pd error:&error];
            if (!pickPipeline) {
                LOG_ERROR("pick pipeline: %s", error.localizedDescription.UTF8String);
                return;
            }
        }
        std::vector<std::pair<const DrawItem*, const char*>> all;
        auto add = [&](const std::vector<DrawItem>& list, const char* pass) {
            for (const DrawItem& d : list)
                if (lodShown(d) && sectorVisible(d)) all.push_back({&d, pass});
        };
        add(opaque, "opaque");
        add(mask, "alpha test");
        add(sfxOpaque, "SplashRabbids G-buffer");
        add(decals, "decal");
        add(skies, "sky");
        add(smogItems, "smog volume");
        add(blend, "forward");
        add(refractionItems, "refraction (perturbation texture)");
        add(extra, "mesh particle");
        id<MTLBuffer> hits = [device newBufferWithLength:std::max<size_t>(all.size(), 1) * sizeof(u32)
                                                 options:MTLResourceStorageModeShared];
        std::memset(hits.contents, 0, hits.length);
        FrameUniforms fu{};
        const core::Mat4 proj = core::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), clipNear, clipFar);
        copyMatrix(proj * cam.view(), fu.viewProj);
        setPassViewProj(proj, cam.view());
        id<MTLCommandBuffer> cb = [queue commandBuffer];
        MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
        p.depthAttachment.texture = depthRT;
        p.depthAttachment.loadAction = MTLLoadActionLoad;
        p.depthAttachment.storeAction = MTLStoreActionDontCare;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:p];
        MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
        dd.depthCompareFunction = MTLCompareFunctionLessEqual;  // the surface that wrote the depth passes too
        dd.depthWriteEnabled = NO;
        [enc setRenderPipelineState:pickPipeline];
        [enc setDepthStencilState:[device newDepthStencilStateWithDescriptor:dd]];
        [enc setCullMode:MTLCullModeNone];
        [enc setScissorRect:MTLScissorRect{x, y, 1, 1}];
        [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentBuffer:hits offset:0 atIndex:3];
        FrameStats unused;
        for (u32 i = 0; i < all.size(); i++) {
            const DrawItem& d = *all[i].first;
            DrawUniforms du = d.uniforms;
            worldViewProj(du.model, du.modelViewProj);
            [enc setVertexBytes:&du length:sizeof(DrawUniforms) atIndex:2];
            const u32 id = i * 2;  // bit 0: passes the depth test
            [enc setFragmentBytes:&id length:sizeof(id) atIndex:4];
            drawIndexed(enc, d, unused);
        }
        // The transparent draws again without the depth test: SplashRabbids vertex shaders can move
        // vertices (noise), so their depth may not match the plain transform
        dd.depthCompareFunction = MTLCompareFunctionAlways;
        [enc setDepthStencilState:[device newDepthStencilStateWithDescriptor:dd]];
        for (u32 i = 0; i < all.size(); i++) {
            const DrawItem& d = *all[i].first;
            if (d.material->alpha != k3d::AlphaMode::Blend && !d.material->sfx && !d.material->smog) continue;
            DrawUniforms du = d.uniforms;
            worldViewProj(du.model, du.modelViewProj);
            [enc setVertexBytes:&du length:sizeof(DrawUniforms) atIndex:2];
            const u32 id = i * 2 + 1;
            [enc setFragmentBytes:&id length:sizeof(id) atIndex:4];
            drawIndexed(enc, d, unused);
        }
        [enc endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        const u32* hit = static_cast<const u32*>(hits.contents);
        LOG_INFO("pick %u,%u:", x, y);
        // Particle quads covering the pixel (on the CPU, without the depth test)
        if (particleWorld) {
            std::vector<vfx::ParticleVertex> quads;
            std::vector<vfx::ParticleBatch> batches;
            const core::Vec3 forward = cam.forward(), right = cam.right();
            particleWorld->build(cam.position, right, core::cross(right, forward), forward, quads, batches);
            const core::Mat4 vp = proj * cam.view();
            const f32 px = (f32(x) + 0.5f) / f32(w) * 2 - 1, py = 1 - (f32(y) + 0.5f) / f32(h) * 2;
            auto toScreen = [&](const vfx::ParticleVertex& v, f32& sx, f32& sy) {
                const f32 X = v.position[0], Y = v.position[1], Z = v.position[2];
                const f32 cx = vp.at(0, 0) * X + vp.at(0, 1) * Y + vp.at(0, 2) * Z + vp.at(0, 3);
                const f32 cy = vp.at(1, 0) * X + vp.at(1, 1) * Y + vp.at(1, 2) * Z + vp.at(1, 3);
                const f32 cw = vp.at(3, 0) * X + vp.at(3, 1) * Y + vp.at(3, 2) * Z + vp.at(3, 3);
                if (cw <= 1e-4f) return false;
                sx = cx / cw, sy = cy / cw;
                return true;
            };
            auto inTri = [&](const f32* a, const f32* b, const f32* c) {
                auto e = [&](const f32* p0, const f32* p1) { return (p1[0] - p0[0]) * (py - p0[1]) - (p1[1] - p0[1]) * (px - p0[0]); };
                const f32 d0 = e(a, b), d1 = e(b, c), d2 = e(c, a);
                return (d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0);
            };
            for (const vfx::ParticleBatch& b : batches) {
                u32 covering = 0;
                for (u32 q = 0; q + 3 < b.vertexCount; q += 4) {
                    f32 c[4][2];
                    bool ok = true;
                    for (int k = 0; k < 4; k++) ok = ok && toScreen(quads[b.firstVertex + q + k], c[k][0], c[k][1]);
                    if (ok && (inTri(c[0], c[1], c[2]) || inTri(c[0], c[2], c[3]))) covering++;
                }
                if (covering && library)
                    LOG_INFO("  particles              %-40s %-36s %u quads, orientation %u, zList %u", library->nameOf(b.system->objectKey).c_str(),
                             library->nameOf(b.emitter->element.pamKey).c_str(), covering, b.emitter->def->orientation, b.system->zList);
            }
        }
        for (u32 i = 0; i < all.size(); i++) {
            if (!hit[i]) continue;
            const DrawItem& d = *all[i].first;
            const GpuMaterial& m = *d.material;
            std::string what = m.sfx ? core::format("SplashRabbids blend %u", m.sfx->p.blendMode)
                                     : core::format("alpha %d blend %u flags %03X", int(m.alpha), m.blendMode, m.forwardFlags);
            what += d.uniforms.lmScale[3] > 0 ? core::format(", lightmap x%.2f %.2f %.2f + %.2f %.2f %.2f", d.uniforms.lmScale[0],
                                                            d.uniforms.lmScale[1], d.uniforms.lmScale[2], d.uniforms.lmOffset[0],
                                                            d.uniforms.lmOffset[1], d.uniforms.lmOffset[2])
                  : d.uniforms.params[0] > 0 ? core::format(", SH %.2f %.2f %.2f", d.uniforms.sh[0], d.uniforms.sh[1], d.uniforms.sh[2])
                                             : std::string(", ambient only");
            if (d.cull) what += d.cull == 1 ? ", back faces culled" : ", back faces culled (mirrored)";
            if (d.spotShadow) what += d.spotShadow == 1 ? ", spot shadows: depth batch" : ", spot shadows: material";
            LOG_INFO("  %-22s %-40s %-36s layer %d, zList %u, %s, centre %.1f %.1f %.1f r %.1f%s", all[i].second,
                     library ? library->nameOf(d.objectKey).c_str() : "", library ? library->nameOf(d.mtaKey).c_str() : "",
                     d.layer, d.zList, what.c_str(), d.center.x, d.center.y, d.center.z, d.radius,
                     (hit[i] & 1) ? "" : " (behind the depth, or moved by its vertex shader)");
        }
    }

    void setScene(const k3d::Scene& scene, k3d::Assets& assets) {
        library = &assets.library();
        opaque.clear();
        mask.clear();
        decals.clear();
        blend.clear();
        sfxOpaque.clear();
        refractionItems.clear();
        shadowSolid.clear();
        shadowMasked.clear();
        shadowSfx.clear();
        skies.clear();
        smogItems.clear();
        sectorSystem = &scene.sectors;
        sectorLists.assign(1, k3d::SectorList{});
        objectSectors.clear();
        for (const k3d::SceneParticles& p : scene.particles) objectSectors[p.objectKey] = p.sectors;
        lodGroups.clear();
        for (const k3d::DrawInstance& inst : scene.instances) {
            if (inst.lodLevels.empty()) {
                addInstance(inst, inst.meshKey, inst.partMaterials, inst.partNoMaterial, -1, 0, assets);
                continue;
            }
            // A LOD set: every level's draws, one level shown per frame (updateLods)
            // The set's bounding volume is its first level's (0x4DBA70), the box around the mesh
            LodGroup g;
            auto first = assets.mesh(inst.lodLevels[0].meshKey);
            if (!first) continue;
            const core::Vec3 lo = first->render.boundsMin, hi = first->render.boundsMax;
            g.center = inst.transform.transformPoint((lo + hi) * 0.5f);
            g.halfDiagonal = core::length(inst.transform.transformPoint(hi - lo) - inst.transform.transformPoint({0, 0, 0})) * 0.5f;
            std::copy(inst.lod->distances, inst.lod->distances + 6, g.distances);
            for (int i = 0; i < 6; i++) g.levels[i] = inst.lodLevels[i].meshKey != 0;
            g.castsShadow = (inst.drawMask & 0x400000) != 0;
            const i32 id = i32(lodGroups.size());
            lodGroups.push_back(g);
            if (std::getenv("ZD_LIST_LODS")) {  // debug: every LOD set's instance
                std::string levels;
                for (int i = 0; i < 6; i++)
                    if (g.levels[i]) levels += core::format(" %d from %.1f (%s)", i, i ? g.distances[i] : 0.0f,
                                                            assets.library().nameOf(inst.lodLevels[i].meshKey).c_str());
                LOG_INFO("LOD %s (%s) at %.2f %.2f %.2f, half diagonal %.2f:%s", assets.library().nameOf(inst.objectKey).c_str(),
                         assets.library().nameOf(inst.meshKey).c_str(), g.center.x, g.center.y, g.center.z, g.halfDiagonal,
                         levels.c_str());
            }
            for (u8 i = 0; i < 6; i++) {
                const k3d::DrawInstance::LodLevel& level = inst.lodLevels[i];
                if (level.meshKey) addInstance(inst, level.meshKey, level.partMaterials, level.partNoMaterial, id, i, assets);
            }
        }
        probeCloud = scene.probeCloud;
        for (const DrawItem& d : smogItems)
            LOG_INFO("renderer: smog volume %s at %.1f %.1f %.1f, radius %.1f, mode %u, noise scale %.2f speed %.2f intensity %.2f",
                     assets.library().nameOf(d.objectKey).c_str(), d.center.x, d.center.y, d.center.z, d.radius,
                     d.material->smogMode, d.material->smogNoise[0], d.material->smogNoise[1], d.material->smogNoise[2]);
        setLights(scene, assets);
        size_t sfxForwardDraws = 0;
        size_t litBasic = 0;
        for (const DrawItem& d : blend) {
            if (d.material->sfx) sfxForwardDraws++;
            else if (litForward(d)) litBasic++;
        }
        loadTorch(assets);
        setViewSettings(scene, assets);
        setLensFlares(scene, assets);
        if (std::getenv("ZD_LIST_SHADOW_CASTERS")) {  // debug: the forward and SplashRabbids casters in each spot's frustum
            auto inFrustum = [](const core::Mat4& vp, core::Vec3 c) {
                const core::Vec3 p = vp.transformPoint(c);
                const f32 w = vp.at(3, 0) * c.x + vp.at(3, 1) * c.y + vp.at(3, 2) * c.z + vp.at(3, 3);
                return w > 0 && std::fabs(p.x / w) < 1 && std::fabs(p.y / w) < 1 && p.z / w > 0 && p.z / w < 1;
            };
            for (const ShadowJob& sj : shadowJobs) {
                auto report = [&](const DrawItem& d, const char* how) {
                    if (inFrustum(sj.viewProj, d.center))
                        LOG_INFO("shadow caster (%s) %s %s in the map of the light at %.2f %.2f %.2f", how,
                                 assets.library().nameOf(d.objectKey).c_str(), assets.library().nameOf(d.mtaKey).c_str(),
                                 sj.position.x, sj.position.y, sj.position.z);
                };
                for (const SfxCaster& c : shadowSfx) report(c.item, c.mode == 0 ? "SplashRabbids, own shader" : "SplashRabbids, mask");
                for (const DrawItem& d : shadowSolid)
                    if (d.spotShadow == 2 && (d.material->sfx || d.material->alpha == k3d::AlphaMode::Blend)) report(d, "forward, solid");
                for (const DrawItem& d : shadowMasked)
                    if (d.material->alpha == k3d::AlphaMode::Blend) report(d, "forward, mask");
            }
        }
        LOG_INFO("renderer: %zu meshes, %zu textures, %zu materials; draws: %zu opaque, %zu mask, %zu decal, %zu blend "
                 "(%zu SplashRabbids, %zu lit BasicRabbids), %zu SplashRabbids G-buffer, %zu sky, %zu refraction; spot shadow "
                 "casters: %zu solid (%zu depth batch), %zu alpha-tested, %zu SplashRabbids with their own shader or a "
                 "mask; %zu instances of LOD sets with several levels",
                 meshes.size(), textures.size(), materials.size(), opaque.size(), mask.size(), decals.size(), blend.size(),
                 sfxForwardDraws, litBasic, sfxOpaque.size(), skies.size(), refractionItems.size(), shadowSolid.size(),
                 size_t(std::count_if(shadowSolid.begin(), shadowSolid.end(), [](const DrawItem& d) { return d.spotShadow == 1; })),
                 shadowMasked.size(), shadowSfx.size(), lodGroups.size());
    }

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

    // 0x537810 for every LOD set's instance, from a camera: the first level i whose next level is
    // missing or whose next distance isn't exceeded by max(0, |camera - box centre| - half the box's
    // diagonal) x the vertical field of view (0x4A0980). The script-set offset (K3D_LodOffsetSet,
    // DAT_00d9717c) and the low-detail view flag (view +0x278 & 8) are 0 here. True when a level
    // that casts spot shadows changed.
    bool updateLods(core::Vec3 camera, f32 fovY) {
        bool changed = false;
        for (LodGroup& g : lodGroups) {
            const f32 measure = std::max(core::length(g.center - camera) - g.halfDiagonal, 0.0f) * fovY;
            u8 level = 0;
            while (level < 5 && g.levels[level + 1] && measure > g.distances[level + 1]) level++;
            changed |= level != g.current && g.castsShadow;
            g.current = level;
        }
        return changed;
    }

    bool lodShown(const DrawItem& d) const { return d.lodGroup < 0 || lodGroups[d.lodGroup].current == d.lodLevel; }
    f32 viewFovY = 1.05f;  // the main camera's vertical field of view (camera +0x84), for the LOD measure

    // One instance's draws: a mesh (a LOD set's level when lodGroup >= 0) with its parts' materials.
    void addInstance(const k3d::DrawInstance& inst, u32 meshKey, const std::vector<u32>& partMaterials,
                     const std::vector<u8>& partNoMaterial, i32 lodGroup, u8 lodLevel, k3d::Assets& assets) {
        {
            auto mesh = assets.mesh(meshKey);
            if (!mesh || mesh->render.vertices.empty()) return;
            const GpuMesh& gm = uploadMesh(meshKey, *mesh);
            const u32 sectors = sectorListIndex(inst.sectors);

            DrawUniforms du{};
            copyMatrix(inst.transform, du.model);
            du.features2[0] = mesh->render.hasColor ? 1 : 0;  // USE_RLI1
            std::copy(inst.instanceColor, inst.instanceColor + 4, du.instanceColor);
            std::copy(inst.extraParam, inst.extraParam + 3, du.extraParam);
            id<MTLTexture> lightmap = nil;
            if (inst.lightmapKey) {
                auto t = assets.texture(inst.lightmapKey);
                lightmap = t ? texture(inst.lightmapKey, assets) : nil;
                if (lightmap) {
                    std::copy(t->desc.colorScale, t->desc.colorScale + 3, du.lmScale);
                    std::copy(t->desc.colorOffset, t->desc.colorOffset + 3, du.lmOffset);
                    du.lmScale[3] = 1;
                }
            }
            if (inst.hasSh) {
                std::copy(inst.sh, inst.sh + 16, du.sh);
                du.params[0] = 1;
            }

            core::Vec3 localCenter = (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
            core::Vec3 center = inst.transform.transformPoint(localCenter);
            f32 radius = 0;  // the bounds' corners in the world, around the centre
            for (int c = 0; c < 8; c++) {
                const core::Vec3 corner{(c & 1) ? mesh->render.boundsMax.x : mesh->render.boundsMin.x,
                                        (c & 2) ? mesh->render.boundsMax.y : mesh->render.boundsMin.y,
                                        (c & 4) ? mesh->render.boundsMax.z : mesh->render.boundsMin.z};
                radius = std::max(radius, core::length(inst.transform.transformPoint(corner) - center));
            }
            // The geometry's bounding sphere (0xB66420, from the points: the box centre and the
            // farthest point), per mesh
            auto [bv, fresh] = bvRadii.try_emplace(meshKey, 0.0f);
            if (fresh) {
                f32 r2 = 0;
                for (const k3d::Vertex& v : mesh->render.vertices) {
                    const core::Vec3 d = core::Vec3{v.position[0], v.position[1], v.position[2]} - localCenter;
                    r2 = std::max(r2, core::dot(d, d));
                }
                bv->second = std::sqrt(r2);
            }
            // 0x5A8540: culled when the .vii's draw mask has 0x4 (the view collection's +0xA0,
            // 0x47F5E0: the .vii's mask with bit 0x8 flipped per mirrored axis, instanceFlags bits
            // 1, 2, 4) and the part isn't double-sided (.mta flag 0x80); 0x8 flips the direction
            const u8 maskCull = (inst.drawMask & 0x4) ? ((std::popcount(inst.instanceFlags & 7u) & 1) ? 2 : 1) : 0;
            for (size_t p = 0; p < gm.parts.size(); p++) {
                if (p < partNoMaterial.size() && partNoMaterial[p]) continue;  // an empty material slot: not drawn
                const u32 mtaKey = p < partMaterials.size() ? partMaterials[p] : 0;
                auto mta = mtaKey ? assets.material(mtaKey) : nullptr;
                bool batchQueued = false;
                for (int layer : drawnLayers(mtaKey, assets)) {
                    const GpuMaterial* mat = gpuMaterial(mtaKey, layer, assets);
                    DrawItem item{&gm, &gm.parts[p], mat, lightmap ? lightmap : white, du, center, radius, inst.objectKey, mtaKey, layer};
                    item.zList = inst.zList;
                    item.lightMask = inst.lightMask;
                    item.castsShadow = (inst.drawMask & 0x400000) != 0;
                    item.bvRadius = bv->second;
                    item.lodGroup = lodGroup;
                    item.lodLevel = lodLevel;
                    item.sectors = sectors;
                    if (!(mta && mta->doubleSided())) item.cull = maskCull;
                    // Spot shadow maps (pass 2, 0x5A6580), for instances whose .vii casts
                    // (0x400000, the collector 0x4A9850): a part in its mesh's depth batch is drawn
                    // once, material-less (no alpha test), culled by the draw mask alone (the double-
                    // sided flag is forced off); any other part only through a layer whose pass
                    // mask has 2, which the .mta's +0x18 bit 2 adds (0x499AA0). BasicRabbids,
                    // SplashRabbids and BasicOpaque have no pass 2 of their own; CrackDirt excludes it.
                    if (item.castsShadow) {
                        if (gm.parts[p].depthBatch) {
                            item.spotShadow = 1;
                            if (!batchQueued) {
                                DrawItem b = item;
                                b.cull = maskCull;
                                shadowSolid.push_back(b);
                                batchQueued = true;
                            }
                        } else if (mta && mta->castsSpotShadow() && !mat->smog && !mat->decal && !mat->sky) {
                            // The flag gives every layer the pass, forward ones included (0x499AA0);
                            // 0x5A8A00 picks the shader: a G-buffer SplashRabbids layer with alpha test
                            // or noise (pass mask 0x10000000, 0x5034B0) its own tech_ZOnly with
                            // SHADOW_MAP, any other layer shadowMap.fx tech_ShadowMapDB, with USE_MASK
                            // when the layer has a shadow mask (alpha test and a diffuse)
                            item.spotShadow = 2;
                            const k3d::SplashParams* sp = mat->sfx ? &mat->sfx->p : nullptr;
                            const bool noise = sp && (sp->noiseIntensity[0] != 0 || sp->noiseIntensity[1] != 0 ||
                                                      sp->noiseIntensity[2] != 0);
                            if (sp && sp->blendMode == 0 && ((sp->flags & k3d::SplashFlags::kAlphaTest) || noise)) {
                                shadowSfx.push_back({item, 0});
                            } else if (sp && mat->shadowMask) {
                                shadowSfx.push_back({item, 1});
                            } else {
                                (mat->shadowMask ? shadowMasked : shadowSolid).push_back(item);
                            }
                        }
                    }
                    if (mat->smog) {
                        smogItems.push_back(item);
                        continue;
                    }
                    if (mat->sfx) {  // SplashRabbids: tech_GBuffer for blend mode 0, else forward
                        (mat->sfx->p.blendMode == 0 ? sfxOpaque : blend).push_back(item);
                        continue;
                    }
                    if (mat->decal) {
                        decals.push_back(item);
                        continue;
                    }
                    if (mat->sky) {
                        skies.push_back(item);
                        continue;
                    }
                    switch (mat->alpha) {
                        case k3d::AlphaMode::Opaque: opaque.push_back(item); break;
                        case k3d::AlphaMode::Mask: mask.push_back(item); break;
                        case k3d::AlphaMode::Blend: blend.push_back(item); break;
                    }
                }
                // The part's K3D_material_Refraction layers: the refraction list (pass bit 0x10)
                for (const GpuMaterial* mat : refractionLayers(mtaKey, assets)) {
                    DrawItem item{&gm, &gm.parts[p], mat, white, du, center, radius, inst.objectKey, mtaKey, 0};
                    item.zList = inst.zList;
                    item.lodGroup = lodGroup;
                    item.lodLevel = lodLevel;
                    item.bvRadius = bv->second;
                    item.sectors = sectors;
                    if (!(mta && mta->doubleSided())) item.cull = maskCull;
                    refractionItems.push_back(item);
                }
            }
        }
    }

    id<MTLTexture> makeTarget(MTLPixelFormat format, u32 w, u32 h) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                     width:w height:h mipmapped:NO];
        d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        d.storageMode = MTLStorageModePrivate;
        return [device newTextureWithDescriptor:d];
    }

    void ensureTargets(u32 w, u32 h) {
        if (w == targetWidth && h == targetHeight) return;
        albedoRT = makeTarget(kAlbedoFormat, w, h);
        normalRT = makeTarget(kNormalFormat, w, h);
        precompRT = makeTarget(kPrecompFormat, w, h);
        lightParamsRT = makeTarget(kLightParamsFormat, w, h);
        depthRT = makeTarget(MTLPixelFormat(kDepthFormat), w, h);
        hdrRT = makeTarget(kHdrFormat, w, h);
        copyRT = makeTarget(kHdrFormat, w, h);
        smogRT = makeTarget(MTLPixelFormatRGBA16Float, w, h);
        shaftRT = makeTarget(MTLPixelFormatRGB10A2Unorm, std::max(w / 4, 1u), std::max(h / 4, 1u));
        shaftTempRT = makeTarget(MTLPixelFormatRGBA8Unorm, std::max(w / 4, 1u), std::max(h / 4, 1u));
        sceneDepthRT = makeTarget(MTLPixelFormat(kDepthFormat), w, h);
        sceneRT = makeTarget(kHdrFormat, w, h);
        aaRT = makeTarget(kHdrFormat, w, h);
        postRT = makeTarget(kHdrFormat, w, h);
        const u32 hw = std::max(w / 2, 1u), hh = std::max(h / 2, 1u);
        halfRT = makeTarget(kPackedFormat, hw, hh);
        dofRT = makeTarget(kLdrFormat, hw, hh);
        dofTempRT = makeTarget(kLdrFormat, hw, hh);
        bloomWidth = std::max(hw / 2, 1u);
        bloomHeight = std::max(hh / 2, 1u);
        bloomRT[0] = makeTarget(kPackedFormat, bloomWidth, bloomHeight);
        bloomRT[1] = makeTarget(kLdrFormat, bloomWidth, bloomHeight);
        bloomRT[2] = makeTarget(kLdrFormat, bloomWidth, bloomHeight);
        lensRT = makeTarget(kHdrFormat, std::max(w / 2, 1u), std::max(h / 2, 1u));
        perturbationRT = makeTarget(kLdrFormat, w, h);
        targetWidth = w;
        targetHeight = h;
    }

    // A SplashRabbids draw's constants: the material's, this frame's clocks, the instance's.
    // A forward BasicRabbids draw with vertex lights (DIFFUSE_LIGHTING or SPECULAR_LIGHTING).
    static bool litForward(const DrawItem& d) {
        namespace F = k3d::BasicRabbidsFlags;
        return d.material->forwardFlags & (F::kDiffuseLighting | F::kSpecularLighting);
    }

    // A forward BasicRabbids draw's lights and cube maps; the key builder masks BOX_ENV0/1 out
    // without the flag.
    static void setForwardLights(DrawUniforms& u, const ForwardLights& fl, bool boxEnv) {
        std::copy(fl.index, fl.index + 12, u.forwardLights);
        u.forwardCounts[0] = fl.omni;
        u.forwardCounts[1] = fl.spot;
        u.forwardCounts[2] = boxEnv ? fl.env[0] : 0;
        u.forwardCounts[3] = boxEnv ? fl.env[1] : 0;
    }

    SfxUniforms sfxUniforms(const SfxMaterial& m, const DrawUniforms& du, const ForwardLights& fl, bool viewFog) const {
        SfxUniforms u{};
        std::copy(du.model, du.model + 16, u.model);
        worldViewProj(du.model, u.modelViewProj);
        std::copy(m.curvesNow, m.curvesNow + 4, u.curves);
        std::copy(m.anim, m.anim + 4, u.anim);
        std::copy(m.noiseSpeed, m.noiseSpeed + 4, u.noiseSpeed);
        std::copy(m.noiseIntensity, m.noiseIntensity + 4, u.noiseIntensity);
        std::copy(m.noiseScale, m.noiseScale + 4, u.noiseScale);
        std::copy(m.animLines, m.animLines + 4, u.animLines);
        std::copy(m.fades, m.fades + 4, u.fades);
        std::copy(&m.curveTables[0][0], &m.curveTables[0][0] + 48, &u.curveTables[0][0]);
        std::copy(&m.uvMat[0][0], &m.uvMat[0][0] + 24, &u.uvMat[0][0]);
        // A planar mapper with the world gizmo (0x5A51E0 case 3) takes the draw's world matrix
        // (0x5A7E40 passes the render instance to 0x5A49D0), so its UVs follow world space.
        for (int i = 0; i < 3; i++)
            if (m.p.uv[i].planarWorld()) k3d::planarWorldGizmo(du.model, &u.uvMat[2 * i][0]);
        std::copy(&m.params[0][0], &m.params[0][0] + 8, &u.params[0][0]);
        std::copy(m.color, m.color + 4, u.color);
        std::copy(m.refractParam, m.refractParam + 4, u.refractParam);
        std::copy(du.instanceColor, du.instanceColor + 4, u.instanceColor);
        const bool gbuffer = m.p.blendMode == 0;
        u.features[0] = m.features;
        // USE_FOG: the material allows it and the view has fog on (0x4C96C0)
        if (!gbuffer && viewFog && (m.p.flags & k3d::SplashFlags::kFog)) u.features[0] |= Sfx::kFog;
        // The fog colour follows the draw's blend state (0x5AFA10: its bits 26-28, set by the 5th
        // argument of 0x5AAFE0): 1 (black) for the additive states 0x27 / 0x28, 0 (the settings'
        // colour) for blend state 0, which a refracting draw uses even in blend mode 3 (0x5017C0)
        if ((m.p.blendMode == 3 || m.p.blendMode == 4) && !m.refraction) u.features[0] |= Sfx::kFogToBlack;
        // Precomputed lighting only for the G-buffer and lit forward draws (USE_SH is masked out
        // of unlit ones).
        if (gbuffer || m.lit) {
            u.features[1] = du.params[0] > 0 ? 1 : 0;
            std::copy(du.sh, du.sh + 16, u.sh);
            std::copy(du.lmScale, du.lmScale + 4, u.lmScale);
            std::copy(du.lmOffset, du.lmOffset + 4, u.lmOffset);
        }
        u.features[2] = du.features2[0] & 1;  // the mesh has vertex colours
        std::copy(fl.index, fl.index + 12, u.lights);
        u.lightCounts[0] = fl.omni, u.lightCounts[1] = fl.spot, u.lightCounts[2] = fl.env[0], u.lightCounts[3] = fl.env[1];
        return u;
    }

    // Binds a SplashRabbids draw's constants and textures. `copy` is what samp_BackBufferCopy
    // reads (the copy target, or the scene for tech_BackBufferCopy).
    void bindSfx(id<MTLRenderCommandEncoder> enc, const SfxMaterial& m, const SfxUniforms& u, id<MTLTexture> lightmap,
                 id<MTLTexture> copy) {
        [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:2];
        id<MTLTexture> tex[7] = {m.diffuse, m.normal, m.encoded, m.refract1, m.refract2, copy ? copy : white, lightmap ? lightmap : white};
        for (int i = 0; i < 7; i++) [enc setFragmentTexture:tex[i] atIndex:i];
        for (int k = 0; k < 2; k++) [enc setFragmentTexture:forwardEnvMap(u.lightCounts[2 + k]) atIndex:8 + k];
    }

    // A forward draw's BOX_ENV0/1 cubemap: its environment light's this frame (light index + 1).
    id<MTLTexture> forwardEnvMap(u32 lightPlusOne) const {
        if (lightPlusOne == 0 || lightPlusOne > envCubeOf.size() || !envCubeOf[lightPlusOne - 1]) return blackCube;
        return envCubeOf[lightPlusOne - 1];
    }

    // D3D culls clockwise triangles (the back faces); Metal's front face is clockwise by default,
    // so culling "front" keeps the outward faces
    static void setCull(id<MTLRenderCommandEncoder> enc, const DrawItem& d) {
        [enc setCullMode:d.cull == 0 ? MTLCullModeNone : d.cull == 1 ? MTLCullModeFront : MTLCullModeBack];
    }

    // The view the draws go to, as projection x view in double: each draw's position transform is
    // its model matrix combined with it on the CPU, as the game's VS_Object_param.m_matWorldViewProj
    // (CommonReg.fxh GET_INSTANCE_POS*), so the vertex shader never works with world coordinates
    // hundreds of metres out. Transforming to the world first and then by the view-projection on
    // the GPU loses about a centimetre of depth at 13 m (the near plane is 0.03), enough for a
    // decal a few millimetres off its wall to fight with the surfaces around it as the camera moves.
    f64 passViewProj[16] = {};

    void setPassViewProj(const core::Mat4& proj, const core::Mat4& view) {
        for (int c = 0; c < 4; c++)
            for (int r = 0; r < 4; r++) {
                f64 sum = 0;
                for (int k = 0; k < 4; k++) sum += f64(proj.at(r, k)) * f64(view.at(k, c));
                passViewProj[c * 4 + r] = sum;
            }
    }

    // m_matWorldViewProj for a model matrix (column-major, like core::Mat4 and MSL's float4x4)
    void worldViewProj(const f32 model[16], f32 out[16]) const {
        for (int c = 0; c < 4; c++)
            for (int r = 0; r < 4; r++) {
                f64 sum = 0;
                for (int k = 0; k < 4; k++) sum += passViewProj[k * 4 + r] * f64(model[c * 4 + k]);
                out[c * 4 + r] = f32(sum);
            }
    }

    // The inverse of the view's projection x view, from the same double matrix as the draws, so
    // positions rebuilt from the depth buffer (the deferred lights) agree with it.
    void passInverseViewProj(f32 out[16]) const {
        f64 a[4][8];
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 8; c++) a[r][c] = c < 4 ? passViewProj[c * 4 + r] : (c - 4 == r ? 1.0 : 0.0);
        for (int c = 0; c < 4; c++) {  // Gauss-Jordan with partial pivoting
            int pivot = c;
            for (int r = c + 1; r < 4; r++)
                if (std::fabs(a[r][c]) > std::fabs(a[pivot][c])) pivot = r;
            std::swap(a[c], a[pivot]);
            const f64 inv = a[c][c] != 0 ? 1.0 / a[c][c] : 0.0;
            for (int k = 0; k < 8; k++) a[c][k] *= inv;
            for (int r = 0; r < 4; r++) {
                if (r == c) continue;
                const f64 f = a[r][c];
                for (int k = 0; k < 8; k++) a[r][k] -= f * a[c][k];
            }
        }
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++) out[c * 4 + r] = f32(a[r][c + 4]);
    }

    void drawIndexed(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats) {
        setCull(enc, d);
        [enc setVertexBuffer:d.mesh->vertices offset:0 atIndex:0];
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                        indexCount:d.part->indexCount
                         indexType:MTLIndexTypeUInt32
                       indexBuffer:d.mesh->indices
                 indexBufferOffset:d.part->firstIndex * sizeof(u32)];
        stats.drawCalls++;
    }

    // Draws the items, skipping those whose bounding sphere is outside the frustum (if any).
    void drawItems(id<MTLRenderCommandEncoder> enc, const std::vector<DrawItem>& items, FrameStats& stats,
                   bool bindTextures, const Frustum* frustum = nullptr) {
        for (const DrawItem& d : items) {
            if (frustum && !visible(*frustum, d)) continue;
            drawItem(enc, d, stats, bindTextures);
        }
    }

    // Whether a draw can reach the view. Only BasicRabbids and CrackDirt draws are culled: a
    // SplashRabbids vertex shader can move vertices off the mesh (noise, sprites). In an
    // environment light's capture, draws beyond its distance aren't drawn either (depthCull).
    bool visible(const Frustum& frustum, const DrawItem& d) const {
        if (!lodShown(d)) return false;
        if (!sectorVisible(d)) return false;  // every item, SplashRabbids included, goes through its sectors
        if (depthCull.distance > 0 && core::dot(d.center - depthCull.origin, depthCull.axis) - d.radius > depthCull.distance)
            return false;
        if (!frustumCulling || d.material->sfx) return true;
        return frustum.overlaps(d.center, d.radius * 1.001f + 0.01f);
    }

    void drawItem(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats, bool bindTextures) {
        setCull(enc, d);
        {
            [enc setVertexBuffer:d.mesh->vertices offset:0 atIndex:0];
            DrawUniforms u = d.uniforms;
            worldViewProj(u.model, u.modelViewProj);
            u.uvScale[0] = u.uvScale[1] = 1;
            if (bindTextures) {
                const GpuMaterial& m = *d.material;
                u.params[1] = m.alphaThreshold;
                u.params[2] = m.uv1Params ? 1.0f : 0.0f;
                std::copy(m.diffuseMultiplier, m.diffuseMultiplier + 4, u.diffuseMultiplier);
                std::copy(m.rimParams, m.rimParams + 4, u.rimParams);
                std::copy(m.features, m.features + 4, u.features);
                // deviations.md #2: the PC G-buffer ignores normal maps; its forward pass doesn't
                if (!options.normalMaps && m.alpha != k3d::AlphaMode::Blend) u.features[3] = 0;
                u.forward[0] = m.forwardFlags;
                u.forward[1] = m.alpha == k3d::AlphaMode::Blend && (m.blendMode == 3 || m.blendMode == 4);  // fog to black
                u.features2[0] |= m.features2[0];
                for (int i = 1; i < 4; i++) u.features2[i] = m.features2[i];
                if (m.decal) {
                    u.uvScale[0] = m.uvScale[0];
                    u.uvScale[1] = m.uvScale[1];
                    std::copy(m.decalDiffuse, m.decalDiffuse + 4, u.decalDiffuse);
                    std::copy(m.decalSpecular, m.decalSpecular + 4, u.decalSpecular);
                    std::copy(m.decalAlpha, m.decalAlpha + 4, u.decalAlpha);
                    // f4_FadeNearFar_Env (0x4EFF50)
                    f32 farD = m.fadeFar, nearD = m.fadeNear;
                    if (farD - 0.001f - nearD < 0) nearD = farD - 0.001f;
                    u.decalFade[0] = -1.0f / (farD * farD - nearD * nearD);
                    u.decalFade[1] = -(u.decalFade[0] * farD * farD);
                }
                [enc setFragmentBytes:&u length:sizeof(DrawUniforms) atIndex:2];
                [enc setFragmentTexture:d.material->diffuse atIndex:0];
                [enc setFragmentTexture:d.lightmap atIndex:1];
                [enc setFragmentTexture:d.material->uv1Params ? d.material->uv1Params : white atIndex:2];
                [enc setFragmentTexture:d.material->rgbao ? d.material->rgbao : white atIndex:3];
                [enc setFragmentTexture:d.material->normalMap ? d.material->normalMap : white atIndex:4];
            }
            [enc setVertexBytes:&u length:sizeof(DrawUniforms) atIndex:2];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:d.part->indexCount
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:d.mesh->indices
                     indexBufferOffset:d.part->firstIndex * sizeof(u32)];
            stats.drawCalls++;
        }
    }

    // 0x4BAC30: the scene downscaled by 4, the brightpass, then 8 log-blur passes: four
    // directions at 6 texels, then the same four reversed at a third of the length.
    template <typename QuadPass>
    // Slot 17 (0x51C090): the scene downscaled to half size, then to quarter size, with
    // tech_Downscale2x2 (a bilinear tap: a 2x2 box), packed like the RGB10A2 scene buffer.
    void encodeDownscale(QuadPass& quadPass, id<MTLTexture> source) {
        BloomPassUniforms p{};
        p.params[0] = 1.0f / kMaxRgb10a2Range;
        quadPass(halfRT, downscale, source, &p, nil, "post: downscale 1/2");
        p.params[0] = 1.0f;
        quadPass(bloomRT[0], downscale, halfRT, &p, nil, "post: downscale 1/4");
    }

    // DOF (slot 2, 0x51CDA0) at half size: FirstPass (blur amount from view depth into alpha),
    // BorderPass (spreads near blur), one BlurPass.
    template <typename QuadPass>
    void encodeDof(QuadPass& quadPass, const ViewSettings& vs) {
        const ViewSettings::Dof& d = vs.dof;
        const f32 hw = f32(halfRT.width);
        BloomPassUniforms p{};
        // f4_DOFParams: near = saturate((d - F8) / (F8 - F4)), far = saturate((d - F104) / (F104 - F100))
        const f32 nearD = d.nearRamp[1] - d.nearRamp[0], farD = d.farRamp[1] - d.farRamp[0];
        p.params[0] = 1.0f / nearD;
        p.params[1] = -d.nearRamp[1] / nearD;
        p.params[2] = 1.0f / farD;
        p.params[3] = -d.farRamp[1] / farD;
        quadPass(dofRT, dofFirst, halfRT, &p, postDepth, "post: DOF");
        // f4_DOFBorderParams = (F10C/W, F10C/W, -F10C/2W, -F10C/2W), taps at +/-xw and +/-zy
        p = {};
        p.params[0] = d.border / hw;
        p.params[1] = -0.5f * d.border / hw;
        p.params[2] = -0.5f * d.border / hw;
        p.params[3] = d.border / hw;
        quadPass(dofTempRT, dofBorder, dofRT, &p, nil, "post: DOF");
        // f4_LogBlurParams = (-F108/640, -F108/240), four taps at +/-0.25 of it (fixed UV units)
        p = {};
        p.params[0] = 0.25f * -d.blurSpread / 640.0f;
        p.params[1] = 0.25f * -d.blurSpread / 240.0f;
        quadPass(dofRT, dofBlur, dofTempRT, &p, nil, "post: DOF");
    }

    template <typename QuadPass>
    void encodeBloom(QuadPass& quadPass, const ViewSettings& vs) {
        const ViewSettings::BloomExtra& be = vs.bloomExtra;
        const f32 dx = 1.0f / f32(bloomWidth), dy = 1.0f / f32(bloomHeight);
        BloomPassUniforms p{};
        p.params[0] = dx;
        p.params[1] = dy;
        // Feedback (+0x14) blends the brightpass into last frame's bloom with BLENDFACTOR +0x5C,
        // but the target is cleared first, so on PC it only scales the brightpass (not on the
        // first frame it's on).
        p.params[2] = 1.0f;
        if (be.feedback && bloomFeedbackPrev) p.params[2] = f32(int(be.feedbackFactor * 255.5f + 0.5f) & 0xFF) / 255.0f;
        bloomFeedbackPrev = be.feedback;
        std::copy(vs.bloomThreshold, vs.bloomThreshold + 4, p.threshold);
        quadPass(bloomRT[1], bloomBrightpass, bloomRT[0], &p, nil, "post: bloom");

        const f32 weight = vs.bloomWeight, alphaWeight = vs.bloomAlphaWeight, r = be.radius;
        f32 ax = vs.bloomAspect, ay = 1.0f;  // +0x58 over 1 shortens y instead
        if (ax > 1.0f) {
            ay = 1.0f / ax;
            ax = 1.0f;
        }
        const f32 dirs[4][2] = {{-1.0f, -1.5f}, {-1.5f, 1.0f}, {1.5f, -1.0f}, {1.0f, 1.5f}};
        const f32 weights[4] = {weight * 0.5f, weight * 2.0f * 0.33333334f, weight * 3.0f * 0.25f,
                                weight * 12.0f * 0.06666667f};
        int src = 1;
        for (int i = 0; i < 8; i++) {
            const int k = i % 4;
            const f32 s = i < 4 ? 1.0f : -0.33f;
            p = {};
            p.params[0] = dirs[k][0] * dx * r * ax * s;
            p.params[1] = dirs[k][1] * dy * r * ay * s;
            p.params[2] = weights[k];
            p.params[3] = weights[k] * alphaWeight * (i < 4 ? 0.5f : 1.0f);
            const int dst = src == 1 ? 2 : 1;
            quadPass(bloomRT[dst], bloomBlur, bloomRT[src], &p, nil, "post: bloom");
            src = dst;
        }
        bloomResult = src;
    }

    id<MTLTexture> rawTexture(u32 texKey, k3d::Assets& assets) {
        auto it = rawTextures.find(texKey);
        if (it == rawTextures.end()) {
            id<MTLTexture> tex = nil;
            if (auto t = assets.texture(texKey)) tex = uploadTexture(t->data, false);
            it = rawTextures.emplace(texKey, tex).first;
        }
        return it->second;
    }

    // deviations.md #3: the dirt texture read as stored, blurred and made neutral where it's
    // faint, once (cs_restore_lens_dirt); PS_LensFlare_Render stretches it.
    id<MTLTexture> restoredDirt(u32 texKey, k3d::Assets& assets) {
        if (auto it = restoredDirts.find(texKey); it != restoredDirts.end()) return it->second;
        id<MTLTexture> raw = rawTexture(texKey, assets), restored = nil;
        if (raw) {
            MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                         width:raw.width
                                                                                        height:raw.height
                                                                                     mipmapped:NO];
            d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
            d.storageMode = MTLStorageModePrivate;
            restored = [device newTextureWithDescriptor:d];
            id<MTLCommandBuffer> cb = [queue commandBuffer];
            id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
            ce.label = @"lens dirt restore";
            [ce setComputePipelineState:dirtRestorePass];
            [ce setTexture:raw atIndex:0];
            [ce setTexture:restored atIndex:1];
            [ce setSamplerState:clampSampler atIndex:0];
            [ce dispatchThreads:MTLSizeMake(raw.width, raw.height, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
            [ce endEncoding];
            [cb commit];  // the queue runs it before any frame that samples it
        }
        restoredDirts.emplace(texKey, restored);
        return restored;
    }

    void setLensFlares(const k3d::Scene& scene, k3d::Assets& assets) {
        flares.clear();
        flareSectors.clear();
        for (const k3d::SceneLensFlare& sf : scene.lensFlares) {
            flareSectors.push_back(sf.sectors);
            GpuLensFlare g;
            g.flare = sf.flare;
            g.position = sf.position;
            for (int i = 0; i < 8; i++) {
                core::Vec3 c{(i & 1) ? sf.flare->boxMax[0] : sf.flare->boxMin[0], (i & 2) ? sf.flare->boxMax[1] : sf.flare->boxMin[1],
                             (i & 4) ? sf.flare->boxMax[2] : sf.flare->boxMin[2]};
                core::Vec3 w = sf.transform.transformPoint(c);
                g.box[i][0] = w.x, g.box[i][1] = w.y, g.box[i][2] = w.z, g.box[i][3] = 1;
            }
            for (const k3d::LensFlare::Element& e : sf.flare->elements) {
                g.sprites.push_back(e.texture ? texture(e.texture, assets) : nil);
                id<MTLTexture> dirt = nil;
                if (e.dirt) dirt = options.restoreLensDirt ? restoredDirt(e.dirt, assets) : texture(e.dirt, assets);
                g.dirts.push_back(dirt);
            }
            flares.push_back(std::move(g));
        }
        flareVisibility = [device newBufferWithLength:std::max<size_t>(flares.size(), 1) * sizeof(f32)
                                              options:MTLResourceStorageModeShared];
        flareHits = [device newBufferWithLength:std::max<size_t>(flares.size(), 1) * sizeof(u32)
                                        options:MTLResourceStorageModePrivate];
        flareFirstFrame = true;
        LOG_INFO("renderer: %zu lens flares", flares.size());
    }

    // 0xC13C60 for every flare, into the half-size lens flare buffer. Returns false when
    // nothing was drawn.
    bool encodeLensFlares(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const core::Mat4& vp, const Camera& cam,
                          u32 w, u32 h) {
        if (flares.empty()) return false;
        const f32 screenAspect = f32(w) / f32(std::max(h, 1u));
        const f32 tanHalfFov = std::tan(cam.fovY * 0.5f);
        const core::Vec3 forward = cam.forward();
        // A flare is an item of its object's sectors: one the view doesn't collect isn't queried,
        // eased or drawn (its volume isn't traced: its position is tested)
        std::vector<u8> seen(flares.size(), 1);
        for (size_t fi = 0; fi < flares.size() && fi < flareSectors.size(); fi++)
            seen[fi] = sectorView.accepts(flareSectors[fi], flares[fi].position, 0.0f);

        // The occlusion query (0xC13AC0, tech_LensFlare_OcclQuery): each flare's box drawn
        // against the scene's depth; any pixel passing makes the flare visible.
        id<MTLBlitCommandEncoder> be = beginBlit(cb, "lens flare query reset");
        [be fillBuffer:flareHits range:NSMakeRange(0, flareHits.length) value:0];
        [be endEncoding];
        MTLRenderPassDescriptor* qp = [MTLRenderPassDescriptor renderPassDescriptor];
        qp.depthAttachment.texture = depthRT;
        qp.depthAttachment.loadAction = MTLLoadActionLoad;
        qp.depthAttachment.storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> qe = beginPass(cb, qp, "lens flare queries");
        [qe setRenderPipelineState:flareQueryPass];
        [qe setDepthStencilState:depthDecal];  // less-equal, no depth writes
        [qe setCullMode:MTLCullModeNone];
        [qe setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [qe setFragmentBuffer:flareHits offset:0 atIndex:3];
        for (size_t fi = 0; fi < flares.size(); fi++) {
            if (!seen[fi]) continue;
            FlareQueryUniforms q{};
            std::copy(&flares[fi].box[0][0], &flares[fi].box[0][0] + 32, &q.box[0][0]);
            q.flare = u32(fi);
            [qe setVertexBytes:&q length:sizeof(q) atIndex:2];
            [qe setFragmentBytes:&q length:sizeof(q) atIndex:2];
            [qe drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:36];
        }
        [qe endEncoding];

        // Each flare's visibility: the query result times the distance fades, eased over
        // frames by the smoothing factor (0xC13C60). It stays on the GPU.
        id<MTLComputeCommandEncoder> ce = beginCompute(cb, "lens flare visibility");
        [ce setComputePipelineState:flareVisibilityPass];
        [ce setBuffer:flareVisibility offset:0 atIndex:3];
        [ce setBuffer:flareHits offset:0 atIndex:4];
        for (size_t fi = 0; fi < flares.size(); fi++) {
            if (!seen[fi]) continue;
            const k3d::LensFlare& f = *flares[fi].flare;
            const f32 camDist = core::length(cam.position - flares[fi].position);
            f32 fade = 1;
            if (f.flags & 2) fade = std::clamp((camDist - f.fadeIn[0]) / (f.fadeIn[1] - f.fadeIn[0]), 0.0f, 1.0f);
            if (f.flags & 4) fade *= 1 - std::clamp((camDist - f.fadeOut[0]) / (f.fadeOut[1] - f.fadeOut[0]), 0.0f, 1.0f);
            FlareVisibilityUniforms v{};
            v.fade = fade;
            v.smoothing = f.smoothing;
            v.intensity = f.intensity;
            v.first = flareFirstFrame ? 1 : 0;
            v.flare = u32(fi);
            [ce setBytes:&v length:sizeof(v) atIndex:2];
            [ce dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
        }
        [ce endEncoding];
        flareFirstFrame = false;

        MTLRenderPassDescriptor* d = [MTLRenderPassDescriptor renderPassDescriptor];
        d.colorAttachments[0].texture = lensRT;
        d.colorAttachments[0].loadAction = MTLLoadActionClear;
        d.colorAttachments[0].storeAction = MTLStoreActionStore;
        d.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        id<MTLRenderCommandEncoder> e = beginPass(cb, d, "lens flares");
        [e setRenderPipelineState:flarePass];
        [e setVertexBuffer:flareVisibility offset:0 atIndex:3];
        [e setFragmentSamplerState:clampSampler atIndex:0];
        int drawn = 0;
        for (size_t fi = 0; fi < flares.size(); fi++) {
            if (!seen[fi]) continue;
            const GpuLensFlare& g = flares[fi];
            const k3d::LensFlare& f = *g.flare;
            const core::Vec3 p = g.position;
            const f32 clip[4] = {vp.at(0, 0) * p.x + vp.at(0, 1) * p.y + vp.at(0, 2) * p.z + vp.at(0, 3),
                                 vp.at(1, 0) * p.x + vp.at(1, 1) * p.y + vp.at(1, 2) * p.z + vp.at(1, 3), 0,
                                 vp.at(3, 0) * p.x + vp.at(3, 1) * p.y + vp.at(3, 2) * p.z + vp.at(3, 3)};
            if (clip[3] <= 1e-4f) continue;
            const f32 lx = clip[0] / clip[3] * 0.5f + 0.5f, ly = clip[1] / clip[3] * 0.5f + 0.5f;
            const f32 cx = 0.5f - lx, cy = 0.5f - ly;
            const f32 dist = std::sqrt(cx * cx + cy * cy);  // from the screen centre
            const bool inFront = core::dot(p - cam.position, forward) > 0;
            for (size_t i = 0; i < f.elements.size(); i++) {
                const k3d::LensFlare::Element& el = f.elements[i];
                if (!g.sprites[i]) continue;
                auto lerpBy = [&](const f32 v[2], u32 flag) { return (el.flags & flag) ? (1 - dist) * v[0] + v[1] * dist : v[0]; };
                f32 size = lerpBy(el.size, 2);
                const f32 alpha = lerpBy(el.alpha, 8);
                const f32 aspect = lerpBy(el.aspect, 4);
                const f32 ex = el.position * cx + 0.5f, ey = el.position * cy + 0.5f;
                if (el.flags & 0x20) size /= clip[3] * tanHalfFov;
                f32 angle = el.rotation * 0.017453292f;
                bool flip = false;
                if (el.flags & 1) {  // turned to face the light
                    const f32 dx = 0.5f - ex, dy = 0.5f - ey;
                    const f32 r = std::sqrt(dx * dx + dy * dy);
                    f32 a = r > 0 ? std::acos(std::clamp(std::fabs(dx) / r, 0.0f, 1.0f)) : 0.0f;
                    if (ex < 0.5f) a = -a, flip = true;
                    if (ey < 0.5f) a = -a;
                    angle += a;
                }
                const f32 edge = inFront ? std::clamp(el.edgeFade * (1 - dist * 1.4142135f), 0.0f, 1.0f) : 0.0f;
                // The original skips elements whose alpha (with the visibility) is under 1/255;
                // the visibility is applied on the GPU here.
                const f32 a = alpha * edge;
                if (a < 1.0f / 255.0f) continue;
                FlareElementUniforms u{};
                u.centerHalf[0] = ex, u.centerHalf[1] = ey;
                u.centerHalf[2] = size * aspect * 0.5f, u.centerHalf[3] = size * 0.5f;
                u.rotation[0] = std::cos(angle), u.rotation[1] = std::sin(angle), u.rotation[2] = flip ? 1.0f : 0.0f;
                u.rotation[3] = screenAspect;
                // 0.25 because the lens buffer is merged in packed RGB10A2 units like the bloom
                const f32 k = el.intensity * 0.25f / 255.0f;
                u.color[0] = f32(el.color & 0xFF) * k;
                u.color[1] = f32((el.color >> 8) & 0xFF) * k;
                u.color[2] = f32((el.color >> 16) & 0xFF) * k;
                u.color[3] = a;
                if (g.dirts[i]) {
                    u.dirt[0] = 1;
                    u.dirt[1] = options.restoreLensDirt ? 1.0f : 0.0f;
                    u.dirt[2] = kLensDirtRestore * options.lensDirtStrength;
                }
                u.flare = u32(fi);
                [e setVertexBytes:&u length:sizeof(u) atIndex:2];
                [e setFragmentBytes:&u length:sizeof(u) atIndex:2];
                [e setFragmentTexture:g.sprites[i] atIndex:1];
                [e setFragmentTexture:g.dirts[i] ? g.dirts[i] : white atIndex:2];
                [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
                drawn++;
            }
        }
        [e endEncoding];
        return drawn > 0;
    }

    // One frame of the engine clocks: TIME's dt is clamped to 1/6 s (0x469930, DAT_00D30204),
    // then the global time and the UV clock (0x5A58B0) advance, and each SplashRabbids material
    // runs its per-frame update (0x503580).
    void advance(f32 dt) {
        dt = std::clamp(dt, 0.0f, kMaxFrameTime);
        frameDt = dt;
        globalTime += dt;
        uvClock += dt;
        for (const auto& m : sfxMaterials) updateSfx(*m, dt);
    }
    static constexpr f32 kMaxFrameTime = 0.16666667f;

    // The transparency pass (0x4809E0). The transparent list is sorted (0x4A9F40, keys from
    // 0x4D10D0: (depth bits >> 3) | (ZList << 29), radix-sorted): by the .vii's (or the .par's)
    // ZList, then back to front by the view depth of the bounding centre. A part's layers share a
    // centre, so the stable sort keeps them in layer order. A refracting SplashRabbids draw
    // (render flag 0x4000000) first copies the scene under itself into the copy target with
    // tech_BackBufferCopy (depth tested and written), then draws reading that copy with blend
    // state 0. The copy target is cleared once per frame and kept between objects. Particle
    // batches sort with the rest by their system's position.
    void encodeForward(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Camera& cam, const Frustum& frustum,
                       id<MTLBuffer> frameLights, const std::vector<DrawItem>& meshBlend,
                       const std::vector<ParticleDraw>& particleDraws, id<MTLBuffer> particleVertices, FrameStats& stats) {
        struct Entry {
            const DrawItem* item;
            const ParticleDraw* particles;
            u8 zList;
            f32 depth;  // view depth of the bounding centre
        };
        const core::Vec3 forward = cam.forward();
        auto viewDepth = [&](core::Vec3 p) { return core::dot(p - cam.position, forward); };
        postDepth = depthRT;  // until a forward draw may write depth
        std::vector<Entry> entries;
        entries.reserve(blend.size() + particleDraws.size());
        bool anySfx = !particleDraws.empty();
        const std::vector<DrawItem>* lists[2] = {&blend, &meshBlend};
        for (const std::vector<DrawItem>* list : lists) {
            for (const DrawItem& d : *list) {
                if (!visible(frustum, d)) continue;
                entries.push_back({&d, nullptr, d.zList, viewDepth(d.center)});
                anySfx |= d.material->sfx != nullptr;
            }
        }
        for (const ParticleDraw& p : particleDraws)
            entries.push_back({nullptr, &p, p.batch->system->zList, viewDepth(p.batch->center)});
        std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
            return a.zList != b.zList ? a.zList < b.zList : a.depth > b.depth;
        });
        if (entries.empty() && !shaftsThisFrame) return;
        if (anySfx) {  // GBufferZRead's depth, before any forward draw writes depth
            id<MTLBlitCommandEncoder> be = beginBlit(cb, "forward: opaque depth copy");
            [be copyFromTexture:depthRT toTexture:sceneDepthRT];
            postDepth = sceneDepthRT;
            [be endEncoding];
        }
        const bool viewFog = fu.worldFogRange[1] > 0;
        bool copyCleared = false;
        id<MTLRenderCommandEncoder> enc = nil;
        auto begin = [&](id<MTLTexture> target, MTLLoadAction load) {
            MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
            p.colorAttachments[0].texture = target;
            p.colorAttachments[0].loadAction = load;
            p.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
            p.colorAttachments[0].storeAction = MTLStoreActionStore;
            p.depthAttachment.texture = depthRT;
            p.depthAttachment.loadAction = MTLLoadActionLoad;
            p.depthAttachment.storeAction = MTLStoreActionStore;  // the post chain reads depth
            enc = beginPass(cb, p, target == hdrRT ? "forward" : "forward: refraction copy");
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
            [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
            [enc setVertexBuffer:frameLights offset:0 atIndex:3];
            [enc setFragmentSamplerState:sampler atIndex:0];
            [enc setFragmentSamplerState:clampSampler atIndex:1];  // samp_BackBufferCopy (mgr+0x141C, bilinear)
            [enc setFragmentTexture:sceneDepthRT atIndex:7];
        };
        begin(hdrRT, MTLLoadActionLoad);
        for (const Entry& en : entries) {
            if (en.item && !en.item->material->sfx) {  // BasicRabbids forward
                [enc setDepthStencilState:depthDecal];  // the list's default (0x4C96C0): LESSEQUAL, no depth writes
                [enc setRenderPipelineState:forwardBasic[en.item->material->blendMode]];
                DrawItem d = *en.item;
                if (litForward(d))
                    setForwardLights(d.uniforms, pickForwardLights(d.center, d.bvRadius > 0 ? d.bvRadius : d.radius, d.lightMask),
                                     d.material->forwardFlags & k3d::BasicRabbidsFlags::kBoxEnv);
                for (int k = 0; k < 2; k++) [enc setFragmentTexture:forwardEnvMap(d.uniforms.forwardCounts[2 + k]) atIndex:8 + k];  // BOX_ENV0/1
                drawItem(enc, d, stats, true);
                continue;
            }
            if (en.item ? noSfx : noParticles) continue;
            const SfxMaterial& m = en.item ? *en.item->material->sfx : *en.particles->material->sfx;
            ForwardLights fl;
            if (m.lit && en.item)
                fl = pickForwardLights(en.item->center, en.item->bvRadius > 0 ? en.item->bvRadius : en.item->radius, en.item->lightMask);
            if (m.lit && en.particles) fl = pickForwardLights(en.particles->batch->center, en.particles->gpu->radius, 0xFF);  // the system's mask isn't traced
            const SfxUniforms u = en.item ? sfxUniforms(m, en.item->uniforms, fl, viewFog)
                                          : sfxUniforms(m, en.particles->gpu->uniforms, fl, viewFog);
            id<MTLTexture> lightmap = en.item ? en.item->lightmap : nil;
            auto draw = [&]() {
                if (en.item) {
                    drawIndexed(enc, *en.item, stats);
                } else {
                    drawParticles(enc, *en.particles, particleVertices, stats);
                }
            };
            if (m.refraction) {
                // tech_BackBufferCopy into the copy target, then the object over the scene.
                [enc endEncoding];
                begin(copyRT, copyCleared ? MTLLoadActionLoad : MTLLoadActionClear);
                copyCleared = true;
                [enc setRenderPipelineState:en.item ? sfxCopy : psfxCopy];
                [enc setDepthStencilState:depthLessEqualWrite];
                bindSfx(enc, m, u, lightmap, hdrRT);
                draw();
                [enc endEncoding];
                begin(hdrRT, MTLLoadActionLoad);
                if (m.onlyRefract) {
                    [enc setRenderPipelineState:en.item ? sfxOnlyRefract : psfxOnlyRefract];
                } else {
                    [enc setRenderPipelineState:en.item ? sfxForward[0] : psfxForward[0]];
                }
                [enc setDepthStencilState:depthDecal];
                bindSfx(enc, m, u, lightmap, copyRT);
                draw();
                continue;
            }
            const u32 b = std::min(m.p.blendMode, 4u);
            [enc setRenderPipelineState:en.item ? sfxForward[b] : psfxForward[b]];
            [enc setDepthStencilState:depthDecal];  // the list's default: LESSEQUAL, no depth writes
            bindSfx(enc, m, u, lightmap, nil);
            draw();
        }
        // The shafts' render instance, appended after the sort so it draws last (0x4C8DC0)
        if (shaftsThisFrame) {
            [enc setRenderPipelineState:shaftComposite];
            [enc setDepthStencilState:depthAlways];
            [enc setFragmentTexture:shaftRT atIndex:0];
            [enc setFragmentSamplerState:clampSampler atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        }
        [enc endEncoding];
    }

    // Refraction (slot 3). Its test (0x51F110) passes when the view's refraction list (view80+0x1244,
    // pass bit 0x10: the visible draws with a K3D_material_Refraction layer) isn't empty. Its draw
    // (0x51EEB0) clears RefractionPerturbationTex (A8R8G8B8, the view's size) to (127, 127, 0, 0),
    // the colour 0x00007F7F with bytes swapped to D3D's order (0xB605F0), and draws the list into it
    // over the scene's depth (view+0xA5AC) with the list renderer view+0x2F08 (ctor 0x4C9A90, pass
    // mask 0x10, begin 0x4C9B60): blend state 0, no alpha test, depth LESSEQUAL with writes (DS
    // (4,0), view+0x163C, for draws with the .vii z-test bit), each part culled as usual
    // (0x5A8540). The list isn't sorted (0x4A9C40 sorts other lists). Settings flag 8 (half size,
    // without the depth buffer, read bilinear) isn't done: no shipped settings use it. Returns
    // whether the list had anything.
    bool encodeRefraction(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Frustum& frustum,
                          const std::vector<DrawItem>& meshItems, const std::vector<ParticleDraw>& particleDraws,
                          id<MTLBuffer> particleVertices, FrameStats& stats) {
        std::vector<const DrawItem*> items;
        const std::vector<DrawItem>* lists[2] = {&refractionItems, &meshItems};
        for (const std::vector<DrawItem>* list : lists)
            for (const DrawItem& d : *list)
                if (visible(frustum, d)) items.push_back(&d);
        const bool particles = !particleDraws.empty() && !noParticles;
        if (items.empty() && !particles) return false;
        // The post chain reads the G-buffer's depth (GBufferZRead), which these writes don't reach
        if (postDepth == depthRT) {
            id<MTLBlitCommandEncoder> be = beginBlit(cb, "refraction: opaque depth copy");
            [be copyFromTexture:depthRT toTexture:sceneDepthRT];
            [be endEncoding];
            postDepth = sceneDepthRT;
        }
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = perturbationRT;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(127.0 / 255.0, 127.0 / 255.0, 0, 0);
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        rp.depthAttachment.texture = depthRT;
        rp.depthAttachment.loadAction = MTLLoadActionLoad;
        rp.depthAttachment.storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = beginPass(cb, rp, "refraction perturbation");
        [enc setDepthStencilState:depthLessEqualWrite];
        [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentSamplerState:sampler atIndex:0];
        // VS_UVConst (0x4D4020, the UV clock), VS_RefElement (0x4F4FD0, once a frame), PS_RefElement
        auto bind = [&](const RefractionMaterial& m, const f32 model[16], bool vertexColours) {
            RefractionUniforms u{};
            std::copy(model, model + 16, u.model);
            worldViewProj(model, u.modelViewProj);
            for (int k = 0; k < 2; k++) {
                f32 rows[8];
                k3d::uvMatrix(m.uv[k], uvClock, rows);
                std::copy(rows, rows + 4, u.uvMat[2 * k]);
                std::copy(rows + 4, rows + 8, u.uvMat[2 * k + 1]);
            }
            if (m.features & Refr::kAnimatedTexture) {
                u.atlas[0] = m.columns;
                u.atlas[1] = 1.0f / m.columns;
                u.atlas[3] = m.speed * globalTime;
            }
            u.bumpParams[0] = m.intensity;
            u.features[0] = m.features;
            u.features[1] = vertexColours ? 1 : 0;  // USE_RLI1
            [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:2];
            [enc setFragmentTexture:m.bump atIndex:0];
            [enc setFragmentTexture:m.mask atIndex:1];
        };
        if (!items.empty()) {
            [enc setRenderPipelineState:refractionPass];
            for (const DrawItem* d : items) {
                bind(*d->material->refraction, d->uniforms.model, (d->uniforms.features2[0] & 1) != 0);
                drawIndexed(enc, *d, stats);
            }
        }
        if (particles) {  // world-space quads with vertex colours
            [enc setRenderPipelineState:refractionParticlePass];
            const core::Mat4 identity = core::Mat4::identity();
            for (const ParticleDraw& p : particleDraws) {
                bind(*p.material->refraction, identity.m, true);
                drawParticles(enc, p, particleVertices, stats);
            }
        }
        [enc endEncoding];
        return true;
    }

    void drawParticles(id<MTLRenderCommandEncoder> enc, const ParticleDraw& p, id<MTLBuffer> vertices, FrameStats& stats) {
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBuffer:vertices offset:0 atIndex:0];
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                        indexCount:p.batch->vertexCount / 4 * 6
                         indexType:MTLIndexTypeUInt32
                       indexBuffer:quadIndices
                 indexBufferOffset:0
                     instanceCount:1
                        baseVertex:p.batch->firstVertex
                      baseInstance:0];
        stats.drawCalls++;
    }

    // The particle systems' quads for this frame, and a draw per batch and material layer.
    id<MTLBuffer> buildParticles(const Camera& cam, std::vector<vfx::ParticleVertex>& vertices,
                                 std::vector<vfx::ParticleBatch>& batches, std::vector<ParticleDraw>& draws,
                                 std::vector<ParticleDraw>& refractionDraws) {
        if (!particleWorld) return nil;
        const core::Vec3 forward = cam.forward(), right = cam.right();
        const core::Vec3 up = core::cross(right, forward);
        particleWorld->build(cam.position, right, up, forward, vertices, batches);
        if (vertices.empty()) return nil;
        u32 maxQuads = 0;
        for (const vfx::ParticleBatch& b : batches) {
            maxQuads = std::max(maxQuads, b.vertexCount / 4);
            auto it = emitterGpu.find(b.emitter);
            if (it == emitterGpu.end()) continue;
            // An item of its object's sectors (0x4DCC80); its volume isn't traced: the batch's
            // centre and the emitter's radius are tested
            if (!sectorView.accepts(it->second.sectors, b.center, it->second.radius)) continue;
            for (const GpuMaterial* m : it->second.layers) draws.push_back({&b, m, &it->second});
            for (const GpuMaterial* m : it->second.refractionLayers) refractionDraws.push_back({&b, m, &it->second});
        }
        if (maxQuads > quadIndexCapacity) {
            quadIndexCapacity = std::max(maxQuads, 1024u);
            std::vector<u32> idx(size_t(quadIndexCapacity) * 6);
            for (u32 q = 0; q < quadIndexCapacity; q++) {
                const u32 base[6] = {0, 1, 2, 0, 2, 3};
                for (int k = 0; k < 6; k++) idx[q * 6 + k] = q * 4 + base[k];
            }
            quadIndices = [device newBufferWithBytes:idx.data() length:idx.size() * sizeof(u32) options:MTLResourceStorageModeShared];
        }
        return [device newBufferWithBytes:vertices.data()
                                   length:vertices.size() * sizeof(vfx::ParticleVertex)
                                  options:MTLResourceStorageModeShared];
    }

    const GpuMesh& uploadMesh(u32 key, const k3d::Assets::Mesh& mesh) {
        auto [it, inserted] = meshes.try_emplace(key);
        GpuMesh& gm = it->second;
        if (inserted) {
            const auto& rm = mesh.render;
            gm.vertices = [device newBufferWithBytes:rm.vertices.data()
                                              length:rm.vertices.size() * sizeof(k3d::Vertex)
                                             options:MTLResourceStorageModeShared];
            gm.indices = [device newBufferWithBytes:rm.indices.data()
                                             length:rm.indices.size() * sizeof(u32)
                                            options:MTLResourceStorageModeShared];
            gm.parts = rm.parts;
        }
        return gm;
    }

    // A mesh particle emitter's draws, per mesh: its parts with the materials of the mesh's own
    // .mat, at the origin (placed per particle each frame).
    void setupMeshParticles(EmitterGpu& g, const vfx::Emitter& e, k3d::Assets& assets) {
        for (u32 key : e.def->meshes) {
            std::vector<DrawItem>& items = g.meshItems.emplace_back();
            auto mesh = key ? assets.mesh(key) : nullptr;
            if (!mesh || mesh->render.vertices.empty()) continue;
            const GpuMesh& gm = uploadMesh(key, *mesh);
            DrawUniforms du = g.uniforms;
            du.features2[0] = mesh->render.hasColor ? 1 : 0;  // USE_RLI1
            auto list = mesh->materialListKey ? assets.materialList(mesh->materialListKey) : nullptr;
            const core::Vec3 center = (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
            const f32 radius = core::length(mesh->render.boundsMax - mesh->render.boundsMin) * 0.5f;
            for (size_t p = 0; p < gm.parts.size(); p++) {
                const u32 mta = (list && gm.parts[p].materialId < list->size()) ? (*list)[gm.parts[p].materialId] : 0;
                for (int layer : drawnLayers(mta, assets)) {
                    const GpuMaterial* mat = gpuMaterial(mta, layer, assets);
                    if (mat->decal || mat->sky) continue;
                    items.push_back(DrawItem{&gm, &gm.parts[p], mat, white, du, center, radius, 0, mta, layer});
                }
                for (const GpuMaterial* mat : refractionLayers(mta, assets))
                    items.push_back(DrawItem{&gm, &gm.parts[p], mat, white, du, center, radius, 0, mta, 0});
            }
        }
    }

    // This frame's mesh particles as draws, sorted into the passes like scene draws.
    void buildMeshParticles(std::vector<DrawItem>& opaqueOut, std::vector<DrawItem>& maskOut, std::vector<DrawItem>& blendOut,
                            std::vector<DrawItem>& sfxOpaqueOut, std::vector<DrawItem>* refractionOut = nullptr) {
        if (!particleWorld || noParticles) return;
        std::vector<vfx::MeshParticle> list;
        particleWorld->buildMeshes(list);
        for (const vfx::MeshParticle& m : list) {
            auto it = emitterGpu.find(m.emitter);
            if (it == emitterGpu.end() || m.mesh >= it->second.meshItems.size()) continue;
            f32 scale = 0;
            for (int c = 0; c < 3; c++)
                scale = std::max(scale, core::length({m.transform.at(0, c), m.transform.at(1, c), m.transform.at(2, c)}));
            for (const DrawItem& t : it->second.meshItems[m.mesh]) {
                DrawItem d = t;
                copyMatrix(m.transform, d.uniforms.model);
                for (int c = 0; c < 4; c++) d.uniforms.instanceColor[c] = f32((m.color >> (8 * c)) & 0xFF) / 255.0f;
                d.center = m.transform.transformPoint(t.center);
                d.radius = t.radius * scale;
                if (!sectorView.accepts(it->second.sectors, d.center, d.radius)) continue;
                if (d.material->refraction) {
                    if (refractionOut) refractionOut->push_back(d);
                    continue;
                }
                if (d.material->sfx) {
                    (d.material->sfx->p.blendMode == 0 ? sfxOpaqueOut : blendOut).push_back(d);
                    continue;
                }
                switch (d.material->alpha) {
                    case k3d::AlphaMode::Opaque: opaqueOut.push_back(d); break;
                    case k3d::AlphaMode::Mask: maskOut.push_back(d); break;
                    case k3d::AlphaMode::Blend: blendOut.push_back(d); break;  // forward lights: encodeForward
                }
            }
        }
    }

    void setParticles(const vfx::ParticleWorld* world, k3d::Assets& assets) {
        particleWorld = world;
        emitterGpu.clear();
        if (!world) return;
        size_t layers = 0, refractionEmitters = 0;
        for (const vfx::ParticleSystem& sys : world->systems()) {
            for (const vfx::Emitter& e : sys.emitters) {
                EmitterGpu g;
                if (auto it = objectSectors.find(sys.objectKey); it != objectSectors.end()) g.sectors = it->second;
                DrawUniforms& du = g.uniforms;
                copyMatrix(core::Mat4::identity(), du.model);
                std::fill(du.instanceColor, du.instanceColor + 4, 1.0f);
                du.features2[0] = 1;  // vertex colours
                const core::Vec3 center{e.matrix.m[12], e.matrix.m[13], e.matrix.m[14]};
                const vfx::EmitterDef& d = *e.def;
                const core::Vec3 half{0.5f * (d.boundsMax[0] - d.boundsMin[0]), 0.5f * (d.boundsMax[1] - d.boundsMin[1]),
                                      0.5f * (d.boundsMax[2] - d.boundsMin[2])};
                // SH at the emitter (the probe cloud), like any object without a lightmap
                if (probeCloud && probeCloud->probeCloud && probeCloud->probeCloud->sample(center, du.sh)) du.params[0] = 1;
                g.radius = std::max(core::length(half), 1.0f);
                if (d.renderType == 2) setupMeshParticles(g, e, assets);
                for (int layer : drawnLayers(e.materialKey, assets)) {
                    const GpuMaterial* m = gpuMaterial(e.materialKey, layer, assets);
                    if (m->sfx) g.layers.push_back(m);  // other sprite classes (8 BasicRabbids emitters) aren't drawn
                }
                g.refractionLayers = refractionLayers(e.materialKey, assets);
                layers += g.layers.size();
                refractionEmitters += !g.refractionLayers.empty();
                emitterGpu.emplace(&e, std::move(g));
            }
        }
        LOG_INFO("renderer: %zu emitters, %zu particle material layers, %zu emitters with refraction layers", emitterGpu.size(),
                 layers, refractionEmitters);
    }

    // The shadowed spots' levels for this frame (0x49CF40 -> 0x506AC0): with d the camera's
    // distance to the light and L its mf_ShadowLodDist, f = (2L - d) / L. At f >= 1 the fade (+0x98)
    // is 1 and the level (+0x93) is +0x92; below, the fade is f and the level one lower (unless it's
    // 0); below 0 the light has no shadow map (+0x93 = -1) and the fade is 0, which leaves the light
    // unshadowed (0x4AFD20) and its shaft black. The map is 256 << level texels (0x49D6C0; twice
    // that with view+0x3D0, which only the constructor writes, to 0).
    // The spinning lights at this time (0x770770 -> 0x791060): the track runs its OBJ_RotateLocal
    // event once per loop, which turns the object's rows about its local X, then Y, then Z axis
    // (0x6D7D30, 0x6D7E60, 0x6D7F90). At 60 fps or less each run turns by the full step; above
    // that the event runs with the fraction of it the frame covers (DAT_00DAD3BC) and the spin
    // slows down, which isn't modelled. Returns whether a light changed.
    bool updateSpinningLights(f32 time) {
        bool changed = false;
        using M3 = std::array<f32, 9>;  // row-major, acting on the rows (X, Y, Z axes)
        auto mul = [](const M3& a, const M3& b) {
            M3 r{};
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                    for (int k = 0; k < 3; k++) r[i * 3 + j] += a[i * 3 + k] * b[k * 3 + j];
            return r;
        };
        for (SpinningLight& sp : spinningLights) {
            const i64 loops = i64(std::floor(time / sp.spin.period));
            if (loops == sp.loops) continue;
            sp.loops = loops;
            const f32 cx = std::cos(sp.spin.step.x), sx = std::sin(sp.spin.step.x);
            const f32 cy = std::cos(sp.spin.step.y), sy = std::sin(sp.spin.step.y);
            const f32 cz = std::cos(sp.spin.step.z), sz = std::sin(sp.spin.step.z);
            const M3 rx = {1, 0, 0, 0, cx, sx, 0, -sx, cx};  // Y' = Y c + Z s, Z' = Z c - Y s
            const M3 ry = {cy, 0, -sy, 0, 1, 0, sy, 0, cy};  // X' = X c - Z s, Z' = Z c + X s
            const M3 rz = {cz, sz, 0, -sz, cz, 0, 0, 0, 1};  // X' = X c + Y s, Y' = Y c - X s
            M3 step = mul(rz, mul(ry, rx)), total = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            for (i64 n = std::max<i64>(loops, 0); n; n >>= 1, step = mul(step, step))
                if (n & 1) total = mul(step, total);
            core::Vec3 axes[3];
            for (int r = 0; r < 3; r++)
                axes[r] = sp.axes[0] * total[r * 3] + sp.axes[1] * total[r * 3 + 1] + sp.axes[2] * total[r * 3 + 2];
            axes[1] = core::normalize(axes[1]);
            axes[2] = core::normalize(axes[2]);
            axes[0] = core::normalize(axes[0]);
            GpuLight& g = lights[sp.light];
            g.direction[0] = axes[1].x, g.direction[1] = axes[1].y, g.direction[2] = axes[1].z;
            if (sp.shadow >= 0) {
                ShadowJob& job = shadowJobs[size_t(sp.shadow)];
                job.viewProj = job.proj * core::Mat4::lookAt(job.position, job.position + axes[1], axes[2]);
                copyMatrix(job.viewProj, g.shadowViewProj);
                if (job.resolution) job.redraw = true, shadowsDirty = true;
                if (job.shaft >= 0) {  // 0x5063D0 with the turned axes
                    ShaftJob& shaft = shaftJobs[size_t(job.shaft)];
                    const f32 length = sp.farRadius * 1.05f, width = std::tan(sp.bigAlpha * 1.05f) * length;
                    const core::Vec3 scaled[3] = {axes[0] * width, axes[1] * length, axes[2] * width};
                    for (int r = 0; r < 3; r++)
                        shaft.world[r * 4] = scaled[r].x, shaft.world[r * 4 + 1] = scaled[r].y, shaft.world[r * 4 + 2] = scaled[r].z;
                    copyMatrix(job.viewProj, shaft.lightProj);
                }
            }
            changed = true;
        }
        return changed;
    }

    void updateShadowLevels(core::Vec3 camera, bool changed) {
        for (ShadowJob& s : shadowJobs) {
            const f32 d = core::length(camera - s.position);
            const f32 f = s.lodDist > 0 ? (2.0f * s.lodDist - d) / s.lodDist : -1.0f;
            f32 fade = 1;
            int level = s.maxLevel;
            if (!(f >= 0)) {
                fade = 0, level = -1;
            } else if (f < 1) {
                fade = f;
                if (level > 0) level--;
            }
            const u32 resolution = level < 0 ? 0 : std::min(256u << std::min(level, 2), kShadowSize);
            if (resolution != s.resolution) {
                s.resolution = resolution;
                s.redraw = resolution != 0;
                shadowsDirty |= s.redraw;
                changed = true;
            }
            if (fade != s.fade) s.fade = fade, changed = true;
            GpuLight& g = lights[s.light];
            g.color[3] = fade;
            g.normalAtt[1] = f32(resolution);
            if (s.shaft >= 0) {
                ShaftJob& j = shaftJobs[size_t(s.shaft)];
                for (int c = 0; c < 4; c++) j.color[c] = s.shaftColor[c] * fade;
                j.lightPos[3] = f32(resolution);
            }
        }
        if (changed && !lights.empty())
            lightBuffer = [device newBufferWithBytes:lights.data() length:lights.size() * sizeof(GpuLight)
                                             options:MTLResourceStorageModeShared];
    }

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
        f32 light[4];  // xyz: the light's position, w: the relative push away from it
    };

    void renderShadowMaps(id<MTLCommandBuffer> cb, FrameStats& stats) {
        for (size_t i = 0; i < shadowJobs.size(); i++) {
            ShadowJob& s = shadowJobs[i];
            if (!s.redraw) continue;
            s.redraw = false;
            // The casters are collected like a view's items, with the shadow camera as the view
            // (0x4B3A90 -> 0x4B4150 -> 0x47DDD0, sectors pushed on): the sectors around the light,
            // then through portals and visible lists within the map's frustum, and a caster only
            // when one of its sectors is reached with its sphere inside that volume (0x47D820).
            // A light in no sector collects every caster (0x47E0A0). The camera only moves with a
            // spinning light, which redraws the map, so it's done when the map is drawn.
            if (sectorSystem && sectorsEnabled && !sectorSystem->empty()) {
                sectorSystem->traverse(k3d::SectorCamera::fromViewProj(s.viewProj, s.position, s.zNear, s.zFar), s.sectors);
            } else {
                s.sectors = k3d::SectorView{};
            }
            const k3d::SectorView& casters = s.sectors;
            if (logSectors && sectorSystem && !sectorSystem->empty() && library) {  // ZD_LOG_SECTORS
                size_t kept = 0, all = 0;
                auto count = [&](const DrawItem& d) {
                    if (!lodShown(d)) return;
                    all++;
                    kept += sectorVisible(d, casters);
                };
                for (const DrawItem& d : shadowSolid) count(d);
                for (const DrawItem& d : shadowMasked) count(d);
                for (const SfxCaster& c : shadowSfx) count(c.item);
                LOG_INFO("shadow map of %s: %s; %zu of %zu casters",
                         s.light < lightObjects.size() ? library->nameOf(lightObjects[s.light]).c_str() : "?",
                         sectorSystem->describe(s.sectors).c_str(), kept, all);
            }
            MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.depthAttachment.texture = shadowMaps;
            pass.depthAttachment.slice = i;
            pass.depthAttachment.loadAction = MTLLoadActionClear;
            pass.depthAttachment.storeAction = MTLStoreActionStore;
            pass.depthAttachment.clearDepth = 1.0;
            id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, "shadow map");
            [enc setViewport:(MTLViewport){0, 0, double(s.resolution), double(s.resolution), 0, 1}];
            [enc setRenderPipelineState:shadow];
            [enc setDepthStencilState:depthWrite];
            [enc setCullMode:MTLCullModeNone];
            const f32 bias = s.biasTexels / f32(s.resolution);  // +0xD4 = +0xD8
            [enc setDepthBias:0.0f slopeScale:bias clamp:0.0f];
            ShadowUniforms u{};
            copyMatrix(s.viewProj, u.viewProj);
            u.light[0] = s.position.x, u.light[1] = s.position.y, u.light[2] = s.position.z;
            u.light[3] = 15.0f * bias;
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            // The casters (see the draw list build): depth batches and the flagged materials'
            // solid layers, then the alpha-tested ones, then the SplashRabbids ones with their own
            // shader or a mask
            for (const DrawItem& d : shadowSolid)
                if (lodShown(d) && sectorVisible(d, casters)) drawItem(enc, d, stats, false);
            [enc setRenderPipelineState:shadowMask];
            [enc setFragmentSamplerState:sampler atIndex:0];
            for (const DrawItem& d : shadowMasked)
                if (lodShown(d) && sectorVisible(d, casters)) drawItem(enc, d, stats, true);
            if (!shadowSfx.empty()) {
                [enc setRenderPipelineState:shadowSfxPass];
                struct {
                    f32 viewProj[16], light[4];
                    u32 mode[4];
                    f32 time[4];
                } su{};
                std::copy(u.viewProj, u.viewProj + 16, su.viewProj);
                std::copy(u.light, u.light + 4, su.light);
                su.time[0] = globalTime;
                for (const SfxCaster& c : shadowSfx) {
                    const DrawItem& d = c.item;
                    if (!lodShown(d) || !sectorVisible(d, casters)) continue;
                    const SfxMaterial& m = *d.material->sfx;
                    su.mode[0] = c.mode;
                    su.mode[1] = d.material->shadowMask ? 1 : 0;  // 0x5A7E40 with a mask: its pixel shader too
                    const SfxUniforms fu = sfxUniforms(m, d.uniforms, ForwardLights{}, false);
                    [enc setVertexBytes:&su length:sizeof(su) atIndex:1];
                    [enc setFragmentBytes:&su length:sizeof(su) atIndex:1];
                    [enc setVertexBytes:&fu length:sizeof(fu) atIndex:2];
                    [enc setFragmentTexture:m.diffuse ? m.diffuse : white atIndex:0];
                    drawIndexed(enc, d, stats);
                }
            }
            [enc endEncoding];
        }
        shadowsDirty = false;
    }

    // The far culling of a capture view (0x47E0A0, 0x4A5B70): an object whose box lies entirely
    // beyond min(view +0x358, far - near) x 1.05 along the view axis isn't collected. The main
    // view's +0x358 is 100000 (0x475BE0), so only captures (+0x358 = the light's distance) use it.
    struct DepthCull {
        f32 distance = 0;  // 0: off
        core::Vec3 origin, axis;
    } depthCull;

    std::vector<u32> envSlot;  // per light, this frame: its slot in frameEnvMaps + 1 (0: not drawn)
    u32 envSlotOf(u32 light) const { return light < envSlot.size() ? envSlot[light] : 0; }

    // The scene's targets at another size, for the captures: swapped with the view's while a
    // capture draws (encodeScene only uses these).
    struct SceneTargets {
        id<MTLTexture> albedo, normal, precomp, lightParams, depth, hdr, copy, smog, shaft, shaftTemp, sceneDepth;
    } captureTargets;
    void swapSceneTargets(SceneTargets& t) {
        std::swap(albedoRT, t.albedo);
        std::swap(normalRT, t.normal);
        std::swap(precompRT, t.precomp);
        std::swap(lightParamsRT, t.lightParams);
        std::swap(depthRT, t.depth);
        std::swap(hdrRT, t.hdr);
        std::swap(copyRT, t.copy);
        std::swap(smogRT, t.smog);
        std::swap(shaftRT, t.shaft);
        std::swap(shaftTempRT, t.shaftTemp);
        std::swap(sceneDepthRT, t.sceneDepth);
    }

    // The frame's environment lights (0x4B13C0, 0x4B1980): the view's deferred lights of types 6
    // to 8, in list order, at most ten. A listed light without a cubemap whose capture is gone
    // (never drawn, or its pool cube handed to another light since) is captured now. Lights in the
    // forward list use their cubemap or a capture that's still valid (0x4CEA10).
    void prepareEnvLights(id<MTLCommandBuffer> cb, const Camera& cam, u32 w, u32 h, const ViewSettings& vs, FrameStats& stats) {
        envFrame++;
        frameEnvMaps.clear();
        envSlot.assign(lights.size(), 0);
        envCubeOf.assign(lights.size(), nil);
        auto captureOf = [&](const EnvLight& e) -> id<MTLTexture> {  // 0x505850
            if (e.baked) return e.baked;
            if (e.pool >= 0 && envPool[e.pool].serial == e.serial) return envPool[e.pool].texture;
            return nil;
        };
        // The view's deferred list (0x4A93C0): the lights that reach the view: in a reached sector
        // (lightHidden, updateSectors), then the light's volume against the frustum. The order the
        // game collects them in (sector by sector) isn't mirrored.
        const Frustum frustum(core::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), clipNear, clipFar) * cam.view());
        std::vector<EnvLight*> list, toCapture;
        for (EnvLight& e : envLights) {
            if (list.size() == kMaxEnvMaps) break;
            if (!(lightRenderMask[e.light] & 0x4000)) continue;
            if (e.light < lightHidden.size() && lightHidden[e.light]) continue;  // its sectors aren't reached (0x47D820)
            const GpuLight& g = lights[e.light];
            if (e.reach >= 0 && !frustum.overlaps({g.position[0], g.position[1], g.position[2]}, e.reach)) continue;
            list.push_back(&e);
        }
        if (logSectors) {  // ZD_LOG_SECTORS: the view's environment lights after the sector test
            std::string names;
            for (const EnvLight* e : list) names += " " + e->name;
            LOG_INFO("environment lights:%s", names.c_str());
        }
        // 0x4B1980: the listed lights' captures that are still there are kept (0x4C41B0), the
        // others are drawn (0x4B13C0)
        for (EnvLight* e : list) {
            if (e->baked) continue;
            if (captureOf(*e)) {
                envPool[e->pool].lastUsed = envFrame;
            } else if (envCapture) {
                toCapture.push_back(e);
            }
        }
        for (const EnvLight& e : envLights) envCubeOf[e.light] = captureOf(e);  // for the captures' forward draws
        for (EnvLight* e : toCapture) {
            // 0x4C4310: the pool's least recently used cube (the first of equals)
            u32 slot = 0;
            for (u32 k = 1; k < kEnvPoolSize; k++)
                if (envPool[k].lastUsed < envPool[slot].lastUsed) slot = k;
            EnvCube& cube = envPool[slot];
            cube.serial++;
            cube.lastUsed = envFrame;
            if (!cube.texture) {
                MTLTextureDescriptor* d = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                                size:kEnvCaptureSize
                                                                                           mipmapped:YES];
                d.mipmapLevelCount = 5;
                d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                d.storageMode = MTLStorageModePrivate;
                cube.texture = [device newTextureWithDescriptor:d];
            }
            e->pool = i32(slot);
            e->serial = cube.serial;
            captureEnvLight(cb, *e, cube.texture, vs, stats);
        }
        for (const EnvLight& e : envLights) envCubeOf[e.light] = captureOf(e);
        for (EnvLight* e : list) {
            if (!envCubeOf[e->light]) continue;
            frameEnvMaps.push_back(envCubeOf[e->light]);
            envSlot[e->light] = u32(frameEnvMaps.size());
        }
    }

    // A face of the capture cube (0x4B1170): D3D's cube face axes, right, up and forward.
    static void envFaceAxes(u32 face, core::Vec3& right, core::Vec3& up, core::Vec3& forward) {
        static const f32 kAxes[6][3][3] = {
            {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},   // +X
            {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}},   // -X
            {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},   // +Y
            {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}},   // -Y
            {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},    // +Z
            {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}},  // -Z
        };
        right = {kAxes[face][0][0], kAxes[face][0][1], kAxes[face][0][2]};
        up = {kAxes[face][1][0], kAxes[face][1][1], kAxes[face][1][2]};
        forward = {kAxes[face][2][0], kAxes[face][2][1], kAxes[face][2][2]};
    }

    // lighting/environmentLight.metal EnvFaceUniforms
    struct EnvFaceUniforms {
        f32 axisX[4], axisY[4], axisZ[4];
        f32 filter[4];
        f32 envColor[4];
        f32 contSat[4];
        u32 size[4];
    };

    // Draws an environment light's cube (0x4B13C0): 0x4B2C90 sets the capture view up, 0x4B2ED0
    // draws the scene into each face, 0x4B1CC0 blurs the smaller levels and copies them into the
    // light's pool cube (lighting/environmentLight.metal).
    void captureEnvLight(id<MTLCommandBuffer> cb, const EnvLight& e, id<MTLTexture> target, const ViewSettings& vs,
                         FrameStats& stats) {
        const k3d::Light& l = *e.data;
        if (!envCaptureLevels[0]) {
            for (u32 m = 0; m < 5; m++) {  // RenderTargetID_EnvLight: A2R10G10B10 (K3D format 0xF, 0x5BAA60)
                MTLTextureDescriptor* d = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGB10A2Unorm
                                                                                                size:kEnvCaptureSize >> m
                                                                                           mipmapped:NO];
                d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                d.storageMode = MTLStorageModePrivate;
                envCaptureLevels[m] = [device newTextureWithDescriptor:d];
            }
            const u32 s = kEnvCaptureSize;
            captureTargets = {makeTarget(kAlbedoFormat, s, s), makeTarget(kNormalFormat, s, s), makeTarget(kPrecompFormat, s, s),
                              makeTarget(kLightParamsFormat, s, s), makeTarget(MTLPixelFormat(kDepthFormat), s, s),
                              makeTarget(kHdrFormat, s, s), makeTarget(kHdrFormat, s, s),
                              makeTarget(MTLPixelFormatRGBA16Float, s, s), makeTarget(MTLPixelFormatRGB10A2Unorm, s / 4, s / 4),
                              makeTarget(MTLPixelFormatRGBA8Unorm, s / 4, s / 4), makeTarget(MTLPixelFormat(kDepthFormat), s, s)};
        }
        // 0x4B2C90: the view's background colour is the light's (+0x24, view +0x290), its object
        // distance the light's (+0x20, view +0x358), and no environment lights draw in it
        // (renderer +0x3034 = 0). The projection is 90 degrees, square, between the camera's clip
        // planes (DAT_00d94460 +0x118 / +0x11C).
        ViewSettings cvs = vs;
        for (int i = 0; i < 3; i++) cvs.fillColor[i] = f32((l.env.background >> (8 * i)) & 0xFF) / 255.0f;
        std::vector<GpuLight> captureLights = lights;
        for (const EnvLight& other : envLights) captureLights[other.light].misc[2] = 0;
        swapSceneTargets(captureTargets);
        const std::vector<const k3d::Light*> noTorch;
        for (u32 face = 0; face < 6; face++) {
            core::Vec3 right, up, forward;
            envFaceAxes(face, right, up, forward);
            Camera c;
            c.position = e.capturePosition;
            c.look = forward;
            c.up = up;
            c.fovY = 1.5707964f;
            depthCull.distance = std::min(l.env.cullDistance, clipFar - clipNear) * 1.05f;
            depthCull.origin = c.position;
            depthCull.axis = forward;
            core::Mat4 vp;
            encodeScene(cb, c, kEnvCaptureSize, kEnvCaptureSize, cvs, captureLights, noTorch, 0, true, stats, vp);
            depthCull.distance = 0;
            MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
            p.colorAttachments[0].texture = envCaptureLevels[0];
            p.colorAttachments[0].slice = face;
            p.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            p.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> enc = beginPass(cb, p, "environment capture: face");
            [enc setRenderPipelineState:envPackPass];
            [enc setFragmentTexture:hdrRT atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [enc endEncoding];
        }
        swapSceneTargets(captureTargets);
        // 0x4B1CC0: levels 1-4 blurred from the level above, tech_EnvFilter with f4_Offset.x =
        // 2^level x 0.02 x the light's filter (+0x04); then each level into the pool cube with
        // tech_EnvCopy (and EnvBlend2/3 along the edges): f4_EnvColor = colour x multiplier (x 4
        // with the packed light buffer), f4_ContSat = (1 + contrast, -pivot x contrast, 1 + saturation)
        auto facePass = [&](id<MTLTexture> dst, u32 level, u32 face, id<MTLRenderPipelineState> pipe, id<MTLTexture> src,
                            EnvFaceUniforms& u, const char* label) {
            core::Vec3 right, up, forward;
            envFaceAxes(face, right, up, forward);
            const core::Vec3 axes[3] = {right, up, forward};
            f32* dstAxes[3] = {u.axisX, u.axisY, u.axisZ};
            for (int a = 0; a < 3; a++) dstAxes[a][0] = axes[a].x, dstAxes[a][1] = axes[a].y, dstAxes[a][2] = axes[a].z;
            u.size[0] = kEnvCaptureSize >> level;
            MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
            p.colorAttachments[0].texture = dst;
            p.colorAttachments[0].level = dst == target ? level : 0;
            p.colorAttachments[0].slice = face;
            p.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            p.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> enc = beginPass(cb, p, label);
            [enc setRenderPipelineState:pipe];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:0];
            [enc setFragmentTexture:src atIndex:0];
            [enc setFragmentSamplerState:clampSampler atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [enc endEncoding];
        };
        for (u32 m = 1; m < 5; m++) {
            EnvFaceUniforms u{};
            u.filter[0] = f32(1u << m) * 0.02f * l.env.filter;
            for (u32 face = 0; face < 6; face++)
                facePass(envCaptureLevels[m], m, face, envFilterPass, envCaptureLevels[m - 1], u, "environment capture: filter");
        }
        EnvFaceUniforms cu{};
        const core::Vec3 rgb = l.rgb();
        const f32 scale = l.multiplier * kMaxRgb10a2Range;  // 0x4B1CC0: x 4 when the view packs (+0x268, not +0x3E0)
        cu.envColor[0] = rgb.x * scale, cu.envColor[1] = rgb.y * scale, cu.envColor[2] = rgb.z * scale, cu.envColor[3] = 1;
        cu.contSat[0] = l.env.contrast + 1.0f;
        cu.contSat[1] = -(l.env.contrastPivot * l.env.contrast);
        cu.contSat[2] = l.env.saturation + 1.0f;
        for (u32 m = 0; m < 5; m++)
            for (u32 face = 0; face < 6; face++)
                facePass(target, m, face, envCopyPass, envCaptureLevels[m], cu, "environment capture: copy");
        LOG_INFO("renderer: captured the environment of %s (type %u) at %.2f %.2f %.2f", e.name.c_str(), unsigned(l.type),
                 e.capturePosition.x, e.capturePosition.y, e.capturePosition.z);
    }

    FrameStats encode(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w, u32 h) {
        const auto cpuStart = std::chrono::steady_clock::now();
        if (profiler) profiler->beginFrame();
        FrameStats stats;
        ensureTargets(w, h);
        updateShadowLevels(cam.position, updateSpinningLights(globalTime));
        // The LOD sets' levels from this camera (0x537810); the spot shadow maps draw the casters'
        // levels as the view picks them, so a change redraws them
        viewFovY = cam.fovY;
        if (updateLods(cam.position, viewFovY) || !shadowSfx.empty()) {
            for (ShadowJob& s : shadowJobs) s.redraw = s.resolution > 0;
            shadowsDirty = true;
        }
        if (shadowsDirty) renderShadowMaps(cb, stats);
        const ViewSettings vs = settingsAt(cam.position);
        // The camera's clip planes, every frame from the settings (0x4B5FB0 -> 0x4A0910): the far
        // plane when it's positive, the near plane kept within [far x 5e-6, far x 0.999]
        if (vs.camera.far > 0) clipFar = vs.camera.far;
        clipNear = std::min(std::max(vs.camera.near, clipFar * 5e-6f), clipFar * 0.999f);
        // The view's sectors first: its light lists hold only the lights of the sectors it reaches
        // (the environment lights' too)
        depthCull = {std::min(vs.camera.objectDistance, clipFar - clipNear) * 1.05f, cam.position, cam.forward()};
        updateSectors(cam, core::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), clipNear, clipFar) * cam.view(), false);
        depthCull.distance = 0;
        // The environment lights this frame, capturing the cubes they lack (0x4B13C0, at the start of
        // the scene's render 0x47FD00)
        prepareEnvLights(cb, cam, w, h, vs, stats);

        // This frame's lights: the scene's, with this frame's environment maps, and the viewer torch
        // appended last
        std::vector<GpuLight> frameList = lights;
        for (const EnvLight& e : envLights) frameList[e.light].misc[2] = envSlotOf(e.light);
        std::vector<const k3d::Light*> torchParts;  // what the torch appends, for the forward list
        u32 torchIndex = 0;
        if (auto torch = torchLight(cam)) {
            if (auto fill = torchFill(cam)) {
                frameList.push_back(*fill);
                torchParts.push_back(torchFills[torchMode - 1].get());
            }
            frameList.push_back(*torch);
            torchParts.push_back(torchLights[torchMode - 1].get());
            torchIndex = u32(frameList.size());  // the torch's index + 1
        }
        core::Mat4 vp;
        // The view's object distance (settings +0xE4 -> view +0x358, 0x480C60), 100000 in every
        // block the engine reaches: in practice the far plane x 1.05
        depthCull = {std::min(vs.camera.objectDistance, clipFar - clipNear) * 1.05f, cam.position, cam.forward()};
        SceneRefraction refraction;
        FrameUniforms fu = encodeScene(cb, cam, w, h, vs, frameList, torchParts, torchIndex, false, stats, vp, &refraction);
        depthCull.distance = 0;
        encodePost(cb, output, cam, w, h, vs, fu, vp, refraction, stats);
        if (profiler)
            profiler->endFrame(cb, std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - cpuStart).count());
        return stats;
    }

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

    // Renders the scene for one view into hdrRT, the lit scene before the post chain: the
    // G-buffer, the deferred lights, fog and smog, the skies and the transparency list (0x47FD00).
    // `capture`: an environment light's capture face (no torch, no debug views, the frame's noise
    // left alone). Returns the frame's constants, which the post chain reads too, and the
    // refraction draws for it in `refraction` when given.
    FrameUniforms encodeScene(id<MTLCommandBuffer> cb, const Camera& cam, u32 w, u32 h, const ViewSettings& vs,
                              const std::vector<GpuLight>& frameLightList, const std::vector<const k3d::Light*>& torchParts,
                              u32 torchIndex, bool capture, FrameStats& stats, core::Mat4& vp,
                              SceneRefraction* refraction = nullptr) {
        FrameUniforms fu{};
        // Each view picks its own LOD levels (the collection calls the visuals' update), measured
        // with the camera's field of view (camera +0x84), which a capture doesn't change
        updateLods(cam.position, viewFovY);
        core::Mat4 proj = core::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), clipNear, clipFar);
        vp = proj * cam.view();
        setPassViewProj(proj, cam.view());
        copyMatrix(vp, fu.viewProj);
        passInverseViewProj(fu.invViewProj);
        fu.zBufferParam[0] = proj.at(2, 3);   // GBufferZRead's linear z (fGetLinearZ), from the projection
        fu.zBufferParam[1] = -proj.at(2, 2);  // the draws were transformed with
        fu.cameraPos[0] = cam.position.x;
        fu.cameraPos[1] = cam.position.y;
        fu.cameraPos[2] = cam.position.z;
        std::copy(vs.ambient, vs.ambient + 3, fu.ambient);
        std::copy(vs.fillColor, vs.fillColor + 3, fu.fillColor);
        fu.viewport[0] = f32(w);
        fu.viewport[1] = f32(h);
        fu.viewport[2] = 1.0f / f32(w);
        fu.viewport[3] = 1.0f / f32(h);
        fu.exposure[0] = vs.exposure;
        fu.exposure[1] = kLumWhite;
        fu.exposure[2] = toneMap ? 0.0f : 1.0f;
        fu.counts[1] = capture ? 0 : debugView;
        fu.counts[2] = torchIndex;
        // This view's sectors (0x47D990 from its camera; a capture face is a view of its own,
        // 0x4B2ED0 with sectors on): the lights of sectors it doesn't reach aren't collected, so
        // nothing of theirs is drawn (also kept out of the tiles and the forward list below)
        updateSectors(cam, vp, capture);
        std::vector<GpuLight> sectorLights;
        const bool lightsHidden = std::find(lightHidden.begin(), lightHidden.end(), 1) != lightHidden.end();
        if (lightsHidden) {
            sectorLights = frameLightList;
            for (size_t i = 0; i < lightHidden.size() && i < sectorLights.size(); i++) {
                if (!lightHidden[i]) continue;
                std::fill(std::begin(sectorLights[i].color), std::end(sectorLights[i].color), 0.0f);
                if (sectorLights[i].misc[0] == 6) sectorLights[i].misc[2] = 0;  // box environment: no map
            }
        }
        const std::vector<GpuLight>& drawnLights = lightsHidden ? sectorLights : frameLightList;
        id<MTLBuffer> frameLights = drawnLights.empty()
                                        ? lightBuffer
                                        : [device newBufferWithBytes:drawnLights.data()
                                                              length:drawnLights.size() * sizeof(GpuLight)
                                                             options:MTLResourceStorageModeShared];
        if (frameLightList.size() > kMaxCulledLights) {
            LOG_ERROR("renderer: %zu lights, only the first %u are drawn", frameLightList.size(), kMaxCulledLights);
        }
        fu.counts[0] = u32(std::min<size_t>(frameLightList.size(), kMaxCulledLights));
        fu.debug[0] = sectionCut;
        fu.time[0] = globalTime;
        std::copy(vs.rimColor, vs.rimColor + 3, fu.rimColor);
        fu.lighting[0] = vs.lightFactor;
        fu.lighting[1] = vs.envIntensity;
        fu.post[0] = vs.saturation;
        fu.post[1] = vs.noise * 0.25f;
        fu.post[2] = vs.noise * -0.125f;
        fu.post[3] = vs.remap ? 1.0f : 0.0f;
        if (vs.vignette && (vs.effects & 0x4000)) {
            // 0x521DF0
            f32 lo = vs.vignetteCenter - vs.vignetteWidth;
            f32 range = (vs.vignetteWidth + vs.vignetteCenter) - lo;
            fu.vignette[1] = range == 0 ? 0 : 1.0f / range;
            fu.vignette[2] = range == 0 ? 0 : -(fu.vignette[1] * lo);
            fu.vignette[3] = vs.vignetteStrength;
        }
        for (int i = 0; i < 16; i++)
            for (int c = 0; c < 3; c++) fu.remap[i][c] = vs.remapLut[i][c];
        // +0x4 is always on; the mask decides, and the bloom test (0x4BC8A0) needs a blur weight.
        const bool bloomWeights = vs.bloomWeight >= 1.0f / 255.0f || vs.bloomAlphaWeight >= 1.0f / 255.0f;
        fu.bloom[0] = !noBloom && (vs.effects & 1) && bloomWeights ? 1.0f : 0.0f;
        const core::Vec3 forward = cam.forward();
        fu.cameraForward[0] = forward.x;
        fu.cameraForward[1] = forward.y;
        fu.cameraForward[2] = forward.z;
        if (fu.bloom[0] > 0 && vs.bloomExtra.depthFog) {
            // bloomDepthFogParams (0x4BC6D0): colours per byte / 255; the ramp over the bloom
            // value per channel, the other over view depth.
            const ViewSettings::BloomExtra& be = vs.bloomExtra;
            for (int k = 0; k < 3; k++) {
                auto byteOf = [k](u32 c) { return f32((c >> (8 * k)) & 0xFF) / 255.0f; };
                const f32 lo = byteOf(be.fogColorLow), hi = byteOf(be.fogColorHigh), range = byteOf(be.fogBloomRange);
                fu.fogCoef[k] = range > 0 ? (hi - lo) / range : 1e6f;
                fu.fogOffset[k] = lo;
            }
            const f32 depthRange = be.fogDepth[1] - be.fogDepth[0];
            fu.fogCoef[3] = 1.0f / depthRange;
            fu.fogOffset[3] = -be.fogDepth[0] / depthRange;
            fu.fogParams[0] = be.fogSaturation;
            fu.fogParams[1] = be.mergeScale;
            fu.fogParams[2] = be.fogDensity;
            fu.fogParams[3] = be.fogStrength;  // x +0xD8, the cross-fade weight (1 when settled)
            fu.bloom[2] = 1.0f;
        }
        fu.dof[0] = (vs.effects & 0x4) ? 1.0f : 0.0f;  // the DOF test (0x521BE0) always passes
        std::copy(vs.fog.color, vs.fog.color + 3, fu.worldFog);  // also the smog colour
        // Smog (0x4BE2E0 / 0x4BE060): when the settings allow it and a smog volume is in view
        bool smogThisFrame = false;
        if (vs.fog.smog && smogObjectsPass) {
            const Frustum view(vp);
            for (const DrawItem& d : smogItems) smogThisFrame |= visible(view, d);
        }
        if (smogThisFrame) {
            fu.smog[0] = vs.fog.smogDensity * 0.1f;  // PS_GlobalSmog3D.f4_SmogCurve
            fu.smog[1] = vs.fog.smogPower;
            fu.smog[2] = 1;
            fu.smog[3] = smogThicknessScale;
            // VS_Smog3D.f4_NearPlane (0x4FD470): the forward axis through a point 1 cm past the near plane
            const core::Vec3 f = cam.forward(), p = cam.position + f * (clipNear + 0.01f);
            fu.smogNearPlane[0] = f.x, fu.smogNearPlane[1] = f.y, fu.smogNearPlane[2] = f.z;
            fu.smogNearPlane[3] = -core::dot(f, p);
        }
        if (vs.fog.on) {  // 0x4BE4B0
            fu.worldFog[3] = std::log2(std::max(1.0f - vs.fog.density * 1e-4f, 1e-6f));
            fu.worldFogRange[0] = 1.0f - vs.fog.maxFog;
            fu.worldFogRange[1] = 1.0f;
        }
        if ((vs.effects & 0x8000) && vs.fullscreenColor != 0) {  // test 0x522070, constant 0x521FF0
            for (int k = 0; k < 4; k++) fu.fullscreen[k] = f32((vs.fullscreenColor >> (8 * k)) & 0xFF) / 255.0f;
        }
        if (vs.effects & 0x2) {  // AA (slot 1), constants 0x51C940 / 0x51CAD0
            const f32 sum = vs.aa.weights[0] + vs.aa.weights[1] + vs.aa.weights[2];
            for (int k = 0; k < 3; k++) fu.aaWeights[k] = sum != 0 ? vs.aa.weights[k] / sum : 0.0f;
            fu.aaWeights[3] = vs.aa.threshold;
            fu.aaParams[0] = vs.aa.step;
            fu.aaParams[1] = vs.aa.zWeight;
            fu.aaParams[2] = (vs.aa.flags & 1) ? 1.0f : 0.0f;
        }
        if ((vs.effects & 0x10000) && vs.chromaticAberration > 0.0f) {  // 0x5221D0, 0x522150
            fu.chromatic[0] = 1.0f - vs.chromaticAberration * 0.01f;
            fu.chromatic[1] = 1.0f - vs.chromaticAberration * 0.02f;
            fu.chromatic[3] = 1.0f;
        }
        if (!capture) {
            // 0x51FFE0: the noise tiles about once per 32 pixels, rescaled and moved each
            // frame from a random table (+0x178 / +0x17C taken as 1). The Y scale mixes width
            // and height exactly as the original does.
            auto rnd = [this](u32 k) {
                u32 h = (frameIndex * 4 + k) * 2654435761u;
                h ^= h >> 15;
                return f32(h & 0xFFFF) / 65535.0f;
            };
            f32 fw = f32(w) / 32.0f, fh = f32(h) / 32.0f;
            fu.noiseTransform[0] = (fw * 1.2f - fw * 1.1f) * rnd(0) + fw * 1.1f;
            fu.noiseTransform[1] = (fw * 1.2f - fh * 1.1f) * rnd(1) + fh * 1.1f;
            fu.noiseTransform[2] = (fw + fw) * rnd(2) - fw;
            fu.noiseTransform[3] = (fh + fh) * rnd(3) - fh;
            frameIndex++;
        }

        // Particles: this frame's quads (the G-buffer takes blend mode 0, the forward pass the rest)
        std::vector<vfx::ParticleVertex> particleQuads;
        std::vector<vfx::ParticleBatch> particleBatches;
        std::vector<ParticleDraw> particleDraws, particleOpaque, particleForward, particleRefraction;
        id<MTLBuffer> particleVertices = buildParticles(cam, particleQuads, particleBatches, particleDraws, particleRefraction);
        for (const ParticleDraw& p : particleDraws) (p.material->sfx->p.blendMode == 0 ? particleOpaque : particleForward).push_back(p);
        // Mesh particles, drawn like scene objects
        std::vector<DrawItem> meshOpaque, meshMask, meshBlend, meshSfxOpaque, meshRefraction;
        buildMeshParticles(meshOpaque, meshMask, meshBlend, meshSfxOpaque, &meshRefraction);

        // G-buffer
        MTLRenderPassDescriptor* gpass = [MTLRenderPassDescriptor renderPassDescriptor];
        id<MTLTexture> gtargets[4] = {albedoRT, normalRT, precompRT, lightParamsRT};
        for (int i = 0; i < 4; i++) {
            gpass.colorAttachments[i].texture = gtargets[i];
            gpass.colorAttachments[i].loadAction = MTLLoadActionClear;
            gpass.colorAttachments[i].storeAction = MTLStoreActionStore;
            gpass.colorAttachments[i].clearColor = MTLClearColorMake(0, 0, 0, 0);
        }
        gpass.depthAttachment.texture = depthRT;
        gpass.depthAttachment.loadAction = MTLLoadActionClear;
        gpass.depthAttachment.storeAction = MTLStoreActionStore;
        gpass.depthAttachment.clearDepth = 1.0;
        id<MTLRenderCommandEncoder> enc = beginPass(cb, gpass, "G-buffer");
        [enc setCullMode:MTLCullModeNone];
        [enc setDepthStencilState:depthWrite];
        [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentSamplerState:sampler atIndex:0];
        const Frustum frustum(vp);
        collectForwardLights(frameLightList, torchParts, frustum);
        [enc setRenderPipelineState:gbufferOpaque];
        drawItems(enc, opaque, stats, true, &frustum);
        drawItems(enc, meshOpaque, stats, true, &frustum);
        [enc setRenderPipelineState:gbufferMask];
        drawItems(enc, mask, stats, true, &frustum);
        drawItems(enc, meshMask, stats, true, &frustum);
        // SplashRabbids blend mode 0 (tech_GBuffer)
        if (!sfxOpaque.empty() || !meshSfxOpaque.empty()) {
            [enc setRenderPipelineState:sfxGBuffer];
            [enc setVertexBuffer:frameLights offset:0 atIndex:3];
            const std::vector<DrawItem>* lists[2] = {&sfxOpaque, &meshSfxOpaque};
            for (const std::vector<DrawItem>* list : lists) {
                for (const DrawItem& d : *list) {
                    if (!lodShown(d) || !sectorVisible(d)) continue;
                    const SfxMaterial& m = *d.material->sfx;
                    bindSfx(enc, m, sfxUniforms(m, d.uniforms, ForwardLights{}, false), d.lightmap, nil);
                    drawIndexed(enc, d, stats);
                }
            }
        }
        // Particles with blend mode 0 (tech_GBuffer)
        if (!particleOpaque.empty() && !noParticles) {
            [enc setRenderPipelineState:psfxGBuffer];
            [enc setVertexBuffer:frameLights offset:0 atIndex:3];
            for (const ParticleDraw& p : particleOpaque) {
                const SfxMaterial& m = *p.material->sfx;
                bindSfx(enc, m, sfxUniforms(m, p.gpu->uniforms, ForwardLights{}, false), nil, nil);
                drawParticles(enc, p, particleVertices, stats);
            }
        }
        // CrackDirt decals, in scene order, without a depth bias: the PC build sets none for them
        // (crackDirt.fx's USE_DEPTHBIAS is never defined, and the exe's only depth-bias writes are
        // the shadow maps', 0x5A8A00). They sit a few millimetres off their surfaces, which the
        // per-draw worldViewProj keeps resolvable.
        [enc setDepthStencilState:depthDecal];
        for (const DrawItem& d : decals) {
            if (!visible(frustum, d)) continue;
            [enc setRenderPipelineState:decalPipelines[d.material->decalBlend][d.material->decalTargets]];
            drawItem(enc, d, stats, true);
        }
        [enc endEncoding];

        // Lighting
        cullLights(cb, frameLightList, cam, proj, w, h);
        MTLRenderPassDescriptor* lpass = [MTLRenderPassDescriptor renderPassDescriptor];
        lpass.colorAttachments[0].texture = hdrRT;
        lpass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        lpass.colorAttachments[0].storeAction = MTLStoreActionStore;
        enc = beginPass(cb, lpass, "deferred lights");
        [enc setRenderPipelineState:lighting];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentBuffer:frameLights offset:0 atIndex:3];
        [enc setFragmentBuffer:tileMasks offset:0 atIndex:4];
        [enc setFragmentTexture:torchCookie ? torchCookie : white atIndex:6];
        [enc setFragmentTexture:albedoRT atIndex:0];
        [enc setFragmentTexture:normalRT atIndex:1];
        [enc setFragmentTexture:precompRT atIndex:2];
        [enc setFragmentTexture:depthRT atIndex:3];
        [enc setFragmentTexture:shadowMaps atIndex:4];
        [enc setFragmentTexture:lightParamsRT atIndex:5];
        for (u32 i = 0; i < kMaxEnvMaps; i++) {
            [enc setFragmentTexture:!capture && i < frameEnvMaps.size() ? frameEnvMaps[i] : blackCube atIndex:8 + i];
        }
        for (u32 i = 0; i < kMaxSpotMasks; i++) {
            [enc setFragmentTexture:i < spotMasks.size() ? spotMasks[i] : white atIndex:18 + i];
        }
        [enc setFragmentSamplerState:clampSampler atIndex:2];
        [enc setFragmentSamplerState:sampler atIndex:0];
        [enc setFragmentSamplerState:shadowSampler atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];

        // Volumetric shafts (0x4AEF60 -> 0x4C8510, blur 0x4C80D0): into the quarter-size shaft
        // target, composited after the transparent draws
        shaftsThisFrame = !shaftJobs.empty() && shadowMaps && std::getenv("ZD_NO_SHAFTS") == nullptr;
        if (shaftsThisFrame) {
            MTLRenderPassDescriptor* sp = [MTLRenderPassDescriptor renderPassDescriptor];
            sp.colorAttachments[0].texture = shaftRT;
            sp.colorAttachments[0].loadAction = MTLLoadActionClear;
            sp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
            sp.colorAttachments[0].storeAction = MTLStoreActionStore;
            enc = beginPass(cb, sp, "shafts");
            [enc setRenderPipelineState:shaftPass];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:shaftVertices offset:0 atIndex:0];
            [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
            [enc setFragmentTexture:depthRT atIndex:0];
            [enc setFragmentTexture:shadowMaps atIndex:1];
            [enc setFragmentSamplerState:shadowSampler atIndex:0];
            [enc setFragmentSamplerState:clampSampler atIndex:1];
            [enc setFragmentSamplerState:sampler atIndex:2];  // samp_ShaftMod: wrap (its coordinates scroll without bound)
            bool clockRan = false;
            for (size_t k = 0; k < shaftJobs.size(); k++) {
                ShaftJob j = shaftJobs[k];
                if (j.lightPos[3] <= 0) continue;  // no shadow map this frame: no shaft (0x4B4950 fails)
                if (const u32 li = shadowJobs[j.misc[0]].light; li < lightHidden.size() && lightHidden[li]) continue;
                if (!clockRan) {  // 0x4C8510, with the frame's first shaft
                    shaftClock += frameDt * 0.1f;
                    if (shaftClock > 100.0f) shaftClock -= 100.0f;
                    clockRan = true;
                }
                j.modParam[0] *= shaftClock;
                [enc setVertexBytes:&j length:sizeof(j) atIndex:2];
                [enc setFragmentBytes:&j length:sizeof(j) atIndex:2];
                [enc setFragmentTexture:shaftShapes[k] ? shaftShapes[k] : white atIndex:2];
                [enc setFragmentTexture:shaftMods[k] ? shaftMods[k] : white atIndex:3];
                [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:shaftIndexCount indexType:MTLIndexTypeUInt32
                               indexBuffer:shaftIndices indexBufferOffset:0];
                stats.drawCalls++;
            }
            [enc endEncoding];
            for (int pass = 0; pass < 2; pass++) {  // horizontally into the temp, vertically back
                MTLRenderPassDescriptor* bp = [MTLRenderPassDescriptor renderPassDescriptor];
                bp.colorAttachments[0].texture = pass == 0 ? shaftTempRT : shaftRT;
                bp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                bp.colorAttachments[0].storeAction = MTLStoreActionStore;
                enc = beginPass(cb, bp, pass == 0 ? "shafts: blur H" : "shafts: blur V");
                [enc setRenderPipelineState:pass == 0 ? shaftBlurH : shaftBlurV];
                // 0x4C80D0 steps both passes by 1.5 / width (known-bugs.md #17)
                const f32 step[2] = {pass == 0 ? 1.5f / f32(shaftRT.width) : 0.0f, pass == 0 ? 0.0f : 1.5f / f32(shaftRT.width)};
                [enc setFragmentBytes:step length:sizeof(step) atIndex:0];
                [enc setFragmentTexture:pass == 0 ? shaftRT : shaftTempRT atIndex:0];
                [enc setFragmentSamplerState:clampSampler atIndex:0];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [enc endEncoding];
            }
        }

        // Fog (0x4C3550, core/fog.fx tech_Fog_Smog): over the lit scene where there's geometry,
        // before the transparent draws.
        if (fu.worldFogRange[1] > 0) {
            MTLRenderPassDescriptor* gp = [MTLRenderPassDescriptor renderPassDescriptor];
            gp.colorAttachments[0].texture = hdrRT;
            gp.colorAttachments[0].loadAction = MTLLoadActionLoad;
            gp.colorAttachments[0].storeAction = MTLStoreActionStore;
            enc = beginPass(cb, gp, "fog");
            [enc setRenderPipelineState:fogPass];
            [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
            [enc setFragmentTexture:depthRT atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [enc endEncoding];
        }

        // Smog: the volumes' depths into the smog buffer, then the scene fogged by the thickness
        // in front of each pixel; forward draws read the buffer too
        if (fu.smog[2] > 0) {
            MTLRenderPassDescriptor* sp = [MTLRenderPassDescriptor renderPassDescriptor];
            sp.colorAttachments[0].texture = smogRT;
            sp.colorAttachments[0].loadAction = MTLLoadActionClear;
            sp.colorAttachments[0].storeAction = MTLStoreActionStore;
            sp.colorAttachments[0].clearColor = MTLClearColorMake(0, -vs.camera.far, 0, 0);  // (0, -settings +0xD4, 0, 0), 0x4BE2E0
            enc = beginPass(cb, sp, "smog objects");
            [enc setRenderPipelineState:smogObjectsPass];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
            [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
            [enc setFragmentTexture:depthRT atIndex:0];
            const Frustum view(vp);
            for (const DrawItem& d : smogItems) {
                if (!visible(view, d)) continue;
                struct {
                    f32 model[16];
                    f32 noise[4];
                    u32 mode[4];
                } sd{};
                std::copy(d.uniforms.model, d.uniforms.model + 16, sd.model);
                const f32 clock = std::fmod(globalTime, 1000.0f);  // the material clock (+0x84), wrapped at 1000 s
                sd.noise[0] = d.material->smogNoise[0] * 0.15915494f;
                sd.noise[1] = d.material->smogNoise[1] * clock;
                sd.noise[2] = d.material->smogNoise[2];
                sd.mode[0] = d.material->smogMode;
                [enc setVertexBytes:&sd length:sizeof(sd) atIndex:2];
                [enc setFragmentBytes:&sd length:sizeof(sd) atIndex:2];
                drawIndexed(enc, d, stats);
            }
            [enc endEncoding];
            MTLRenderPassDescriptor* fp = [MTLRenderPassDescriptor renderPassDescriptor];
            fp.colorAttachments[0].texture = hdrRT;
            fp.colorAttachments[0].loadAction = MTLLoadActionLoad;
            fp.colorAttachments[0].storeAction = MTLStoreActionStore;
            enc = beginPass(cb, fp, "smog");
            [enc setRenderPipelineState:smogFinalPass];
            [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
            [enc setFragmentTexture:smogRT atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [enc endEncoding];
        }

        // Skies (the sky renderer, view+0x2F18): after the lights and the fog, unlit, depth-tested
        // against the scene without writing depth.
        if (!skies.empty()) {
            MTLRenderPassDescriptor* sp = [MTLRenderPassDescriptor renderPassDescriptor];
            sp.colorAttachments[0].texture = hdrRT;
            sp.colorAttachments[0].loadAction = MTLLoadActionLoad;
            sp.colorAttachments[0].storeAction = MTLStoreActionStore;
            sp.depthAttachment.texture = depthRT;
            sp.depthAttachment.loadAction = MTLLoadActionLoad;
            sp.depthAttachment.storeAction = MTLStoreActionStore;
            enc = beginPass(cb, sp, "sky");
            [enc setRenderPipelineState:skyPass];
            [enc setDepthStencilState:depthDecal];  // less-equal, no depth writes
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
            [enc setFragmentSamplerState:sampler atIndex:0];
            for (const DrawItem& d : skies) {
                if (!lodShown(d)) continue;
                if (!sectorVisible(d)) continue;  // skies are items of their sectors like the rest
                const GpuMaterial& m = *d.material;
                SkyUniforms su{};
                std::copy(&m.skyConst[0][0], &m.skyConst[0][0] + 64, &su.c[0][0]);
                su.flags[0] = m.skyFlags;
                [enc setVertexBuffer:d.mesh->vertices offset:0 atIndex:0];
                DrawUniforms du = d.uniforms;
                worldViewProj(du.model, du.modelViewProj);
                [enc setVertexBytes:&du length:sizeof(DrawUniforms) atIndex:2];
                [enc setFragmentBytes:&su length:sizeof(su) atIndex:3];
                for (int i = 0; i < 4; i++) [enc setFragmentTexture:m.skyLayers[i] ? m.skyLayers[i] : white atIndex:i];
                [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:d.part->indexCount
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:d.mesh->indices
                         indexBufferOffset:d.part->firstIndex * sizeof(u32)];
                stats.drawCalls++;
            }
            [enc endEncoding];
        }

        // Forward (the transparency list, 0x4809E0): alpha-blended BasicRabbids and SplashRabbids.
        encodeForward(cb, fu, cam, frustum, frameLights, meshBlend, particleForward, particleVertices, stats);
        if (refraction) *refraction = {std::move(meshRefraction), std::move(particleRefraction), particleVertices};
        return fu;
    }

    // The post chain, from the lit scene (hdrRT) to the output.
    void encodePost(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w, u32 h,
                    const ViewSettings& vs, FrameUniforms& fu, const core::Mat4& vp, const SceneRefraction& refraction,
                    FrameStats& stats) {
        // Tone mapping into the post chain's source
        auto quadPass = [&](id<MTLTexture> target, id<MTLRenderPipelineState> pipe, id<MTLTexture> source,
                            const BloomPassUniforms* pass, id<MTLTexture> source2, const char* label) {
            MTLRenderPassDescriptor* d = [MTLRenderPassDescriptor renderPassDescriptor];
            d.colorAttachments[0].texture = target;
            d.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            d.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> e = beginPass(cb, d, label);
            [e setRenderPipelineState:pipe];
            [e setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
            if (pass) [e setFragmentBytes:pass length:sizeof(*pass) atIndex:2];
            [e setFragmentTexture:source atIndex:0];
            if (source2) [e setFragmentTexture:source2 atIndex:1];
            [e setFragmentSamplerState:clampSampler atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [e endEncoding];
        };
        quadPass(sceneRT, scenePass, hdrRT, nullptr, nil, "post: scene");
        // The post chain runs up to three passes (0x4B8830, 0x4B9120): AA, then everything
        // else, then chromatic aberration. Each reads the previous pass's output.
        id<MTLTexture> source = sceneRT;
        if (vs.effects & 0x2) {
            quadPass(aaRT, aaPass, sceneRT, nullptr, nil, "post: AA");
            source = aaRT;
        }
        // Slot 17's downscale runs when bloom or DOF needs it (effect flag 0x20000).
        if (fu.bloom[0] > 0 || fu.dof[0] > 0) encodeDownscale(quadPass, source);
        if (fu.dof[0] > 0) encodeDof(quadPass, vs);
        if (fu.bloom[0] > 0) {
            encodeBloom(quadPass, vs);
            // Lens flares are drawn by the bloom effect (0x4BAC30), so only when bloom runs.
            if (encodeLensFlares(cb, fu, vp, cam, w, h)) fu.bloom[1] = 1;
        } else {
            bloomFeedbackPrev = false;
        }
        // Refraction (slot 3, pass 1: 0x51F0A0): the perturbation texture, when the settings switch
        // the effect on and a refraction draw is in view
        if ((vs.effects & 0x8) && !noRefraction &&
            encodeRefraction(cb, fu, Frustum(vp), refraction.meshes, refraction.particles, refraction.particleVertices, stats)) {
            fu.refraction[0] = 1;
            fu.refraction[1] = (vs.refractionFlags & 2) ? 1.0f : 0.0f;  // REFRACTION_MASK
        }
        // Chromatic aberration is its own last pass (0x522120) unless nothing else runs.
        const bool mainEffects = fu.bloom[0] > 0 || fu.dof[0] > 0 || fu.post[3] > 0 || fu.post[0] != 1.0f ||
                                 fu.post[1] != 0.0f || fu.vignette[3] > 0 || fu.fullscreen[3] > 0 || fu.refraction[0] > 0;
        const bool chromaticPassOn = fu.chromatic[3] > 0 && mainEffects;
        if (chromaticPassOn) fu.chromatic[2] = 1.0f;

        // postprocess_main.fx
        MTLRenderPassDescriptor* mainPass = output;
        if (chromaticPassOn) {
            mainPass = [MTLRenderPassDescriptor renderPassDescriptor];
            mainPass.colorAttachments[0].texture = postRT;
            mainPass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            mainPass.colorAttachments[0].storeAction = MTLStoreActionStore;
        }
        id<MTLRenderCommandEncoder> enc = beginPass(cb, mainPass, "post: main");
        [enc setRenderPipelineState:chromaticPassOn ? postPassHdr : postPass];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentTexture:source atIndex:0];
        [enc setFragmentTexture:noiseTexture atIndex:1];
        [enc setFragmentTexture:vs.vignette ? vs.vignette : white atIndex:2];
        [enc setFragmentTexture:bloomRT[bloomResult] atIndex:3];
        [enc setFragmentTexture:lensRT atIndex:4];
        [enc setFragmentTexture:postDepth atIndex:5];
        [enc setFragmentTexture:dofRT atIndex:6];
        [enc setFragmentTexture:perturbationRT atIndex:7];
        [enc setFragmentSamplerState:pointWrapSampler atIndex:0];
        [enc setFragmentSamplerState:clampSampler atIndex:1];
        [enc setFragmentSamplerState:linearWrapSampler atIndex:2];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
        if (chromaticPassOn) {
            enc = beginPass(cb, output, "post: chromatic aberration");
            [enc setRenderPipelineState:chromaticPass];
            [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
            [enc setFragmentTexture:postRT atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [enc endEncoding];
        }
    }

    bool renderToPng(const Camera& cam, u32 w, u32 h, const std::string& path, u32 frames) {
        MTLTextureDescriptor* cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kColorFormat)
                                                                                      width:w height:h mipmapped:NO];
        cd.usage = MTLTextureUsageRenderTarget;
        cd.storageMode = MTLStorageModePrivate;
        id<MTLTexture> color = [device newTextureWithDescriptor:cd];

        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = color;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;

        for (u32 i = 1; i < frames; i++) {
            id<MTLCommandBuffer> warm = [queue commandBuffer];
            encode(warm, pass, cam, w, h);
            [warm commit];
        }
        id<MTLCommandBuffer> cb = [queue commandBuffer];
        encode(cb, pass, cam, w, h);
        id<MTLBuffer> readback = [device newBufferWithLength:size_t(w) * h * 4 options:MTLResourceStorageModeShared];
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        [blit copyFromTexture:color sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(w, h, 1) toBuffer:readback destinationOffset:0
          destinationBytesPerRow:w * 4 destinationBytesPerImage:size_t(w) * h * 4];
        [blit endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        if (cb.error) LOG_ERROR("frame failed: %s", cb.error.localizedDescription.UTF8String);
        if (const char* v = std::getenv("ZD_PICK")) {
            u32 px = 0, py = 0;
            if (std::sscanf(v, "%u,%u", &px, &py) == 2 && px < w && py < h) {
                std::vector<DrawItem> meshOpaque, meshMask, meshBlend, meshSfx;
                buildMeshParticles(meshOpaque, meshMask, meshBlend, meshSfx);
                meshOpaque.insert(meshOpaque.end(), meshBlend.begin(), meshBlend.end());
                pick(cam, w, h, px, py, meshOpaque);
            }
        }
        if (std::getenv("ZD_LOG_FLARES")) {  // each flare's visibility after the last frame
            const f32* v = static_cast<const f32*>(flareVisibility.contents);
            for (size_t i = 0; i < flares.size(); i++)
                LOG_INFO("flare %zu at %.1f %.1f %.1f: visibility %.3f", i, flares[i].position.x, flares[i].position.y,
                         flares[i].position.z, v[i]);
        }

        if (const char* prefix = std::getenv("ZD_ENV_DUMP")) dumpEnvCaptures(prefix);
        if (std::getenv("ZD_LIST_LODS")) {  // the levels the last frame drew
            updateLods(cam.position, cam.fovY);
            for (size_t i = 0; i < lodGroups.size(); i++) {
                const LodGroup& g = lodGroups[i];
                LOG_INFO("LOD %zu at %.1f %.1f %.1f: level %u (measure %.2f)", i, g.center.x, g.center.y, g.center.z,
                         unsigned(g.current), std::max(core::length(g.center - cam.position) - g.halfDiagonal, 0.0f) * cam.fovY);
            }
        }
        return writePng(path, readback.contents, w, h, false);
    }

    // --path: one frame per camera, committed back to back like the live window (no wait between
    // frames, so they overlap on the GPU), each copied out to its own buffer.
    bool renderSequenceToPngs(const std::vector<Camera>& cams, u32 w, u32 h, const std::vector<std::string>& paths,
                              const std::function<void(size_t)>& beforeFrame) {
        MTLTextureDescriptor* cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kColorFormat)
                                                                                      width:w height:h mipmapped:NO];
        cd.usage = MTLTextureUsageRenderTarget;
        cd.storageMode = MTLStorageModePrivate;
        std::vector<id<MTLBuffer>> readbacks;
        id<MTLCommandBuffer> last = nil;
        for (size_t i = 0; i < cams.size(); i++) {
            const Camera& cam = cams[i];
            if (beforeFrame) beforeFrame(i);
            id<MTLTexture> color = [device newTextureWithDescriptor:cd];  // like a new drawable each frame
            MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture = color;
            pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            pass.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLCommandBuffer> cb = [queue commandBuffer];
            encode(cb, pass, cam, w, h);
            id<MTLBuffer> readback = [device newBufferWithLength:size_t(w) * h * 4 options:MTLResourceStorageModeShared];
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            [blit copyFromTexture:color sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(w, h, 1) toBuffer:readback destinationOffset:0
              destinationBytesPerRow:w * 4 destinationBytesPerImage:size_t(w) * h * 4];
            [blit endEncoding];
            [cb commit];
            readbacks.push_back(readback);
            last = cb;
        }
        if (last) [last waitUntilCompleted];
        bool ok = true;
        for (size_t i = 0; i < readbacks.size() && i < paths.size(); i++) ok &= writePng(paths[i], readbacks[i].contents, w, h, false);
        return ok;
    }

    void captureOutput(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* pass, const std::string& path) {
        id<MTLTexture> color = pass.colorAttachments[0].texture;
        const u32 w = u32(color.width), h = u32(color.height);
        id<MTLBuffer> readback = [device newBufferWithLength:size_t(w) * h * 4 options:MTLResourceStorageModeShared];
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        [blit copyFromTexture:color sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(w, h, 1) toBuffer:readback destinationOffset:0
          destinationBytesPerRow:w * 4 destinationBytesPerImage:size_t(w) * h * 4];
        [blit endEncoding];
        const std::string file = path;  // a copy: the block would capture the reference
        [cb addCompletedHandler:^(id<MTLCommandBuffer>) {
            if (!writePng(file, readback.contents, w, h, false)) LOG_ERROR("capture: can't write %s", file.c_str());
        }];
    }

    // PNG from 8-bit pixels: BGRA (the colour format) or RGBA.
    static bool writePng(const std::string& path, void* pixels, u32 w, u32 h, bool rgba) {
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        const CGBitmapInfo info = rgba ? CGBitmapInfo(kCGImageAlphaNoneSkipLast) | CGBitmapInfo(kCGBitmapByteOrder32Big)
                                       : CGBitmapInfo(kCGImageAlphaNoneSkipFirst) | CGBitmapInfo(kCGBitmapByteOrder32Little);
        CGContextRef ctx = CGBitmapContextCreate(pixels, w, h, 8, w * 4, cs, info);
        CGImageRef img = CGBitmapContextCreateImage(ctx);
        NSURL* url = [NSURL fileURLWithPath:@(path.c_str())];
        CGImageDestinationRef dest = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
        bool ok = dest != nullptr;
        if (dest) {
            CGImageDestinationAddImage(dest, img, nullptr);
            ok = CGImageDestinationFinalize(dest);
            CFRelease(dest);
        }
        CGImageRelease(img);
        CGContextRelease(ctx);
        CGColorSpaceRelease(cs);
        return ok;
    }

    // ZD_ENV_DUMP=prefix (debug): each environment light's captured cube as rows of the faces
    // +X -X +Y -Y +Z -Z, one row per level (enlarged), to <prefix><light index>.png.
    void dumpEnvCaptures(const std::string& prefix) {
        const u32 s = kEnvCaptureSize;
        for (const EnvLight& e : envLights) {
            if (e.baked || e.pool < 0 || envPool[e.pool].serial != e.serial) continue;
            std::vector<u8> image(size_t(s) * 6 * s * 5 * 4);
            for (u32 m = 0; m < 5; m++) {
                const u32 n = s >> m;
                id<MTLBuffer> buf = [device newBufferWithLength:size_t(n) * n * 4 * 6 options:MTLResourceStorageModeShared];
                id<MTLCommandBuffer> cb = [queue commandBuffer];
                id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
                for (u32 f = 0; f < 6; f++) {
                    [blit copyFromTexture:envPool[e.pool].texture sourceSlice:f sourceLevel:m sourceOrigin:MTLOriginMake(0, 0, 0)
                               sourceSize:MTLSizeMake(n, n, 1) toBuffer:buf destinationOffset:size_t(f) * n * n * 4
                      destinationBytesPerRow:n * 4 destinationBytesPerImage:size_t(n) * n * 4];
                }
                [blit endEncoding];
                [cb commit];
                [cb waitUntilCompleted];
                const u8* src = static_cast<const u8*>(buf.contents);
                for (u32 f = 0; f < 6; f++)
                    for (u32 y = 0; y < s; y++)
                        for (u32 x = 0; x < s; x++)
                            std::memcpy(&image[((size_t(m) * s + y) * s * 6 + f * s + x) * 4],
                                        src + (size_t(f) * n * n + size_t(y >> m) * n + (x >> m)) * 4, 4);
            }
            const std::string path = prefix + std::to_string(e.light) + ".png";
            if (writePng(path, image.data(), s * 6, s * 5, true)) LOG_INFO("renderer: %s's capture in %s", e.name.c_str(), path.c_str());
        }
    }
};

Renderer::Renderer(void* device, const std::string& shaderDir)
    : impl_(std::make_unique<Impl>((__bridge id<MTLDevice>)device, shaderDir)) {}

Renderer::~Renderer() = default;

void Renderer::setScene(const k3d::Scene& scene, k3d::Assets& assets) { impl_->setScene(scene, assets); }

void Renderer::setTorch(u32 mode) { impl_->torchMode = std::min(mode, 2u); }

void Renderer::advance(f32 dt) { impl_->advance(dt); }

const std::string& Renderer::sectorStatus() const { return impl_->sectorStatus; }

void Renderer::setParticles(const vfx::ParticleWorld* world, k3d::Assets& assets) { impl_->setParticles(world, assets); }

FrameStats Renderer::encode(void* commandBuffer, void* pass, const Camera& camera, u32 width, u32 height) {
    return impl_->encode((__bridge id<MTLCommandBuffer>)commandBuffer, (__bridge MTLRenderPassDescriptor*)pass, camera,
                         width, height);
}

void Renderer::captureOutput(void* commandBuffer, void* pass, const std::string& path) {
    impl_->captureOutput((__bridge id<MTLCommandBuffer>)commandBuffer, (__bridge MTLRenderPassDescriptor*)pass, path);
}

bool Renderer::renderToPng(const Camera& camera, u32 width, u32 height, const std::string& path, u32 frames) {
    return impl_->renderToPng(camera, width, height, path, frames);
}

bool Renderer::renderSequenceToPngs(const std::vector<Camera>& cameras, u32 width, u32 height,
                                    const std::vector<std::string>& paths, const std::function<void(size_t)>& beforeFrame) {
    return impl_->renderSequenceToPngs(cameras, width, height, paths, beforeFrame);
}

}  // namespace render
