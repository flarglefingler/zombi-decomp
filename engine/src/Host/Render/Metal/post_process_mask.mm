// K3D_material_PostProcessMask: objects that restrict the post chain's colour remap, box blur and fullscreen
// colour to the pixels they cover (the scanner's pickups stand out of its black overlay). The post chain
// (0x4B8BE0) draws the view's PostProcessMask list (view80+0x12E4, pass bit 0x80000: the layers' pass mask, which
// their constructor 0x4F3BC0 sets and 0x4F4280 keeps while the layer's enable +0x180 is set) into a texture,
// "PostProcessMaskTex" (0x4B8950), before its passes; the main pass (0x4B9120) reads it as samp_Mask, its r for
// the colour remap and the desaturation (COLOREMAP_USE_MASK), g for the box blur, b for the fullscreen colour
// (FULLSCREENCOLOR_USE_MASK). docs/formats/postprocess.md (PostProcessMask), material.md (PostProcessMask).
#include "Render/Metal/renderer_impl.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

// The draw setup's texture (0x4F3C20): the layer's mask +0xD8 when +0x1C8 is set, which the loader never does, else
// the default texture (DAT_00D93CA0 + 0x5C, white), whose alpha clip passes everywhere. The channel constants and
// the colour-write choice are k3d::MaterialLayer::maskDraw's.
void Renderer::Impl::setupPostProcessMask(GpuMaterial& gm, const LyN::K3D::MaterialLayer& l, LyN::K3D::Assets& assets) {
    auto m = std::make_shared<PostProcessMaskMaterial>();
    m->texture = white;
    if (!l.slotParams.empty() && l.slotParams[0].enabled && !l.textureSlots.empty() && l.textureSlots[0])
        if (id<MTLTexture> t = texture(l.textureSlots[0], assets)) m->texture = t;

    // The layer is in the list only while it is active and enabled (postProcessMaskLayers, visual_items.mm), so the
    // draw is set up with both (0x4F3C20's +0x17C = 1 case reads them)
    m->classData = l.postProcessMask;
    m->classData.enabled = 1;
    m->draw = LyN::K3D::MaterialLayer::maskDraw(m->classData, true);
    gm.postProcessMask = std::move(m);
}

