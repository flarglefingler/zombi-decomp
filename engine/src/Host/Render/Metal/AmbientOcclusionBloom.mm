// The two light-adding passes that sit outside the main lighting: the LDR bloom batch and the screen-space ambient
// occlusion (AO). Both are methods of Renderer::Impl.
//   LDR bloom   K3D_material_LDRBloom objects add their own glow: their draws go into a batch buffer
//               ("po_TempBloomTex") that is added onto the brightpass result before the blurs.
//   AO          the compute passes of the screen-space AO (position, 2 x 16 samples, blurs, edge, full-size
//               resolve). ZOMBI never runs them; the host draws them only for ZD_AO_LYNGAME.
// Was: ldr_bloom.mm, ambient_occlusion.mm.
// Specified by docs/formats/material.md (LDRBloom class data and draw) and docs/formats/postprocess.md (Bloom).
#include "Render/Metal/AmbientOcclusionBloom.h"
#include "Render/Metal/RendererImpl.h"

#include <array>
#include <limits>

namespace Host::Render {

namespace {

// Matches the layout in lighting/ambientOcclusion.metal. The source's jitter branch is dead;
// its 32 offsets are made once by 0x51B320 from the game's random table.
struct AoUniforms {
    f32 projection[4];
    f32 viewRows[3][4];
    f32 offsetFactor[4];
    f32 parameters[4];
    f32 blur[4];
    f32 sampleOffset[16][4];
};

// The sample pattern (0x51B320): 32 offsets, drawn 16 at a time by the 16-tap technique.
constexpr int kAoSampleCount = 32;
constexpr int kAoHalfSampleCount = 16;  // the taps of one draw
constexpr int kAoCandidateCount = 5 * kAoSampleCount;  // 0x51B320 starts with 5*N random points in [-1, 1]^2
// [I] the fixed seed that replaces the game's random table: the routine's own address
constexpr u32 kAoPatternSeed = 0x51B320u;

// The xorshift32 generator that makes the candidate points from that seed (ours, not the game's).
constexpr u32 kXorshiftLeftFirst = 13;
constexpr u32 kXorshiftRight = 17;
constexpr u32 kXorshiftLeftSecond = 5;
constexpr u32 kRandomMantissaMask = 0xFFFFFFu;  // 24 bits of the state ...
constexpr f32 kRandomScale = 2.0f / 16777216.0f;  // ... over 2^24, times 2, minus 1: [-1, 1)

// The AO's render targets (0x51A6B0): the quarter-size ones round each dimension up to a multiple of 16.
constexpr f32 kAoQuarterScale = 0.25f;
constexpr u32 kAoMinimumQuarterSize = 16u;
constexpr u32 kAoSizeRoundMask = 15u;

// The constants the apply reads: the PC exe's AO constant block at 0xC6F080..0xC6F0B0.
constexpr f32 kAoOffsetFactor = 0.36f;  // ps_AOParam.f4_OffsetFactor: the offsets' scale (x; y is scaled by the aspect)
// [I] f4_Param.x and .y: -1/16 (the 16 taps' weight) and 1; our shader does not read them
constexpr f32 kAoParameterX = -0.0625f;
constexpr f32 kAoParameterY = 1.0f;
constexpr f32 kAoFalloffScale = -0.69444442f;  // f4_Param.z: the distance weight is saturate(dist^2 * z + w) ...
constexpr f32 kAoFalloffBias = 1.0f;  // ... f4_Param.w
constexpr f32 kAoBlurDepthThreshold = 0.1f;  // ps_BlurParam.f4_Threshold.x: depth steps past 0.1 m have weight zero
constexpr f32 kAoBlurDepthScale = 10.0f;  // ... .y
constexpr f32 kAoBlurShiftPixels = 1.5f;  // the first blur's pixel shift in quarter-size pixels (zw)
constexpr f32 kAoEdgeShiftPixels = 1.0f;  // the quarter edge draw's shift
constexpr f32 kAoResolveShiftPixels = 0.75f;  // the full-size resolve's narrower blur

// 0x51B320 starts with 5*N random points in [-1, 1]^2, repeatedly merges the closest pair,
// centres the result, sorts by Y, and sorts each half by X. A fixed seed replaces its run-time
// random table; the frame draws the 16-tap technique with each half of the 32 offsets.
std::array<std::array<f32, 2>, kAoSampleCount> samplePattern() {
    std::vector<std::array<f32, 2>> points;
    points.reserve(kAoCandidateCount);
    u32 state = kAoPatternSeed;
    auto random = [&]() {
        state ^= state << kXorshiftLeftFirst;
        state ^= state >> kXorshiftRight;
        state ^= state << kXorshiftLeftSecond;
        return f32(state & kRandomMantissaMask) * kRandomScale - 1.0f;
    };

    // 0x51B3BD..0x51B3C7 has a radius check, but its two comparisons amount to accepting
    // every finite point; it does not restrict these candidates to a disk.
    for (int i = 0; i < kAoCandidateCount; i++) points.push_back({random(), random()});
    while (points.size() > kAoSampleCount) {
        f32 closest = std::numeric_limits<f32>::infinity();
        size_t closestA = 0;
        size_t closestB = 1;

        for (size_t i = 0; i < points.size(); i++) {
            for (size_t j = i + 1; j < points.size(); j++) {
                const f32 deltaX = points[i][0] - points[j][0];
                const f32 deltaY = points[i][1] - points[j][1];
                const f32 distanceSquared = deltaX * deltaX + deltaY * deltaY;

                if (distanceSquared < closest) closest = distanceSquared, closestA = i, closestB = j;
            }
        }

        points[closestA][0] = (points[closestA][0] + points[closestB][0]) * 0.5f;
        points[closestA][1] = (points[closestA][1] + points[closestB][1]) * 0.5f;
        points.erase(points.begin() + closestB);
    }

    f32 mean[2] = {};
    for (const auto& point : points) mean[0] += point[0], mean[1] += point[1];
    mean[0] /= f32(kAoSampleCount), mean[1] /= f32(kAoSampleCount);
    std::array<std::array<f32, 2>, kAoSampleCount> pattern{};
    for (int i = 0; i < kAoSampleCount; i++) pattern[i] = {points[i][0] - mean[0], points[i][1] - mean[1]};

    // 0x51B320 calls qsort once on Y, then on X in each 16-point half. 0x51A6B0 draws the
    // 16-tap technique once with each half.
    std::sort(pattern.begin(), pattern.end(), [](const auto& a, const auto& b) { return a[1] < b[1]; });
    std::sort(pattern.begin(), pattern.begin() + kAoHalfSampleCount,
              [](const auto& a, const auto& b) { return a[0] < b[0]; });
    std::sort(pattern.begin() + kAoHalfSampleCount, pattern.end(),
              [](const auto& a, const auto& b) { return a[0] < b[0]; });

    return pattern;
}

}  // namespace

// K3D_material_LDRBloom ("LDR Bloom Effect"): objects that add their own light to the bloom. The bloom
// pass (0x4BAC30) draws the view's LDR bloom list (view80+0x12D0, pass bit 0x100000: the layers' pass mask
// 0x4F1830) into a batch buffer, "po_TempBloomTex", and adds it to the brightpass result before the blurs.
// docs/formats/material.md (LDRBloom class data and draw) and docs/formats/postprocess.md (Bloom).
// The material's draw setup (0x4F1460): PS_BloomColor (c7) is the colour (+0x174..+0x180) times the
// intensity (+0x184), alpha too; the texture is samp_Bloom (sampler 2) only when the class's use flag
// (+0x188) is set and it has one, else the view's default texture (white).
void Renderer::Impl::setupLdrBloom(GpuMaterial& gpuMaterial, const LyN::K3D::MaterialLayer& layer,
                                   LyN::K3D::Assets& assets) {
    auto bloomMaterial = std::make_shared<LdrBloomMaterial>();
    bloomMaterial->texture = white;
    if (layer.ldrBloom.useTexture && layer.textureSlots[0])
        if (id<MTLTexture> layerTexture = texture(layer.textureSlots[0], assets)) bloomMaterial->texture = layerTexture;
    for (int channel = 0; channel < 4; channel++)
        bloomMaterial->color[channel] = layer.ldrBloom.color[channel] * layer.ldrBloom.intensity;
    gpuMaterial.ldrBloom = std::move(bloomMaterial);
}

// The bloom pass's batch buffer (0x4BAC30 at "po_TempBloomTex"): made only with bloom on and a visible item
// in the list (+0xA8, set by 0x4BC8A0 from the settings' bloom switch and the list's count, view80+0x12D8).
// The buffer is the view's size, cleared to 0 (0x5A0460 with colour 0), the scene's depth bound (view+0xA5AC)
// and tested LESSEQUAL without writes (the pass class 0x4CB110's begin, 0x4CB1E0, takes the transparency pass's
// depth states), every draw added (blend state 5, One / One).
//
// VS_Global.f4_bloomMul (c6) is v^4 splatted (0 when v^4 isn't above 0: 0x4CB390, which the pass class 0x4CB110's
// begin 0x4CB1E0 calls), v the float at +0x2D0 of the settings block the view hands the post chain (0x480D30 returns
// the device's view block, 0x607270's 0x760-byte copy (0x480D50) of the output block `mgr + view x 0x10C0` that
// 0x6A6940 fills; 0x480081 passes it to 0x4B8F70). The word at +0x2D0 of that block is the bloom group's blend
// factor, not a texture: the group's blend (0x6A40B0 -> 0x487A60) writes `this+0xB0 = factor` with `this` the output
// block + 0x220 (the post settings part), and 0x220 + 0xB0 is 0x2D0. (The vignette's old texture, 0x6A94F0's
// `this+0xC`, is at +0x4F0 of the block: the "+0x2D0" of the vignette fields, which 0x521DA0 and 0x521DF0 read, is
// relative to the post settings, +0x220.) The factor is t x lerp(from strength, to strength, t) (0x6A6940: t = (now -
// start) / duration, 1 when done; the strengths 1 but the volumes' composite's, its coverage): 1 for the world modifier
// that has been showing the group, t while a timed cross-fade runs, the coverage while the composite wins
// (ViewSettings::bloomBlend, settingsAt). So v^4 is 1 in the steady state and the items add their whole glow whenever
// the bloom runs (docs/formats/material.md, LDRBloom; deviations.md T352).
bool Renderer::Impl::encodeLdrBloomBatch(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                                         const Frustum& frustum, const ViewSettings& viewSettings) {
    const f32 bloomBlend = viewSettings.bloomBlend;  // v of the comment above

    const f32 bloomMul = bloomBlend * bloomBlend * bloomBlend * bloomBlend;  // 0x4CB390: v squared, then two more mulss
    if (!(bloomMul > 0)) return false;
    std::vector<const DrawItem*> items;
    for (const DrawItem& item : ldrBloomItems)
        if (visible(frustum, item)) items.push_back(&item);

    if (items.empty()) return false;
    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.colorAttachments[0].texture = ldrBloomRT;
    passDescriptor.colorAttachments[0].loadAction = MTLLoadActionClear;
    passDescriptor.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    passDescriptor.depthAttachment.texture = depthRT;
    passDescriptor.depthAttachment.loadAction = MTLLoadActionLoad;
    passDescriptor.depthAttachment.storeAction = MTLStoreActionStore;
    FrameStats stats;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, "bloom: LDR bloom batch");
    [encoder setRenderPipelineState:ldrBloomDraw];
    [encoder setDepthStencilState:depthDecal];  // LESSEQUAL, no writes

