// K3D_material_LDRBloom ("LDR Bloom Effect"): objects that add their own light to the bloom. The bloom
// pass (0x4BAC30) draws the view's LDR bloom list (view80+0x12D0, pass bit 0x100000: the layers' pass mask
// 0x4F1830) into a batch buffer, "po_TempBloomTex", and adds it to the brightpass result before the blurs.
// docs/formats/material.md (LDRBloom class data and draw) and docs/formats/postprocess.md (Bloom).
#include "Render/Metal/renderer_impl.h"

namespace Host::Render {

// The material's draw setup (0x4F1460): PS_BloomColor (c7) is the colour (+0x174..+0x180) times the
// intensity (+0x184), alpha too; the texture is samp_Bloom (sampler 2) only when the class's use flag
// (+0x188) is set and it has one, else the view's default texture (white).
void Renderer::Impl::setupLdrBloom(GpuMaterial& gm, const LyN::K3D::MaterialLayer& l, LyN::K3D::Assets& assets) {
    auto m = std::make_shared<LdrBloomMaterial>();
    m->texture = white;
    if (l.ldrBloom.useTexture && l.textureSlots[0])
        if (id<MTLTexture> t = texture(l.textureSlots[0], assets)) m->texture = t;
    for (int c = 0; c < 4; c++) m->color[c] = l.ldrBloom.color[c] * l.ldrBloom.intensity;
    gm.ldrBloom = std::move(m);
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
bool Renderer::Impl::encodeLdrBloomBatch(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Frustum& frustum,
                                         const ViewSettings& vs) {
    const f32 v = vs.bloomBlend;

    const f32 bloomMul = v * v * v * v;  // 0x4CB390: v squared, then two more mulss
    if (!(bloomMul > 0)) return false;
    std::vector<const DrawItem*> items;
    for (const DrawItem& d : ldrBloomItems)
        if (visible(frustum, d)) items.push_back(&d);

    if (items.empty()) return false;
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = ldrBloomRT;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.depthAttachment.texture = depthRT;
    rp.depthAttachment.loadAction = MTLLoadActionLoad;
    rp.depthAttachment.storeAction = MTLStoreActionStore;
    FrameStats stats;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, rp, "bloom: LDR bloom batch");
    [enc setRenderPipelineState:ldrBloomDraw];
    [enc setDepthStencilState:depthDecal];  // LESSEQUAL, no writes

    [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentSamplerState:sampler atIndex:0];
    for (const DrawItem* d : items) {
        const LdrBloomMaterial& m = *d->material->ldrBloom;
        LdrBloomUniforms u{};
        std::copy(std::begin(d->uniforms.model), std::end(d->uniforms.model), u.model);
        worldViewProj(d->uniforms.model, u.modelViewProj);
        std::copy(std::begin(m.color), std::end(m.color), u.color);
        for (f32& x : u.bloomMul) x = bloomMul;
        [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
        [enc setFragmentTexture:m.texture atIndex:0];
        drawIndexed(enc, *d, stats);
    }

    [enc endEncoding];
    return true;
}

// 0x4BAC30 "Bloom #2 (after brightpass copy)" then the batch: the buffer onto the brightpass result with
// blend state 5 (One / One), tech_Copy of postprocess_utils.fx, bilinear, at the bloom's size.
void Renderer::Impl::encodeLdrBloomComposite(id<MTLCommandBuffer> cb, id<MTLTexture> target) {
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = target;
    rp.colorAttachments[0].loadAction = MTLLoadActionLoad;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, rp, "bloom: LDR bloom batch added");
    [enc setRenderPipelineState:ldrBloomComposite];
    [enc setFragmentTexture:ldrBloomRT atIndex:0];
    [enc setFragmentSamplerState:clampSampler atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
}

}  // namespace Host::Render
