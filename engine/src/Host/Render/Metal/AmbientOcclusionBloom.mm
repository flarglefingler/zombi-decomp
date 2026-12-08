// The two light-adding passes that sit outside the main lighting: the LDR bloom batch and the screen-space ambient
// occlusion (AO). Both are methods of Renderer::Impl.
//   LDR bloom   K3D_material_LDRBloom objects add their own glow: their draws go into a batch buffer
//               ("po_TempBloomTex") that is added onto the brightpass result before the blurs.
//   AO          the compute passes of the screen-space AO (position, 2 x 16 samples, blurs, edge, full-size
//               resolve). ZOMBI never runs them; the host draws them only for ZD_AO_LYNGAME.
// Was: ldr_bloom.mm, ambient_occlusion.mm.
// Specified by docs/formats/material.md (LDRBloom class data and draw) and docs/formats/postprocess.md (Bloom).
#include "Render/AmbientOcclusion/AmbientOcclusion.h"
#include "Render/AmbientOcclusion/AmbientOcclusionBloom.h"
#include "Render/Metal/RendererImpl.h"

namespace Host::Render {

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
// for ZD_AO_LYNGAME. The apply (0x51A570) is in the lighting pass (deferredLight.hlsl).
void Renderer::Impl::encodeAmbientOcclusion(id<MTLCommandBuffer> commandBuffer, const Camera& camera,
                                            const FrameUniforms& frameUniforms, u32 width, u32 height) {
    if (!aoPositionPass || !aoComputePass || !aoComputeAddPass || !aoBlurPass) return;

    const AoQuarterSize quarter = aoQuarterSize(width, height);
    const u32 quarterWidth = quarter.width;
    const u32 quarterHeight = quarter.height;

    if (!aoPosRT || aoPosRT.width != quarterWidth || aoPosRT.height != quarterHeight || !aoResultRT ||
        aoResultRT.width != width || aoResultRT.height != height) {
        // These targets are lazy: only the diagnostic computes the AO.
        aoPosRT = makeTarget(MTLPixelFormatRGBA16Float, quarterWidth, quarterHeight);
        aoRT = makeTarget(MTLPixelFormatR8Unorm, quarterWidth, quarterHeight);
        aoTempRT = makeTarget(MTLPixelFormatR8Unorm, quarterWidth, quarterHeight);
        aoResultRT = makeTarget(MTLPixelFormatR8Unorm, width, height);
    }

    AoUniforms ao = buildAoUniforms(camera.fovY, camera.view(), width, height, quarter);
    auto setOffsets = [&](int first) { aoSetSampleOffsets(ao, first); };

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
    aoSetBlurShift(ao, kAoEdgeShiftPixels, quarter);
    drawTo(aoTempRT, aoEdgePass, "AO: quarter edge", aoRT, nil);

    // Copy to full resolution and repeat a narrower depth-aware blur where the original's
    // edge/stencil passes select pixels. The resolve shader combines those three draws.
    aoSetBlurShift(ao, kAoResolveShiftPixels, quarter);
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
