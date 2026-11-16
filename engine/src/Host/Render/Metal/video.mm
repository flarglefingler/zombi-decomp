// The animated TEX subtype-1 path (0x54E8E0 -> 0x4DA240) supplies Bink planes to
// the YCrCb conversion selected by 0x4B7B30. The decoded frame remains a normal
// material texture; only its contents change at the Bink frame cadence (0x6AFA10).
#include "Render/Metal/renderer_impl.h"

namespace Host::Render {

void Renderer::Impl::uploadVideoPlanes(VideoTexture& video, const LyN::Bink::Frame* frame) {
    if (!frame) return;
    const std::vector<u8>* pixels[4] = {&frame->y, &frame->v, &frame->u, &frame->a};
    for (int i = 0; i < 4; ++i) {
        if (pixels[i]->empty()) continue;
        const u32 width = i == 0 || i == 3 ? frame->width : (frame->width + 1) / 2;
        const u32 height = i == 0 || i == 3 ? frame->height : (frame->height + 1) / 2;
        if (!video.planes[i] || video.planes[i].width != width || video.planes[i].height != height) {
            MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                         width:width
                                                                                        height:height
                                                                                     mipmapped:NO];

            d.usage = MTLTextureUsageShaderRead;
            video.planes[i] = [device newTextureWithDescriptor:d];
        }

        [video.planes[i] replaceRegion:MTLRegionMake2D(0, 0, width, height)
                           mipmapLevel:0
                             withBytes:pixels[i]->data()
                           bytesPerRow:width];
    }
}

void Renderer::Impl::encodeFullScreenVideo(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h) {
    // 0x796900 uses the same Bink planes as a subtype-1 TEX but selects the
    // full-window target. 0x4B64B0 centers the clip at its native aspect.
    const LyN::Bink::Frame* frame = nullptr;
    for (const auto& event : eventVideoFrames)
        if (event.fullScreen && event.frame && event.display == 0) frame = event.frame;
    if (!frame || !w || !h) return;
    uploadVideoPlanes(fullScreenVideo, frame);
    if (!binkPass) {
        binkPass = makePipeline(fn("core/bink", "VS_Bink"), fn("core/bink", "PS_Bink"), {MTLPixelFormatBGRA8Unorm},
                                MTLPixelFormatInvalid, nil);
    }

    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output.colorAttachments[0].texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
    enc.label = @"Bink full-screen video";
    const double aspect = double(frame->width) / double(std::max(frame->height, 1u));
    const double width = std::min(double(w), double(h) * aspect);
    const double height = std::min(double(h), double(w) / aspect);

    [enc setViewport:MTLViewport{(double(w) - width) * 0.5, (double(h) - height) * 0.5, width, height, 0.0, 1.0}];
    [enc setRenderPipelineState:binkPass];
    for (NSUInteger i = 0; i < 4; ++i)
        [enc setFragmentTexture:fullScreenVideo.planes[i] ?: fullScreenVideo.planes[0] atIndex:i];
    [enc setFragmentSamplerState:clampSampler atIndex:0];
    const u32 hasAlpha = fullScreenVideo.planes[3] != nil;
    [enc setFragmentBytes:&hasAlpha length:sizeof(hasAlpha) atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
}

void Renderer::Impl::encodeBootImage(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h) {
    if (!bootImageKey || !assets || !w || !h) return;
    id<MTLTexture> source = texture(bootImageKey, *assets);
    if (!source) return;
    if (!bootImagePass)
        bootImagePass = makePipeline(fn("core/bink", "VS_Bink"), fn("core/bink", "PS_BootImage"),
                                     {MTLPixelFormatBGRA8Unorm}, MTLPixelFormatInvalid, nil);
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output.colorAttachments[0].texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
    enc.label = @"BootSequence LaunchScreen.tex";

    // 0xBC1F10 fits the 16:9 image in the window and leaves black around it. [I, T114] The
    // flipped V and the fit at other aspect ratios aren't traced past 0x480D90/0x48DB00.
    constexpr double aspect = 16.0 / 9.0;
    const double width = std::min(double(w), double(h) * aspect);
    const double height = std::min(double(h), double(w) / aspect);

    [enc setViewport:MTLViewport{(double(w) - width) * 0.5, (double(h) - height) * 0.5, width, height, 0.0, 1.0}];
    [enc setRenderPipelineState:bootImagePass];
    [enc setFragmentTexture:source atIndex:0];
    [enc setFragmentSamplerState:clampSampler atIndex:0];
    [enc setFragmentBytes:&bootImageAlpha length:sizeof(bootImageAlpha) atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
}

void Renderer::Impl::encodeVideo(id<MTLCommandBuffer> cb) {
    for (auto& [key, video] : videoTextures) {
        if (!video.dirty || !video.rgb || !video.planes[0] || !video.planes[1] || !video.planes[2]) continue;
        if (!binkTexturePass) {
            // 0x4B8060 renders into the material texture with flip=0; the
            // full-window caller 0x4B7F60 uses flip=1. Do not share its VS.
            binkTexturePass = makePipeline(fn("core/bink", "VS_BinkTexture"), fn("core/bink", "PS_Bink"),
                                           {MTLPixelFormatBGRA8Unorm}, MTLPixelFormatInvalid, nil);
        }

        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = video.rgb;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
        enc.label = @"Bink animated texture";
        [enc setRenderPipelineState:binkTexturePass];
        for (NSUInteger i = 0; i < 4; ++i) [enc setFragmentTexture:video.planes[i] ?: video.planes[0] atIndex:i];
        [enc setFragmentSamplerState:clampSampler atIndex:0];
        u32 hasAlpha = video.planes[3] != nil;
        [enc setFragmentBytes:&hasAlpha length:sizeof(hasAlpha) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
        video.dirty = false;
    }
}

}  // namespace Host::Render
