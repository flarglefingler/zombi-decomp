// Shadows, the Metal half: the passes that draw the spot lights' shadow maps and the sun's cascaded shadow with its
// screen mask, and the shadow map array's texture.
//   - the pass that draws the spot maps (renderShadowMaps)
//   - the sun's pass into the sun shadow buffer (0x4B3F30, renderSunShadowMap)
// What is decided about the maps (levels, casters, hashes, the sun's pick and cascades) is Render/Shadows/Shadows.cpp.
// Specified by docs/gameplay/weather.md 6 (the thunder sun); the shaders are lighting/shadowMap.hlsl,
// lighting/deferredLight.hlsl and lighting/shadowFiltering.hlsl.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Render/Metal/Device.h"
#include "Render/Metal/RendererImpl.h"
#include "K3D/SunCascades.h"
#include "K3D/WorldVisuals.h"

namespace Host::Render {

namespace {

// [I] The light's push away from itself that is `15 x the bias` (u.light w); the constant is the shadow shader's own
constexpr f32 kSpotShadowLightPushScale = 15.0f;

// 0x4B4BA0: the mini targets are a quarter of the mask's size, each side rounded up to a multiple of 16; the edge pass's
// pixel shift (VS_SunLR.f4_PixelShift zw) is half a texel
constexpr f32 kSunMiniScale = 0.25f;
constexpr u32 kSunMiniRounding = 15;
constexpr f32 kHalfPixel = 0.5f;

// 0x4B4290's +0x50.. block -> 0x5A8770: c9 = (+0xD4 x 5, 1, 0, +0xDC x 0.2) and a slope-scaled depth bias of
// +0xD8 x 500
constexpr f32 kSunBiasBaseGain = 5.0f;
constexpr f32 kSunBiasDistGain = 0.2f;
constexpr f32 kSunBiasSlopeGain = 500.0f;

// An axis (row) of a placed light's matrix: 0x506E10's +0x20 X, +0x30 Y, +0x40 Z (the same as in Shadows/Shadows.cpp)
Gear::Vec3 row(const Gear::Mat4& m, int axis) { return {m.m[axis * 4], m.m[axis * 4 + 1], m.m[axis * 4 + 2]}; }

}  // namespace

// Spot shadow maps: their levels, the spinning lights' cameras, and the casters' draws.
id<MTLTexture> Renderer::Impl::makeShadowMaps(u32 slices) {
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor new];
    descriptor.textureType = MTLTextureType2DArray;
    descriptor.pixelFormat = kShadowFormat;
    descriptor.width = kShadowSize;
    descriptor.height = kShadowSize;
    descriptor.arrayLength = std::max(slices, 1u);
    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    descriptor.storageMode = MTLStorageModePrivate;

    return [device newTextureWithDescriptor:descriptor];
}

// makeShadowMaps() for a plain C++ file (MetalForPlainCpp.h), which takes the one reference of the new texture
void* Renderer::Impl::makeShadowMapsOwned(u32 slices) { return (__bridge_retained void*)makeShadowMaps(slices); }

void Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer> commandBuffer, FrameStats& stats) {
    frameBuffers.attach(shFrameStamp, commandBuffer);  // the palettes this frame made are free again once it completes
    for (size_t slice = 0; slice < shadowJobs.size(); slice++) {
        ShadowJob& job = shadowJobs[slice];
        if (!job.redraw || !shadowLightCollected(job)) continue;  // (a light the lists leave out keeps its redraw)
        job.redraw = false;
        job.drawnSignature = job.signature;
        job.drawn = true;

        // The casters: the items whose sectors this map's traversal reached (updateShadowCasters)
        const LyN::K3D::SectorView& reachedSectors = job.sectors;
        if (debug.logSectors && sectorSystem && !sectorSystem->empty() && library) {  // ZD_LOG_SECTORS
            size_t keptCount = 0;
            size_t totalCount = 0;
            auto count = [&](const DrawItem& item) {
                if (!lodShown(item)) return;
                totalCount++;
                keptCount += casterKept(item, reachedSectors);
            };

            for (const DrawItem& item : shadowSolid) count(item);
            for (const DrawItem& item : shadowMasked) count(item);
            for (const SfxCaster& caster : shadowSfx) count(caster.item);
            Gear::traceWrite(Gear::Channel::Sectors, "shadow map of %s: %s; %zu of %zu casters\n",
                             job.light < lightObjects.size() ? library->nameOf(lightObjects[job.light]).c_str() : "?",
                             sectorSystem->describe(job.sectors).c_str(), keptCount, totalCount);
        }

        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.depthAttachment.texture = shadowMaps;
        pass.depthAttachment.slice = slice;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.depthAttachment.clearDepth = 1.0;
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "shadow map");
        [encoder setViewport:(MTLViewport){0, 0, double(job.resolution), double(job.resolution), 0, 1}];
        EncoderState& state = EncoderState::of(encoder);  // (this pass's: every set on it goes through the cache)
        state.pipeline(shadow);
        state.depthStencil(depthWrite);
        state.cullMode(MTLCullModeNone);
        const f32 bias = job.biasTexels / f32(job.resolution);  // +0xD4 = +0xD8
        [encoder setDepthBias:0.0f slopeScale:bias clamp:0.0f];

        ShadowUniforms uniforms{};
        copyMatrix(job.viewProj, uniforms.viewProj);
        uniforms.light[0] = job.position.x;
        uniforms.light[1] = job.position.y;
        uniforms.light[2] = job.position.z;
        uniforms.light[3] = kSpotShadowLightPushScale * bias;
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];

        // A caster's render instance scales the push and the slope bias by its own factor (0x5A6580 -> 0x5A8770: the
        // .vii's +0xA4, 1 for nearly every instance): the state is set again only when the factor changes
        f32 appliedFactor = 1.0f;
        auto biasFactorApply = [&](f32 factor) {
            if (factor == appliedFactor) return;
            appliedFactor = factor;
            uniforms.light[3] = kSpotShadowLightPushScale * bias * factor;
            [encoder setDepthBias:0.0f slopeScale:bias * factor clamp:0.0f];
            [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];
        };

        // The casters (see the draw list build): depth batches and the flagged materials'
        // solid layers, then the alpha-tested ones, then the SplashRabbids ones with their own
        // shader or a mask
        for (const DrawItem& item : shadowSolid) {
            if (!lodShown(item) || !casterKept(item, reachedSectors)) continue;
            biasFactorApply(item.spotShadowBiasFactor);
            drawItem(encoder, item, stats, false);
        }

        state.pipeline(shadowMask);
        state.fragmentSampler(sampler, 0);
        for (const DrawItem& item : shadowMasked) {
            if (!lodShown(item) || !casterKept(item, reachedSectors)) continue;
            biasFactorApply(item.spotShadowBiasFactor);
            drawItem(encoder, item, stats, true);
        }

        // The run-time objects' visuals that cast (visual_items.mm; the first-person body's lower
        // body while it shows), skinned with this frame's palettes
        // (ZD_LOG_ITEMS: whether this map keeps each of them: one of their sectors reached from
        // the camera with their sphere inside the volume it's seen through, the map's frustum)
        auto logCaster = [&](const DrawItem& item, bool kept, const char* how) {
            if (debug.logItems.empty() || !logItem(item.objectKey)) return;
            Gear::traceWrite(
                Gear::Channel::Items, "shadow map of %s (%u texels): item %s part %td (%s) %s\n",
                library && job.light < lightObjects.size() ? library->nameOf(lightObjects[job.light]).c_str() : "?",
                job.resolution, library ? library->nameOf(item.objectKey).c_str() : "?",
                item.part - item.mesh->parts.data(), how, kept ? "drawn" : "culled");
        };

        for (const DrawItem& item : itemShadowSolid) {
            const bool kept = sectorVisible(item, reachedSectors);
            logCaster(item, kept, item.spotShadow == 1 ? "depth batch" : "solid");
            if (!kept) continue;
            state.pipeline(item.palette ? shadowSkinned : shadow);
            biasFactorApply(item.spotShadowBiasFactor);
            drawVisualItem(encoder, item, stats, false, job.resolution, job.resolution);
        }

        for (const DrawItem& item : itemShadowMasked) {
            const bool kept = sectorVisible(item, reachedSectors);
            logCaster(item, kept, "masked");
            if (!kept) continue;
            state.pipeline(item.palette ? shadowMaskSkinned : shadowMask);
            biasFactorApply(item.spotShadowBiasFactor);
            drawVisualItem(encoder, item, stats, true, job.resolution, job.resolution);
        }

        if (!shadowSfx.empty()) {
            state.pipeline(shadowSfxPass);
            SfxShadowUniforms sfxShadowUniforms{};
            std::copy(uniforms.viewProj, uniforms.viewProj + 16, sfxShadowUniforms.viewProj);
            sfxShadowUniforms.time[0] = globalTime;
            for (const SfxCaster& caster : shadowSfx) {
                const DrawItem& item = caster.item;
                if (!lodShown(item) || !casterKept(item, reachedSectors)) continue;
                biasFactorApply(item.spotShadowBiasFactor);
                std::copy(uniforms.light, uniforms.light + 4, sfxShadowUniforms.light);
                const SfxMaterial& material = *item.material->sfx;
                sfxShadowUniforms.mode[0] = caster.mode;
                sfxShadowUniforms.mode[1] =
                    item.material->shadowMask ? 1 : 0;  // 0x5A7E40 with a mask: its pixel shader too
                const SfxUniforms casterUniforms = sfxUniforms(material, item.uniforms, ForwardLights{}, false);
                [encoder setVertexBytes:&sfxShadowUniforms length:sizeof(sfxShadowUniforms) atIndex:1];
                [encoder setFragmentBytes:&sfxShadowUniforms length:sizeof(sfxShadowUniforms) atIndex:1];
                [encoder setVertexBytes:&casterUniforms length:sizeof(casterUniforms) atIndex:2];
                state.fragmentTexture(material.diffuse ? material.diffuse : white, 0);
                drawIndexedCached(encoder, item, stats);
            }
        }

        [encoder endEncoding];
    }

    shadowsDirty = false;
}

