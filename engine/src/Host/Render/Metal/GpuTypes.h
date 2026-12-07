#pragma once

// The renderer's shared GPU-side types: the structs that the shaders read byte for byte (the per-frame constant
// block, the per-draw constant block, a light, the sky's block), the view frustum, the pixel formats of the render
// targets and the sizes every pass shares, a mesh's buffers and the options that differ from the PC build.
//
// A struct's field order is the layout the shader reads: it must match the shader's struct (the file named in the
// comment above each one, under engine/shaders). Used by every Metal .mm of the renderer, through RendererImpl.h.

#import <Metal/Metal.h>

#include <cmath>
#include <cstddef>
#include <vector>

#include "Gear/Types.h"
#include "Gear/Math/Math.h"
#include "K3D/Visual/Visual.h"

namespace Host::Render {
namespace detail {

// The colour remap's steps per channel (8-bit, like the original): FrameUniforms::remap, ViewSettings::remapLut
constexpr u32 kRemapSteps = 16;

// The sky's PS_ElemConst registers c0..c15 (0x4D6740): SkyUniforms::c, GpuMaterial::skyConst
constexpr u32 kSkyConstRegisters = 16;

// The light indices of a draw's forward lights (DrawUniforms::forwardLights, SfxUniforms::lights,
// ProjUniforms::lights, ForwardLights::index): three uint4 in the shaders
constexpr u32 kForwardLightIndexWords = 12;

// Must match shaders/include/CommonReg.hlsli.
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
    f32 remap[kRemapSteps][4];  // colour remap, 16 steps per channel (8-bit, like the original)
    u32 counts[4];
    f32 time[4];  // x: global time (Trans_VS_Global.f4_Ambient.w)
    f32 smog[4];
    f32 smogNearPlane[4];
    f32 fillColor[4];
    f32 refraction[4];  // x: 1 = ENABLE_REFRACTION, y: 1 = REFRACTION_MASK
    f32 zBufferParam[4];  // ps_ZBufferParam.f4_NearFarParam: view depth = x / (depth - y)

    // the PostProcessMask's readers (0x4B9120): x COLOREMAP_USE_MASK (the remap and the desaturation read r),
    // y BOXBLUR_USE_MASK (g), z FULLSCREENCOLOR_USE_MASK (b), w: the fullscreen colour is left out
    f32 mask[4];

    // x: ENABLE_VIGNETTING_BLEND (the old texture is read as samp_VignettingPrevious),
    // y: ENABLE_REMANENCE (the accumulation buffer is read as samp_Remanence)
    f32 postExtra[4];
};

// Must match shaders/include/CommonReg.hlsli (DrawUniforms)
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
    f32 materialUv[2][4];  // BasicOpaque mat_UV1, matching CommonReg.hlsli
    f32 decalDiffuse[4];
    f32 decalSpecular[4];
    f32 decalAlpha[4];
    f32 decalFade[4];
    u32 forward[4];
    u32 forwardLights[kForwardLightIndexWords];
    u32 forwardCounts[4];
};

// Must match shaders/include/CommonReg.hlsli (GpuLight): one light of the frame's light list, which the deferred, forward
// and culling shaders read
struct GpuLight {
    f32 position[4];
    f32 color[4];
    f32 info[4];
    f32 direction[4];
    f32 normalAtt[4];
    u32 misc[4];
    f32 shadowViewProj[16];
};

// The three structs above exist twice, here and in shaders/include/CommonReg.hlsli, and the shaders read ours byte for byte.
// The sizes and the last member's offset are what `spirv-cross --reflect` reports for the build's SPIR-V (the `frame` and
// `draw` blocks of rabbids/basic/FW_ps_Main.spv, the `lights` array stride of lighting/deferredLight/ps_Main_Lighting2D.spv),
// the layout a Vulkan backend binds the same structs with (docs/after-finishing/vulkan-backend.md 3.4): a field added to one
// side and not the other stops the build here.
static_assert(sizeof(FrameUniforms) == 896, "FrameUniforms: the shaders' `frame` block is 896 bytes");
static_assert(offsetof(FrameUniforms, postExtra) == 880,
              "FrameUniforms::postExtra: the shaders' last member is at 880");
static_assert(sizeof(DrawUniforms) == 528, "DrawUniforms: the shaders' `draw` block is 528 bytes");
static_assert(offsetof(DrawUniforms, forwardCounts) == 512,
              "DrawUniforms::forwardCounts: the shaders' last member is at 512");
