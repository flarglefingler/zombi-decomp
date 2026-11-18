#pragma once

// The renderer's shared GPU-side types: the per-frame and per-draw constant blocks, the lights, the view frustum, the
// target pixel formats and the sizes every pass shares, the mesh buffers and the options.

#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"
#include "Gear/Math/Math.h"
#include "K3D/Textures.h"
#include "K3D/Scene.h"
#include "Particles/ParticleSystem.h"

namespace Host::Render {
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
    f32 bloom[4];  // x: 1 = ENABLE_BLOOM, y: 1 = ENABLE_LENSFLARE, z: 1 = ENABLE_BLOOM_DEPTH_FOG
    f32 chromatic[4];  // chromaticAberrationParams.f4_Param0: x green scale, y blue scale; w: 1 = on
    f32 cameraForward[4];  // xyz: for view depth (GBufferZRead)
    f32 fogCoef[4];  // bloomDepthFogParams.curveCoefDir
    f32 fogOffset[4];  // bloomDepthFogParams.curveOffset
    f32 fogParams[4];  // bloomDepthFogParams.params: saturation, bloom merge scale, density, strength
    f32 zoomBlur[4];  // x: ENABLE_ZOOMBLUR
    f32 dof[4];  // x: 1 = ENABLE_DOF
    f32 fullscreen[4];  // f4_FullscreenColorParams: rgba / 255 (a = 0: off)
    f32 aaWeights[4];  // ED_ps_Param: xyz normalised luminance weights, w threshold
    f32 aaParams[4];  // ES_ps_Param: x direction step, y z weight, z: 1 = show edges
    f32 worldFog[4];  // f4_FogColor: rgb (bytes / 255), w = log2(1 - density / 10000)
    f32 worldFogRange[4];  // x: 1 - max fog, y: 1 = fog on
    f32 remap[16][4];  // colour remap, 16 steps per channel (8-bit, like the original)
    u32 counts[4];
    f32 time[4];  // x: global time (Trans_VS_Global.f4_Ambient.w)
    f32 smog[4];
    f32 smogNearPlane[4];
    f32 fillColor[4];
    f32 refraction[4];  // x: 1 = ENABLE_REFRACTION, y: 1 = REFRACTION_MASK
    f32 zBufferParam[4];  // ps_ZBufferParam.f4_NearFarParam: view depth = x / (depth - y)
    f32 mask[4];  // the PostProcessMask's readers (0x4B9120): x COLOREMAP_USE_MASK (the remap and the desaturation read

    // r), y BOXBLUR_USE_MASK (g), z FULLSCREENCOLOR_USE_MASK (b), w: the fullscreen colour is left out
    f32 postExtra[4];  // x: ENABLE_VIGNETTING_BLEND (the old texture is read as samp_VignettingPrevious),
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

    explicit Frustum(const Gear::Mat4& vp) {
        auto row = [&vp](int r, int k) { return vp.at(r, k); };
        for (int k = 0; k < 4; k++) {
            planes[0][k] = row(3, k) + row(0, k);  // left
            planes[1][k] = row(3, k) - row(0, k);  // right
            planes[2][k] = row(3, k) + row(1, k);  // bottom
            planes[3][k] = row(3, k) - row(1, k);  // top
            planes[4][k] = row(2, k);  // near
            planes[5][k] = row(3, k) - row(2, k);  // far
        }

        for (auto& p : planes) {
            const f32 len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            for (f32& c : p) c /= len;
        }
    }

    bool overlaps(Gear::Vec3 center, f32 radius) const {
        for (const auto& p : planes) {
            if (p[0] * center.x + p[1] * center.y + p[2] * center.z + p[3] < -radius) return false;
        }

        return true;
    }

    bool overlapsBox(Gear::Vec3 lo, Gear::Vec3 hi) const {
        for (const auto& p : planes) {  // the box corner furthest along the plane's normal
            const f32 x = p[0] >= 0 ? hi.x : lo.x, y = p[1] >= 0 ? hi.y : lo.y, z = p[2] >= 0 ? hi.z : lo.z;
            if (p[0] * x + p[1] * y + p[2] * z + p[3] < 0) return false;
        }

        return true;
    }
};

constexpr MTLPixelFormat kAlbedoFormat = MTLPixelFormatRGBA8Unorm;

constexpr MTLPixelFormat kNormalFormat = MTLPixelFormatRGBA16Float;

constexpr MTLPixelFormat kPrecompFormat = MTLPixelFormatRGBA16Float;

constexpr MTLPixelFormat kLightParamsFormat = MTLPixelFormatRGBA8Unorm;

constexpr MTLPixelFormat kHdrFormat = MTLPixelFormatRGBA16Float;

constexpr MTLPixelFormat kPackedFormat = MTLPixelFormatRGB10A2Unorm;  // A2R10G10B10, colour / 4

constexpr MTLPixelFormat kLdrFormat = MTLPixelFormatRGBA8Unorm;  // A8R8G8B8 (bloom, DOF)

constexpr f32 kMaxRgb10a2Range = 4.0f;  // postprocess/hdr.fxh

constexpr MTLPixelFormat kShadowFormat = MTLPixelFormatDepth32Float;

// The G-buffer's stencil (the D3D depth buffer's D24S8 stencil), a target of its own beside the
// depth: the G-buffer's draws mark it (DrawItem::stencil) and the texture projectors test it
constexpr MTLPixelFormat kStencilFormat = MTLPixelFormatStencil8;

constexpr u32 kShadowSize = 1024;

// shaders/lighting/deferredLight.metal: the environment lights drawn per frame (0x4B1980)
constexpr u32 kMaxEnvMaps = 10;

constexpr u32 kEnvCaptureSize = 128;  // RenderTargetID_EnvLight's first level (0x4B2C90)

constexpr u32 kMaxSpotMasks = 8;  // shaders/include/Shadows.h

// Deliberate differences from the PC build, each logged in docs/deviations.md.
struct RenderOptions {
    // replace the PC build's blank LGT_vignette with vignette_DA (the Wii U look): ZD_RESTORE_VIGNETTE=1; off by default, as retail PC (deviation #1 retired 2026-11-14)
    bool restoreVignette = false;

    // use normal maps in the G-buffer like the Wii U (ZD_PC_NORMALS=1 for the PC's vertex normals)
    bool normalMaps = true;

    // enhancement, off: stretch the PC's faint lens dirt texture (ZD_RESTORE_LENS_DIRT=1)
    bool restoreLensDirt = false;
    f32 lensDirtStrength = 1;  // multiplies the restored dirt (ZD_LENS_DIRT_STRENGTH)
};

constexpr f32 kMiddleGray = 0.72f;  // postprocess/hdr.fxh MIDDLE_GRAY

constexpr f32 kLumWhite = 1.5f;  // postprocess/hdr.fxh LUM_WHITE

struct GpuMesh {
    id<MTLBuffer> vertices;
    id<MTLBuffer> indices;
    std::vector<LyN::K3D::MeshPart> parts;
    id<MTLBuffer> blend;  // a skinned mesh's k3d::BlendVertex stream (visual_items.mm), nil otherwise
};

// shaders/material/skyMat.metal SkyUniforms
struct SkyUniforms {
    f32 c[16][4];
    u32 flags[4];
};

}  // namespace detail
}  // namespace Host::Render