// The sun buffer's cascades (0x4B3F30 -> 0x4B3A90 per cascade redrawn, 0x4B4570 -> 0x4B4720): the
// viewport's depth cleared to 1, then the casters the cascade's collection kept, with the ortho
// bias (0x4B4290's +0x50.. block -> 0x5A8770: c9 = (+0xD4 x 5, 1, 0, +0xDC x 0.2) and a slope-scaled
// depth bias of +0xD8 x 500, each x the per-draw factor, taken as 1 as for the spots). The casters
// are the spot maps' lists (renderShadowMaps).
//
// Kept whole: it is one render pass, and every call on its encoder has to keep its place.
void Renderer::Impl::renderSunShadowMap(id<MTLCommandBuffer> commandBuffer, const Camera& camera, FrameStats& stats) {
    const bool fresh = !sun.map;
    if (fresh) {
        MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kShadowFormat
                                                                                              width:kSunShadowWidth
                                                                                             height:kSunShadowHeight
                                                                                          mipmapped:NO];

        descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        descriptor.storageMode = MTLStorageModePrivate;
        sun.map = [device newTextureWithDescriptor:descriptor];
    }

    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = sun.map;
    pass.depthAttachment.loadAction = fresh ? MTLLoadActionClear : MTLLoadActionLoad;
    pass.depthAttachment.clearDepth = 1.0;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "sun shadow map");
    [encoder setCullMode:MTLCullModeNone];
    const Gear::Vec3 cameraForward = camera.forward();
    const Gear::Vec3 lightDirection = row(sun.light.placed.transform, 1);
    for (u32 i = 0; i < sun.cascadeCount; i++) {
        const SunCascade& cascade = sun.cascades[i];
        if (!sun.update[i]) continue;

        // The cascade's viewport: cleared to depth 1 by a full-screen triangle that always writes
        [encoder setViewport:(MTLViewport){0, double(cascade.viewportY), double(kSunShadowWidth),
                                           double(kSunShadowWidth), 0, 1}];
        [encoder setRenderPipelineState:sunClearPass];
        [encoder setDepthStencilState:depthAlwaysWrite];
        [encoder setDepthBias:0.0f slopeScale:0.0f clamp:0.0f];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];

        [encoder setDepthStencilState:depthWrite];
        [encoder setDepthBias:0.0f slopeScale:cascade.biasSlope * kSunBiasSlopeGain clamp:0.0f];
        ShadowUniforms uniforms{};
        copyMatrix(cascade.viewProj, uniforms.viewProj);
        uniforms.ortho[0] = lightDirection.x;
        uniforms.ortho[1] = lightDirection.y;
        uniforms.ortho[2] = lightDirection.z;
        uniforms.ortho[3] = 1.0f;

        // f4_WorldUserView_TransformZ_Pos: the player's camera's view depth
        uniforms.cameraZ[0] = cameraForward.x;
        uniforms.cameraZ[1] = cameraForward.y;
        uniforms.cameraZ[2] = cameraForward.z;
        uniforms.cameraZ[3] = -Gear::dot(cameraForward, camera.position);
        uniforms.bias[0] = cascade.biasBase * kSunBiasBaseGain;
        uniforms.bias[1] = 1.0f;
        uniforms.bias[3] = cascade.biasDist * kSunBiasDistGain;
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];

        const Frustum frustum(cascade.viewProj);
        auto cascadeKeeps = [&](const DrawItem& item) {
            if (!casterKept(item, cascade.sectors)) return false;

            // 0x4A2230 (0x47D820): a sector's items are sorted by view distance and those below the cascade's
            // least (+0x11C, view +0x2D4) / the view's scale (+0x2F0) are left out; the cascade's collection
            // has flag 0x11, so no item's own far distance applies (the view is orthographic: the scale is the
            // settings' +0xE0 / 100)
            if (debug.viewDistances && item.viewDistance < cascade.sizeThreshold / objectDistanceScale) return false;

            return !cascade.sectors.everything || frustum.overlaps(item.center, item.radius);
        };

        [encoder setRenderPipelineState:shadow];
        for (const DrawItem& item : shadowSolid) {
            if (lodShown(item) && cascadeKeeps(item)) drawItem(encoder, item, stats, false);
        }

        [encoder setRenderPipelineState:shadowMask];
        [encoder setFragmentSamplerState:sampler atIndex:0];
        for (const DrawItem& item : shadowMasked) {
            if (lodShown(item) && cascadeKeeps(item)) drawItem(encoder, item, stats, true);
        }

        for (const DrawItem& item : itemShadowSolid) {
            if (!cascadeKeeps(item)) continue;
            [encoder setRenderPipelineState:item.palette ? shadowSkinned : shadow];
            drawVisualItem(encoder, item, stats, false, kSunShadowWidth, kSunShadowWidth, cascade.viewportY);
        }

        for (const DrawItem& item : itemShadowMasked) {
            if (!cascadeKeeps(item)) continue;
            [encoder setRenderPipelineState:item.palette ? shadowMaskSkinned : shadowMask];
            drawVisualItem(encoder, item, stats, true, kSunShadowWidth, kSunShadowWidth, cascade.viewportY);
        }

        if (!shadowSfx.empty()) {
            [encoder setRenderPipelineState:shadowSfxPass];
            SfxShadowUniforms sfxShadowUniforms{};
            std::copy(uniforms.viewProj, uniforms.viewProj + 16, sfxShadowUniforms.viewProj);
            std::copy(uniforms.ortho, uniforms.ortho + 4, sfxShadowUniforms.ortho);
            std::copy(uniforms.cameraZ, uniforms.cameraZ + 4, sfxShadowUniforms.cameraZ);
            std::copy(uniforms.bias, uniforms.bias + 4, sfxShadowUniforms.bias);
            sfxShadowUniforms.time[0] = globalTime;
            for (const SfxCaster& caster : shadowSfx) {
                const DrawItem& item = caster.item;
                if (!lodShown(item) || !cascadeKeeps(item)) continue;
                const SfxMaterial& material = *item.material->sfx;
                sfxShadowUniforms.mode[0] = caster.mode;
                sfxShadowUniforms.mode[1] = item.material->shadowMask ? 1 : 0;
                const SfxUniforms casterUniforms = sfxUniforms(material, item.uniforms, ForwardLights{}, false);
                [encoder setVertexBytes:&sfxShadowUniforms length:sizeof(sfxShadowUniforms) atIndex:1];
                [encoder setFragmentBytes:&sfxShadowUniforms length:sizeof(sfxShadowUniforms) atIndex:1];
                [encoder setVertexBytes:&casterUniforms length:sizeof(casterUniforms) atIndex:2];
                [encoder setFragmentTexture:material.diffuse ? material.diffuse : white atIndex:0];
                drawIndexed(encoder, item, stats);
            }
        }
    }

    [encoder endEncoding];
}