    [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentSamplerState:sampler atIndex:0];
    for (const DrawItem* item : items) {
        const LdrBloomMaterial& bloomMaterial = *item->material->ldrBloom;
        LdrBloomUniforms uniforms{};
        std::copy(std::begin(item->uniforms.model), std::end(item->uniforms.model), uniforms.model);
        worldViewProj(item->uniforms.model, uniforms.modelViewProj);
        std::copy(std::begin(bloomMaterial.color), std::end(bloomMaterial.color), uniforms.color);
        for (f32& component : uniforms.bloomMul) component = bloomMul;
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:2];
        [encoder setFragmentTexture:bloomMaterial.texture atIndex:0];
        drawIndexed(encoder, *item, stats);
    }

    [encoder endEncoding];
    return true;
}

// 0x4BAC30 "Bloom #2 (after brightpass copy)" then the batch: the buffer onto the brightpass result with
// blend state 5 (One / One), tech_Copy of postprocess_utils.fx, bilinear, at the bloom's size.
void Renderer::Impl::encodeLdrBloomComposite(id<MTLCommandBuffer> commandBuffer, id<MTLTexture> target) {
    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.colorAttachments[0].texture = target;
    passDescriptor.colorAttachments[0].loadAction = MTLLoadActionLoad;
    passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, "bloom: LDR bloom batch added");
    [encoder setRenderPipelineState:ldrBloomComposite];
    [encoder setFragmentTexture:ldrBloomRT atIndex:0];
    [encoder setFragmentSamplerState:clampSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

// The screen-space AO's compute passes (0x4AEF60 -> 0x51A6B0) into RenderTargetID_AOResult. ZOMBI
// never runs them (the "Rabbids" project's gate, 0x4AF1E9; renderer.mm): the host draws them only
// for ZD_AO_LYNGAME. The apply (0x51A570) is in the lighting pass (deferredLight.metal).
void Renderer::Impl::encodeAmbientOcclusion(id<MTLCommandBuffer> commandBuffer, const Camera& camera,
                                            const FrameUniforms& frameUniforms, u32 width, u32 height) {
    if (!aoPositionPass || !aoComputePass || !aoComputeAddPass || !aoBlurPass) return;

    // 0x51A6B0 rounds each quarter-size dimension up to a multiple of 16. The final
    // AOResult target has the full view dimensions.
    const u32 quarterWidth = std::max(
        kAoMinimumQuarterSize, (u32(std::lround(f32(width) * kAoQuarterScale)) + kAoSizeRoundMask) & ~kAoSizeRoundMask);
    const u32 quarterHeight =
        std::max(kAoMinimumQuarterSize,
                 (u32(std::lround(f32(height) * kAoQuarterScale)) + kAoSizeRoundMask) & ~kAoSizeRoundMask);

    if (!aoPosRT || aoPosRT.width != quarterWidth || aoPosRT.height != quarterHeight || !aoResultRT ||
        aoResultRT.width != width || aoResultRT.height != height) {
        // These targets are lazy: only the diagnostic computes the AO.
        aoPosRT = makeTarget(MTLPixelFormatRGBA16Float, quarterWidth, quarterHeight);
        aoRT = makeTarget(MTLPixelFormatR8Unorm, quarterWidth, quarterHeight);
        aoTempRT = makeTarget(MTLPixelFormatR8Unorm, quarterWidth, quarterHeight);
        aoResultRT = makeTarget(MTLPixelFormatR8Unorm, width, height);
    }

    AoUniforms ao{};
    const f32 halfFov = std::tan(camera.fovY * 0.5f);
    ao.projection[0] = halfFov * f32(width) / f32(height);
    ao.projection[1] = halfFov;
    ao.projection[2] = 1.0f / f32(quarterWidth);
    ao.projection[3] = 1.0f / f32(quarterHeight);
    const Gear::Mat4 view = camera.view();
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++) ao.viewRows[row][col] = view.at(row, col) * (row == 2 ? -1.0f : 1.0f);

    // Constants from the PC exe's AO constant block at 0xC6F080..0xC6F0B0.
    ao.offsetFactor[0] = kAoOffsetFactor;
    ao.offsetFactor[1] = kAoOffsetFactor * f32(width) / f32(height);
    ao.parameters[0] = kAoParameterX;
    ao.parameters[1] = kAoParameterY;
    ao.parameters[2] = kAoFalloffScale;
    ao.parameters[3] = kAoFalloffBias;
    ao.blur[0] = kAoBlurDepthThreshold;
    ao.blur[1] = kAoBlurDepthScale;
    ao.blur[2] = kAoBlurShiftPixels / f32(quarterWidth);
    ao.blur[3] = kAoBlurShiftPixels / f32(quarterHeight);
    static const auto offsets = samplePattern();
    auto setOffsets = [&](int first) {  // c4..c19: the half the draw takes (memcpy from 0xD94E48 / 0xD94F48)
        for (int i = 0; i < kAoHalfSampleCount; i++)
            ao.sampleOffset[i][0] = offsets[first + i][0], ao.sampleOffset[i][1] = offsets[first + i][1];
    };

    // One full-screen triangle into `target` with up to three input textures. The "add" pass keeps what the
    // first draw wrote (blend state 5); every other pass overwrites.
    auto drawTo = [&](id<MTLTexture> target, id<MTLRenderPipelineState> pipeline, const char* label,
                      id<MTLTexture> firstTexture, id<MTLTexture> secondTexture, id<MTLTexture> thirdTexture = nil) {
        MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        passDescriptor.colorAttachments[0].texture = target;
        passDescriptor.colorAttachments[0].loadAction =
            pipeline == aoComputeAddPass ? MTLLoadActionLoad : MTLLoadActionDontCare;
        passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, label);
        [encoder setRenderPipelineState:pipeline];
        [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentBytes:&ao length:sizeof(ao) atIndex:2];
        [encoder setFragmentTexture:firstTexture atIndex:0];
        if (secondTexture) [encoder setFragmentTexture:secondTexture atIndex:1];
        if (thirdTexture) [encoder setFragmentTexture:thirdTexture atIndex:2];
        [encoder setFragmentSamplerState:clampSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    };

    drawTo(aoPosRT, aoPositionPass, "AO: position", zReadRT, nil);
    setOffsets(0);
    drawTo(aoRT, aoComputePass, "AO: samples 0-15", aoPosRT, normalRT, zReadRT);
    setOffsets(kAoHalfSampleCount);  // blend state 5: added to the first draw's
    drawTo(aoRT, aoComputeAddPass, "AO: samples 16-31", aoPosRT, normalRT, zReadRT);
    drawTo(aoTempRT, aoBlurPass, "AO: depth blur 1", aoRT, aoPosRT);
    ao.blur[2] *= 2.0f;
    ao.blur[3] *= 2.0f;
    drawTo(aoRT, aoBlurPass, "AO: depth blur 2", aoTempRT, aoPosRT);
    ao.blur[2] = kAoEdgeShiftPixels / f32(quarterWidth);
    ao.blur[3] = kAoEdgeShiftPixels / f32(quarterHeight);
    drawTo(aoTempRT, aoEdgePass, "AO: quarter edge", aoRT, nil);

    // Copy to full resolution and repeat a narrower depth-aware blur where the original's
    // edge/stencil passes select pixels. The resolve shader combines those three draws.
    ao.blur[2] = kAoResolveShiftPixels / f32(quarterWidth);
    ao.blur[3] = kAoResolveShiftPixels / f32(quarterHeight);
    MTLRenderPassDescriptor* resolveDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    resolveDescriptor.colorAttachments[0].texture = aoResultRT;
    resolveDescriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    resolveDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> resolveEncoder =
        beginPass(commandBuffer, resolveDescriptor, "AO: full-size edge resolve");
    [resolveEncoder setRenderPipelineState:aoResolvePass];
    [resolveEncoder setFragmentBytes:&ao length:sizeof(ao) atIndex:2];
    [resolveEncoder setFragmentTexture:aoRT atIndex:0];
    [resolveEncoder setFragmentTexture:aoPosRT atIndex:1];
    [resolveEncoder setFragmentTexture:aoTempRT atIndex:2];
    [resolveEncoder setFragmentSamplerState:clampSampler atIndex:0];
    [resolveEncoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [resolveEncoder endEncoding];
}

}  // namespace Host::Render