static_assert(sizeof(GpuLight) == 160, "GpuLight: the shaders' light array has a 160 byte stride");
static_assert(offsetof(GpuLight, shadowViewProj) == 96, "GpuLight::shadowViewProj: the shaders' last member is at 96");

// A view's clip volume as six planes (xyz: normal pointing in, w: offset), from its
// view-projection with Metal's 0..1 depth.
struct Frustum {
    static constexpr int kPlaneCount = 6;

    f32 planes[kPlaneCount][4];

    explicit Frustum(const Gear::Mat4& vp) {
        auto row = [&vp](int rowIndex, int column) { return vp.at(rowIndex, column); };
        for (int k = 0; k < 4; k++) {
            planes[0][k] = row(3, k) + row(0, k);  // left
            planes[1][k] = row(3, k) - row(0, k);  // right
            planes[2][k] = row(3, k) + row(1, k);  // bottom
            planes[3][k] = row(3, k) - row(1, k);  // top
            planes[4][k] = row(2, k);  // near
            planes[5][k] = row(3, k) - row(2, k);  // far
        }

        for (auto& plane : planes) {
            const f32 length = std::sqrt(plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
            for (f32& component : plane) component /= length;
        }
    }

    bool overlaps(Gear::Vec3 center, f32 radius) const {
        for (const auto& plane : planes) {
            if (plane[0] * center.x + plane[1] * center.y + plane[2] * center.z + plane[3] < -radius) return false;
        }

        return true;
    }

    bool overlapsBox(Gear::Vec3 lo, Gear::Vec3 hi) const {
        for (const auto& plane : planes) {  // the box corner furthest along the plane's normal
            const f32 x = plane[0] >= 0 ? hi.x : lo.x;
            const f32 y = plane[1] >= 0 ? hi.y : lo.y;
            const f32 z = plane[2] >= 0 ? hi.z : lo.z;

            if (plane[0] * x + plane[1] * y + plane[2] * z + plane[3] < 0) return false;
        }

        return true;
    }
};

// The pixel formats of the render targets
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

// The bit a G-buffer draw marks (reference 0x01, 0x81 for a texture projector's draw), which the fog quad's state tests
// with the mark it puts on its own pixels (bit 1): 0x4C3550, 0x518F50, 0x5190E0
constexpr u32 kStencilGBufferBit = 0x01;

constexpr u32 kShadowSize = 1024;

// shaders/lighting/deferredLight.hlsl: the environment lights drawn per frame (0x4B1980)
constexpr u32 kMaxEnvMaps = 10;

constexpr u32 kEnvCaptureSize = 128;  // RenderTargetID_EnvLight's first level (0x4B2C90)

constexpr u32 kMaxSpotMasks = 8;  // shaders/include/Shadows.hlsli

// Deliberate differences from the PC build, each logged in docs/deviations.md.
struct RenderOptions {
    // replace the PC build's blank LGT_vignette with vignette_DA (the Wii U look): ZD_RESTORE_VIGNETTE=1; off by
    // default, as retail PC (deviation #1 retired 2026-11-14)
    bool restoreVignette = false;

    // use normal maps in the G-buffer like the Wii U (ZD_PC_NORMALS=1 for the PC's vertex normals)
    bool normalMaps = true;

    // enhancement, off: stretch the PC's faint lens dirt texture (ZD_RESTORE_LENS_DIRT=1)
    bool restoreLensDirt = false;
    f32 lensDirtStrength = 1;  // multiplies the restored dirt (ZD_LENS_DIRT_STRENGTH)
};

constexpr f32 kMiddleGray = 0.72f;  // postprocess/hdr.fxh MIDDLE_GRAY
constexpr f32 kLumWhite = 1.5f;  // postprocess/hdr.fxh LUM_WHITE

// A mesh's GPU buffers and its parts
struct GpuMesh {
    id<MTLBuffer> vertices;
    id<MTLBuffer> indices;
    std::vector<LyN::K3D::MeshPart> parts;
    id<MTLBuffer> blend;  // a skinned mesh's k3d::BlendVertex stream (visual_items.mm), nil otherwise
};

// shaders/material/skyMat.hlsl SkyUniforms
struct SkyUniforms {
    f32 c[kSkyConstRegisters][4];
    u32 flags[4];
};

}  // namespace detail
}  // namespace Host::Render