// The screen's sun shadow mask (0x4AFB60 -> 0x4B5550 -> 0x4B4AC0, tech_SunShadow_FilteringMediumDB)
// into RenderTargetID_DS2LightingShadow (0x4AEF60: the view's size, made while the view has a sun).
// [I] The mask's format is taken as 8 bits (the view's +0xA5B4, whose writer isn't found).
//
// A sun whose flag 0x20000 is clear (every shipped sun) goes through the quarter-size pass of 0x4B4BA0 first:
// the filter at a quarter of the size ("Sun mini shadow"), tech_SunLR_Edge over it ("Sun mini stencil"), the mask
// made of the mini shadow (tech_SunLR_Copy, sampled bilinearly) and the full-size filter drawn again over it where the
// edges are 0.1 or more (tech_SunLR_Stencil's clip, then 0x4B4AC0 under stencil state 0xB). One with the flag takes
// the full-size filter alone, over the whole screen: [I] the original draws that one through the stencil quad's mark
// (0x4B0710), which no shipped sun uses.
void Renderer::Impl::encodeSunShadowMask(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                                         u32 width, u32 height) {
    if (!sun.mask || sun.mask.width != width || sun.mask.height != height) {
        sun.mask = makeTarget(MTLPixelFormatR8Unorm, width, height);
    }

    if (sun.light.flags & LyN::K3D::LightFlags::kSunFullSizeMask) {
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = sun.mask;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "sun shadow mask");
        [encoder setRenderPipelineState:sunMaskPass];
        [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentBytes:&sun.shadow length:sizeof(sun.shadow) atIndex:2];
        [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
        [encoder setFragmentTexture:sun.map atIndex:1];
        [encoder setFragmentSamplerState:shadowSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        return;
    }

    // 0x4B4BA0: each side of the mini targets is a quarter of the mask's (truncated), rounded up to 16, 1 at least
    auto miniSide = [](u32 side) {
        const u32 rounded = (u32(f32(side) * kSunMiniScale) + kSunMiniRounding) & ~kSunMiniRounding;
        return rounded ? rounded : 1u;
    };

    const u32 miniWidth = miniSide(width);
    const u32 miniHeight = miniSide(height);
    if (!sun.miniShadow || sun.miniShadow.width != miniWidth || sun.miniShadow.height != miniHeight) {
        sun.miniShadow = makeTarget(MTLPixelFormatR8Unorm, miniWidth, miniHeight);
        sun.miniEdge = makeTarget(MTLPixelFormatR8Unorm, miniWidth, miniHeight);
    }

    // The filter at the mini pixels
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = sun.miniShadow;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "sun mini shadow");
    [encoder setRenderPipelineState:sunLRShadowPass];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentBytes:&sun.shadow length:sizeof(sun.shadow) atIndex:2];
    [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
    [encoder setFragmentTexture:sun.map atIndex:1];
    [encoder setFragmentSamplerState:shadowSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];

    // Its edges: VS_SunLR.f4_PixelShift (c150) = (1 / w, 1 / h, 0.5 / w, 0.5 / h) of the mini target
    pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = sun.miniEdge;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    encoder = beginPass(commandBuffer, pass, "sun mini stencil");
    const f32 inverseMiniWidth = 1.0f / f32(miniWidth);
    const f32 inverseMiniHeight = 1.0f / f32(miniHeight);
    const f32 pixelShift[4] = {inverseMiniWidth, inverseMiniHeight, inverseMiniWidth * kHalfPixel,
                               inverseMiniHeight * kHalfPixel};
    [encoder setRenderPipelineState:sunLREdgePass];
    [encoder setFragmentBytes:pixelShift length:sizeof(pixelShift) atIndex:0];
    [encoder setFragmentTexture:sun.miniShadow atIndex:3];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];

    // The mask: the mini shadow upsampled, then the full-size filter where the edges are
    pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = sun.mask;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    encoder = beginPass(commandBuffer, pass, "sun shadow mask");
    [encoder setRenderPipelineState:sunLRCopyPass];
    [encoder setFragmentTexture:sun.miniShadow atIndex:3];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder setRenderPipelineState:sunLRRefinePass];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentBytes:&sun.shadow length:sizeof(sun.shadow) atIndex:2];
    [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
    [encoder setFragmentTexture:sun.map atIndex:1];
    [encoder setFragmentTexture:sun.miniEdge atIndex:2];
    [encoder setFragmentSamplerState:shadowSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

}  // namespace Host::Render
