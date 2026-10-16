#include "render/metal/renderer_impl.h"

#include <algorithm>
#include <cmath>

#include "str/layout.h"
#include "str/system.h"

namespace render {
namespace {

struct StrGlyphUniform {
    f32 rect[4];
    f32 uv[4];
    f32 color[4];
    f32 viewport[2];
};

}  // namespace

void Renderer::Impl::encodeStr(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h,
                               u32 viewport, const f32 rect[4]) {
    // 0x4AA9A0 selects a viewport and sorts its entries by +0x16 order.
    // The main renderer is viewport zero; a later display entry draws its own (the controller's
    // pointer, 0x10198190, is viewport 3's) in its view's rectangle (Renderer::setDisplays).
    const auto& entries = str::system().entries();
    const auto& sources = str::system().sources();
    const auto& transient = str::system().transient();
    // (The transient submissions are consumed after the frame's last display, Renderer's frame)
    if (!assets || sources.empty()) return;
    std::vector<const str::Entry*> selected;
    for (const auto& e : entries)
        if (e.displayed && e.viewport == viewport && !e.threeD) selected.push_back(&e);
    for (const auto& e : transient)
        if (e.viewport == viewport) selected.push_back(&e);
    if (selected.empty()) return;
    std::stable_sort(selected.begin(), selected.end(), [](const auto* a, const auto* b) {
        return a->order < b->order;
    });
    if (!strPipeline)
        strPipeline = makePipeline(fn("material/str_text", "VS_STR"), fn("material/str_text", "PS_STR"),
                                   {MTLPixelFormat(kColorFormat)}, MTLPixelFormatInvalid, nil, true);
    // 0x4AA9A0(view,1,0) marks 2D descriptors with flag 1; 0x48E0D0
    // retains it on their batch. 0x48DF00 skips them until the final
    // 0x47F5E0 flush, after post-processing and FIRe, into the window target.
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output.colorAttachments[0].texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, "STR text");
    // The view's rectangle in pixels (0x48CDA0's edges, as FIRe's): its scissor, and a display pixel
    // p at the rectangle's left + p x its width / the display's [I: the 2D batch's projection is
    // taken as FIRe's, 0x4C0800]
    auto edge = [](f32 r, u32 size) { return u32(std::clamp(std::lrint(f64(size) * r + 0.5), 0l, long(size))); };
    const u32 left = edge(rect[0], w), top = edge(rect[1], h);
    const u32 right = std::max(edge(rect[0] + rect[2], w), left), bottom = std::max(edge(rect[1] + rect[3], h), top);
    const f32 sx = f32(right - left) / f32(w), sy = f32(bottom - top) / f32(h);
    [enc setScissorRect:(MTLScissorRect){left, top, right - left, bottom - top}];
    [enc setRenderPipelineState:strPipeline];
    [enc setFragmentSamplerState:clampSampler atIndex:0];
    for (const str::Entry* entry : selected) {
        const str::TextLayout laid = str::layout(*entry, sources, w, h);
        for (const str::GlyphQuad& q : laid.glyphs) {
            id<MTLTexture> tex = rawTexture(q.textureKey, *assets);
            if (!tex || q.width <= 0 || q.height <= 0) continue;
            // The glyph's packed colour goes into the quad's vertices as it is (0x48E770: the vertex's
            // +0x14), whose colour 0 the engine's type table declares UBYTE4N (0x5BA940; docs/formats/
            // lighting.md, The GPU vertex data): bytes red, green, blue, alpha, so the low byte is red
            // (/C's 0x0000FF, the controller's pressed "/CFF0000FF/+", draws red as in retail)
            const f32 alpha = f32((q.color >> 24) & 0xff) / 255.0f;
            StrGlyphUniform g = {
                {f32(left) + q.x * sx, f32(top) + q.y * sy, q.width * sx, q.height * sy}, {q.u0, q.v0, q.u1, q.v1},
                {f32(q.color & 0xff) / 255.0f * q.colorMul[0],
                 f32((q.color >> 8) & 0xff) / 255.0f * q.colorMul[1],
                 f32((q.color >> 16) & 0xff) / 255.0f * q.colorMul[2],
                 std::min(alpha * q.colorMul[3], 1.0f)},
                {f32(w), f32(h)}
            };
            [enc setVertexBytes:&g length:sizeof(g) atIndex:0];
            [enc setFragmentTexture:tex atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        }
    }
    [enc endEncoding];
}

}  // namespace render
