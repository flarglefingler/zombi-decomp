// The animated TEX subtype-1 path (0x54E8E0 -> 0x4DA240) supplies Bink planes to
// the same YCrCb shader selected by 0x4B62B0. The decoded frame remains a normal
// material texture; only its contents change at the Bink frame cadence (0x6AFA10).
#include "render/metal/renderer_impl.h"

namespace render {

void Renderer::Impl::uploadVideoPlanes(VideoTexture& video) {
    const bink::Frame* frame = video.player->frame();
    if (!frame) return;
    const std::vector<u8>* pixels[4] = {&frame->y, &frame->v, &frame->u, &frame->a};
    for (int i = 0; i < 4; ++i) {
        if (pixels[i]->empty()) continue;
        const u32 width = i == 0 || i == 3 ? frame->width : (frame->width + 1) / 2;
        const u32 height = i == 0 || i == 3 ? frame->height : (frame->height + 1) / 2;
        if (!video.planes[i]) {
            MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                          width:width height:height mipmapped:NO];
            d.usage = MTLTextureUsageShaderRead;
            video.planes[i] = [device newTextureWithDescriptor:d];
        }
        [video.planes[i] replaceRegion:MTLRegionMake2D(0, 0, width, height)
                          mipmapLevel:0 withBytes:pixels[i]->data() bytesPerRow:width];
    }
}

void Renderer::Impl::encodeVideo(id<MTLCommandBuffer> cb) {
    for (auto& [key, video] : videoTextures) {
        if (!video.dirty || !video.rgb || !video.planes[0] || !video.planes[1] || !video.planes[2]) continue;
        if (!binkPass) {
            binkPass = makePipeline(fn("core/bink", "VS_Bink"), fn("core/bink", "PS_Bink"),
                                    {MTLPixelFormatBGRA8Unorm}, MTLPixelFormatInvalid, nil);
        }
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = video.rgb;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
        enc.label = @"Bink animated texture";
        [enc setRenderPipelineState:binkPass];
        for (NSUInteger i = 0; i < 4; ++i) [enc setFragmentTexture:video.planes[i] ?: video.planes[0] atIndex:i];
        [enc setFragmentSamplerState:clampSampler atIndex:0];
        u32 hasAlpha = video.planes[3] != nil;
        [enc setFragmentBytes:&hasAlpha length:sizeof(hasAlpha) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
        video.dirty = false;
    }
}

}  // namespace render
