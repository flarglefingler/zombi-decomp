// The screen-space AO's compute passes (0x4AEF60 -> 0x51A6B0) into RenderTargetID_AOResult. ZOMBI
// never runs them (the "Rabbids" project's gate, 0x4AF1E9; renderer.mm): the host draws them only
// for ZD_AO_LYNGAME. The apply (0x51A570) is in the lighting pass (deferredLight.metal).
#include "Render/Metal/renderer_impl.h"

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

// 0x51B320 starts with 5*N random points in [-1, 1]^2, repeatedly merges the closest pair,
// centres the result, sorts by Y, and sorts each half by X. A fixed seed replaces its run-time
// random table; the frame draws the 16-tap technique with each half of the 32 offsets.
std::array<std::array<f32, 2>, 32> samplePattern() {
    std::vector<std::array<f32, 2>> points;
    points.reserve(160);
    u32 state = 0x51B320u;
    auto random = [&]() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return f32(state & 0xFFFFFFu) * (2.0f / 16777216.0f) - 1.0f;
    };

    // 0x51B3BD..0x51B3C7 has a radius check, but its two comparisons amount to accepting
    // every finite point; it does not restrict these candidates to a disk.
    for (int i = 0; i < 160; i++) points.push_back({random(), random()});
    while (points.size() > 32) {
        f32 closest = std::numeric_limits<f32>::infinity();
        size_t a = 0, b = 1;
        for (size_t i = 0; i < points.size(); i++) {
            for (size_t j = i + 1; j < points.size(); j++) {
                const f32 dx = points[i][0] - points[j][0], dy = points[i][1] - points[j][1];
                const f32 d2 = dx * dx + dy * dy;
                if (d2 < closest) closest = d2, a = i, b = j;
            }
        }

        points[a][0] = (points[a][0] + points[b][0]) * 0.5f;
        points[a][1] = (points[a][1] + points[b][1]) * 0.5f;
        points.erase(points.begin() + b);
    }

    f32 mean[2] = {};
    for (const auto& p : points) mean[0] += p[0], mean[1] += p[1];
    mean[0] /= 32.0f, mean[1] /= 32.0f;
    std::array<std::array<f32, 2>, 32> out{};
    for (int i = 0; i < 32; i++) out[i] = {points[i][0] - mean[0], points[i][1] - mean[1]};

    // 0x51B320 calls qsort once on Y, then on X in each 16-point half. 0x51A6B0 draws the
    // 16-tap technique once with each half.
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a[1] < b[1]; });
    std::sort(out.begin(), out.begin() + 16, [](const auto& a, const auto& b) { return a[0] < b[0]; });
    std::sort(out.begin() + 16, out.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; });

    return out;
}

}  // namespace

