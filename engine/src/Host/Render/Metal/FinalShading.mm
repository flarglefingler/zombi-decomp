// The pass "End final shading" (0x4C90C0, the view's pass +0x2EF8, mask 0x100): the render items whose flags have 0x100,
// drawn after the deferred lights and the shafts and before the fog, the sky, the smog and the transparency list
// (0x47FD00, step 7 of docs/formats/render_order.md).
//
// The items are the SelfIllum layers of pass mask 0x120 (K3D_material_SelfIllum, vt+0x28 0x4F5FA0: the layer has no
// +0x5C and the blend state 0x1A or 0x1B, which is every shipped layer: the Safe House's CCTV monitors, the guard
// room's screen). The view's sort (0x4A9C40) splits them off the G-buffer list (flag 0x20) with 0x4A9BC0 into the
// list +0x74C, so they keep the G-buffer list's order (front to back by the key of 0x4D10D0); the draw is the layer's
// own (material/selfIllumOpaque.fx, tech_RenderSelfIllum, no blending) with the pass's depth states, which are the
// transparency pass's (0x4C9000 sets the context's +0x220 / +0x224 to the states 0 and 1 of variant 0, as 0x4C96C0
// does): depth-tested against the lit scene's depth, no depth writes.
//
// They are not in the transparency list (flag 0x8), so a monitor's picture is drawn before every transparent item,
// whatever the transparency sort does with the overlay in front of it (`CineCCTV_FX01monitor`): deviations.md T312 (1),
// roadmap.md, the Safe House monitors.
#include "Render/Metal/RendererImpl.h"
#include "Render/Metal/Device.h"

namespace Host::Render {

namespace {

constexpr NSUInteger kFrameUniformsSlot = 1;  // FrameUniforms, vertex and fragment

}  // namespace

void Renderer::Impl::encodeFinalShading(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                                        id<MTLBuffer> frameLights, const std::vector<const DrawItem*>& items,
                                        FrameStats& stats) {
    if (items.empty()) return;

    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.colorAttachments[0].texture = hdrRT;
    passDescriptor.colorAttachments[0].loadAction = MTLLoadActionLoad;
    passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    passDescriptor.depthAttachment.texture = depthRT;
    passDescriptor.depthAttachment.loadAction = MTLLoadActionLoad;
    passDescriptor.depthAttachment.storeAction = MTLStoreActionStore;  // the post chain reads depth
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, "end final shading");
    EncoderState& state = EncoderState::of(encoder);
    state.cullMode(MTLCullModeNone);
    [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:kFrameUniformsSlot];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:kFrameUniformsSlot];
    state.vertexBuffer(frameLights, 0, kLightsSlot);
    state.fragmentSampler(sampler, 0);
    state.fragmentSampler(clampSampler, 1);

    for (const DrawItem* item : items) {
        // the draw record's mask bit 0x4000 picks the pass's state 1 (LESSEQUAL, no writes) over state 0 (ALWAYS, no
        // writes) (0x5A6200, as the transparency list's draws)
        state.depthStencil(item->depthTest ? depthDecal : depthAlways);
        state.pipeline(selfIllumPass);
        drawVisualItem(encoder, *item, stats, true, u32(hdrRT.width), u32(hdrRT.height));
    }

    [encoder endEncoding];
}

}  // namespace Host::Render