// 0x4B8950, with the tests 0x4B9D40 makes of what the mask would do. Returns whether the mask texture was made;
// `fu.mask` then says which effects read it and whether the fullscreen colour is left out.
//
// The pass runs when the effect mask (post+0x2F8) has the colour remap (0x10), the box blur (0x200) or the fullscreen
// colour (0x8000), the view's mask list is not empty (view80+0x12EC: the visible items) and 0x4B9D40 finds an
// effect to restrict (post+0x3D4 not 0). 0x4B9D40's inputs are the effects' mask defaults (the remap's +0x128, the
// box blur's +0x1E8, the fullscreen colour's +0x2EC, with its flag +0x2E4 bit 2 "ignores the mask") and which
// channels the objects write, view80+8: each mask layer's refresh (vt+0x1C, 0x4F42A0) sets or clears the pair of
// bits for its x (1: R = 1, 2: R = 0), y (4, 8: G) and, while active, z (0x10: B = 1, 0x20: B = 0, 0x40: the blend
// of +0x17C = 4). An effect reads the mask when its default isn't 0 or an object writes its channel with 1
// (the default 0 and no object writing 1 leave nothing of it: it is left out) and some object writes the channel:
//   remap 0x10: (default >= 0.01 or bit 1) and (bits 1 | 2), else left out;
//   box blur 0x200: (default >= 0.01 or bit 4) and (bits 4 | 8), else left out;
//   fullscreen colour 0x8000, unless its flags ignore the mask: left out when the default is under 0.01 and no
//   object writes 1 (bit 0x10), else reads the mask when any of 0x70 is set.
// The refresh runs when a layer's draws are asked for, which the engine has no hook for: the bits are the visible mask
// layers' refreshes in list order, kept from frame to frame like the view's word [I, deviations.md T353].
//
// The texture is the scene's size (depth bound for the test: view+0xA5AC), cleared to R = the remap default, G =
// the box blur default, B = the fullscreen default (each x 255 + 0.5, rounded) and A = 0 (0x5A0460), then the list is
// drawn with the pass class 0xC6C274's begin 0x4CB060: depth state 1 (LESSEQUAL, no writes), blend state 0, each
// layer's own blend state (the colour-write mask by the channels it writes).
bool Renderer::Impl::encodePostProcessMask(id<MTLCommandBuffer> cb, FrameUniforms& fu, const Frustum& frustum,
                                           const ViewSettings& vs, u32 w, u32 h) {
    if (!(vs.effects & 0x8210)) return false;

    std::vector<const DrawItem*> items;
    for (const std::vector<DrawItem>* list : {&postProcessMaskItems, &itemPostProcessMask})
        for (const DrawItem& d : *list)
            if (visible(frustum, d)) items.push_back(&d);
    if (items.empty()) return false;

    for (const DrawItem* d : items)
        postProcessMaskBits =
            LyN::K3D::MaterialLayer::maskViewBits(d->material->postProcessMask->classData, postProcessMaskBits, true);
    const u32 bits = postProcessMaskBits;  // (| post+0x3D0, which the chain clears after each run)

    u32 use = 0, left = 0;
    if (vs.effects & 0x200) {  // the box blur (not drawn here: no shipped settings have it; the tests are the same)
        if (vs.boxBlurMaskDefault >= 0.01f || (bits & 4)) {
            if (bits & 0xC) use = 0x200;
        } else {
            left = 0x200;
        }
    }

    if (vs.effects & 0x10) {
        if (vs.remapMaskDefault >= 0.01f || (bits & 1)) {
            if (bits & 3) use |= 0x10;
        } else {
            left |= 0x10;
        }
    }

    if ((vs.effects & 0x8000) && !(vs.fullscreenFlags & 2)) {
        if (vs.fullscreenMaskDefault < 0.01f && !(bits & 0x10)) {
            left |= 0x8000;
        } else if (bits & 0x70) {
            use |= 0x8000;
        }
    }

    if (Gear::switchGet("ZD_LOG_VIEW"))
        LOG_INFO(
            "post-process mask: %zu items, view bits %02X, defaults remap %.2f box blur %.2f fullscreen %.2f (flags %u), "
            "effects read it %04X, left out %04X",
            items.size(), bits, vs.remapMaskDefault, vs.boxBlurMaskDefault, vs.fullscreenMaskDefault,
            vs.fullscreenFlags, use, left);
    if (use == 0) return false;

    const u32 mw = u32(depthRT.width), mh = u32(depthRT.height);
    (void)w, (void)h;
    if (!postProcessMaskRT || postProcessMaskRT.width != mw || postProcessMaskRT.height != mh)
        postProcessMaskRT = makeTarget(kLdrFormat, mw, mh);

    // The clear (0x4B8950): v x 255 + 0.5 clamped to [0, 255] and rounded to even (x87), alpha 0
    auto channel = [](f32 v) {
        f32 x = v * 255.0f + 0.5f;
        if (x < 0.0f) x = 0.0f;
        if (255.0f - x < 0.0f) x = 255.0f;
        return f64(std::nearbyint(x)) / 255.0;
    };

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = postProcessMaskRT;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(channel(vs.remapMaskDefault), channel(vs.boxBlurMaskDefault),
                                                          channel(vs.fullscreenMaskDefault), 0);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.depthAttachment.texture = depthRT;
    rp.depthAttachment.loadAction = MTLLoadActionLoad;
    rp.depthAttachment.storeAction = MTLStoreActionStore;
    FrameStats stats;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, rp, "post: PostProcessMask");
    [enc setDepthStencilState:depthDecal];  // LESSEQUAL, no writes (depth state 1)
    [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentSamplerState:sampler atIndex:0];

    for (const DrawItem* d : items) {
        const PostProcessMaskMaterial& m = *d->material->postProcessMask;
        PostProcessMaskUniforms u{};
        std::copy(std::begin(d->uniforms.model), std::end(d->uniforms.model), u.model);
        worldViewProj(d->uniforms.model, u.modelViewProj);
        std::copy(std::begin(m.draw.params), std::end(m.draw.params), u.params);
        [enc setRenderPipelineState:postProcessMaskDraw[d->palette ? 1 : 0]
                                                       [m.draw.destColorBlend ? 16 : m.draw.writeBits]];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
        [enc setFragmentTexture:m.texture atIndex:0];
        if (d->palette) {
            [enc setVertexBuffer:d->mesh->blend offset:0 atIndex:kSkinBlendSlot];
            [enc setVertexBuffer:d->palette offset:0 atIndex:kSkinPaletteSlot];
        }

        if (d->maxZ < 1.0f) [enc setViewport:(MTLViewport){0, 0, double(mw), double(mh), 0, double(d->maxZ)}];
        drawIndexed(enc, *d, stats);
        if (d->maxZ < 1.0f) [enc setViewport:(MTLViewport){0, 0, double(mw), double(mh), 0, 1}];
    }

    [enc endEncoding];

    fu.mask[0] = (use & 0x10) ? 1.0f : 0.0f;
    fu.mask[1] = (use & 0x200) ? 1.0f : 0.0f;
    fu.mask[2] = (use & 0x8000) ? 1.0f : 0.0f;

    // The fullscreen colour left out: its keys cleared from the pass (0x4B9120, slot 15's +0x28). The remap left out
    // clears slot 9's keys instead of its own (known-bugs.md #6): the remap still runs, unmasked
    fu.mask[3] = (left & 0x8000) ? 1.0f : 0.0f;
    return true;
}

}  // namespace Host::Render