void Renderer::Impl::encodeAmbientOcclusion(id<MTLCommandBuffer> cb, const Camera& cam, const FrameUniforms& fu, u32 w,
                                            u32 h) {
    if (!aoPositionPass || !aoComputePass || !aoComputeAddPass || !aoBlurPass) return;

    // 0x51A6B0 rounds each quarter-size dimension up to a multiple of 16. The final
    // AOResult target has the full view dimensions.
    const u32 qw = std::max(16u, (u32(std::lround(f32(w) * 0.25f)) + 15u) & ~15u);
    const u32 qh = std::max(16u, (u32(std::lround(f32(h) * 0.25f)) + 15u) & ~15u);
    if (!aoPosRT || aoPosRT.width != qw || aoPosRT.height != qh || !aoResultRT || aoResultRT.width != w ||
        aoResultRT.height != h) {
        // These targets are lazy: only the diagnostic computes the AO.
        aoPosRT = makeTarget(MTLPixelFormatRGBA16Float, qw, qh);
        aoRT = makeTarget(MTLPixelFormatR8Unorm, qw, qh);
        aoTempRT = makeTarget(MTLPixelFormatR8Unorm, qw, qh);
        aoResultRT = makeTarget(MTLPixelFormatR8Unorm, w, h);
    }

    AoUniforms ao{};
    const f32 halfFov = std::tan(cam.fovY * 0.5f);
    ao.projection[0] = halfFov * f32(w) / f32(h);
    ao.projection[1] = halfFov;
    ao.projection[2] = 1.0f / f32(qw);
    ao.projection[3] = 1.0f / f32(qh);
    const Gear::Mat4 view = cam.view();
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++) ao.viewRows[row][col] = view.at(row, col) * (row == 2 ? -1.0f : 1.0f);

    // Constants from the PC exe's AO constant block at 0xC6F080..0xC6F0B0.
    ao.offsetFactor[0] = 0.36f;
    ao.offsetFactor[1] = 0.36f * f32(w) / f32(h);
    ao.parameters[0] = -0.0625f;
    ao.parameters[1] = 1.0f;
    ao.parameters[2] = -0.69444442f;
    ao.parameters[3] = 1.0f;
    ao.blur[0] = 0.1f;
    ao.blur[1] = 10.0f;
    ao.blur[2] = 1.5f / f32(qw);
    ao.blur[3] = 1.5f / f32(qh);
    static const auto offsets = samplePattern();
    auto setOffsets = [&](int first) {  // c4..c19: the half the draw takes (memcpy from 0xD94E48 / 0xD94F48)
        for (int i = 0; i < 16; i++)
            ao.sampleOffset[i][0] = offsets[first + i][0], ao.sampleOffset[i][1] = offsets[first + i][1];
    };

    auto drawTo = [&](id<MTLTexture> target, id<MTLRenderPipelineState> pipeline, const char* label,
                      id<MTLTexture> input, id<MTLTexture> second, id<MTLTexture> third = nil) {
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = target;
        pass.colorAttachments[0].loadAction = pipeline == aoComputeAddPass ? MTLLoadActionLoad : MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, label);
        [enc setRenderPipelineState:pipeline];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentBytes:&ao length:sizeof(ao) atIndex:2];
        [enc setFragmentTexture:input atIndex:0];
        if (second) [enc setFragmentTexture:second atIndex:1];
        if (third) [enc setFragmentTexture:third atIndex:2];
        [enc setFragmentSamplerState:clampSampler atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    };

    drawTo(aoPosRT, aoPositionPass, "AO: position", zReadRT, nil);
    setOffsets(0);
    drawTo(aoRT, aoComputePass, "AO: samples 0-15", aoPosRT, normalRT, zReadRT);
    setOffsets(16);  // blend state 5: added to the first draw's
    drawTo(aoRT, aoComputeAddPass, "AO: samples 16-31", aoPosRT, normalRT, zReadRT);
    drawTo(aoTempRT, aoBlurPass, "AO: depth blur 1", aoRT, aoPosRT);
    ao.blur[2] *= 2.0f;
    ao.blur[3] *= 2.0f;
    drawTo(aoRT, aoBlurPass, "AO: depth blur 2", aoTempRT, aoPosRT);
    ao.blur[2] = 1.0f / f32(qw);
    ao.blur[3] = 1.0f / f32(qh);
    drawTo(aoTempRT, aoEdgePass, "AO: quarter edge", aoRT, nil);

    // Copy to full resolution and repeat a narrower depth-aware blur where the original's
    // edge/stencil passes select pixels. The resolve shader combines those three draws.
    ao.blur[2] = 0.75f / f32(qw);
    ao.blur[3] = 0.75f / f32(qh);
    MTLRenderPassDescriptor* resolve = [MTLRenderPassDescriptor renderPassDescriptor];
    resolve.colorAttachments[0].texture = aoResultRT;
    resolve.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    resolve.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> edgeEnc = beginPass(cb, resolve, "AO: full-size edge resolve");
    [edgeEnc setRenderPipelineState:aoResolvePass];
    [edgeEnc setFragmentBytes:&ao length:sizeof(ao) atIndex:2];
    [edgeEnc setFragmentTexture:aoRT atIndex:0];
    [edgeEnc setFragmentTexture:aoPosRT atIndex:1];
    [edgeEnc setFragmentTexture:aoTempRT atIndex:2];
    [edgeEnc setFragmentSamplerState:clampSampler atIndex:0];
    [edgeEnc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [edgeEnc endEncoding];
}

}  // namespace Host::Render
