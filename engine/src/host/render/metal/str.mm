#include "render/metal/renderer_impl.h"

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

void Renderer::Impl::encodeStr(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h) {
    // 0x4AA9A0 selects a viewport and sorts its entries by +0x16 order.
    // The main renderer is viewport zero. The other display modes are rendered
    // by their own view and must not leak into this one.
    const auto& entries = str::system().entries();
    const auto& sources = str::system().sources();
    const auto& transient = str::system().transient();
    if (!assets || sources.empty()) {
        str::system().consumeTransient();
        return;
    }
    std::vector<const str::Entry*> selected;
    for (const auto& e : entries)
        if (e.displayed && e.viewport == 0 && !e.threeD) selected.push_back(&e);
    for (const auto& e : transient)
        if (e.viewport == 0) selected.push_back(&e);
    if (selected.empty()) {
        str::system().consumeTransient();
        return;
    }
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
    [enc setRenderPipelineState:strPipeline];
    [enc setFragmentSamplerState:clampSampler atIndex:0];
    for (const str::Entry* entry : selected) {
        const str::TextLayout laid = str::layout(*entry, sources, w, h);
        for (const str::GlyphQuad& q : laid.glyphs) {
            id<MTLTexture> tex = rawTexture(q.textureKey, *assets);
            if (!tex || q.width <= 0 || q.height <= 0) continue;
            const f32 alpha = f32((q.color >> 24) & 0xff) / 255.0f;
            StrGlyphUniform g = {
                {q.x, q.y, q.width, q.height}, {q.u0, q.v0, q.u1, q.v1},
                {f32((q.color >> 16) & 0xff) / 255.0f * q.colorMul[0],
                 f32((q.color >> 8) & 0xff) / 255.0f * q.colorMul[1],
                 f32(q.color & 0xff) / 255.0f * q.colorMul[2],
                 std::min(alpha * q.colorMul[3], 1.0f)},
                {f32(w), f32(h)}
            };
            [enc setVertexBytes:&g length:sizeof(g) atIndex:0];
            [enc setFragmentTexture:tex atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        }
    }
    [enc endEncoding];
    str::system().consumeTransient();
}

}  // namespace render
