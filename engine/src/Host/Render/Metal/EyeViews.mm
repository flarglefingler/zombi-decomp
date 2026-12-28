// Renderer::drawEyes (a ZD_VR build): the frame's 3D view drawn once per eye of a headset. It is encode's frame without the
// window's layout and its 2D layers (FIRe, STR, the later display entries, the border, the overlays). Ours, not the game's.
#include "Render/Metal/RendererImpl.h"

#include <algorithm>
#include <cmath>

#include "Render/EyeView.h"
#include "Render/Metal/PixelFormatMetal.h"

namespace Host::Render {

FrameStats Renderer::Impl::encodeEyes(const EyeView (&eyes)[2]) {
    FrameStats stats;
    id<MTLCommandBuffer> commandBuffer = (__bridge id<MTLCommandBuffer>)eyes[0].target.commandBuffer.native;
    const u32 width = eyes[0].target.width;
    const u32 height = eyes[0].target.height;

    encodeVideo(commandBuffer);
    profiler = nullptr;
    ++shFrameStamp;
    ensureTargets(width, height);
    collectLightItems();

    if (!gammaTarget || gammaTarget.width != width || gammaTarget.height != height) {
        MTLTextureDescriptor* descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:metalPixelFormat(kColorFormat)
                                                               width:width
                                                              height:height
                                                           mipmapped:NO];
        descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        descriptor.storageMode = MTLStorageModePrivate;
        gammaTarget = [device newTextureWithDescriptor:descriptor];
    }

    // The remanence keeps one history a view, and the occluders' test takes a centred projection: neither fits an eye
    const bool savedRemanence = debug.noRemanence;
    const bool savedOccluders = debug.occluders;
    debug.noRemanence = true;
    debug.occluders = false;

    const u32 firstFrame = frameIndex;
    for (int eye = 0; eye < 2; ++eye) {
        frameIndex = firstFrame;  // the same noise in both eyes
        MTLRenderPassDescriptor* scene = [MTLRenderPassDescriptor renderPassDescriptor];
        scene.colorAttachments[0].texture = gammaTarget;
        scene.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        scene.colorAttachments[0].storeAction = MTLStoreActionStore;

        // The second eye is a later view of the same frame: the spot shadow maps and the run-time visuals are the first's
        encodeView(commandBuffer, scene, eyes[eye].camera, width, height, eye == 1, stats);

        const f32 inverse = 1.0f / displayGamma;
        MTLRenderPassDescriptor* output = (__bridge MTLRenderPassDescriptor*)eyes[eye].target.pass.native;
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, output, "vr: eye");
        [encoder setRenderPipelineState:gammaPass];
        [encoder setFragmentBytes:&inverse length:sizeof(inverse) atIndex:0];
        [encoder setFragmentTexture:gammaTarget atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }

    debug.noRemanence = savedRemanence;
    debug.occluders = savedOccluders;
    return stats;
}

FrameStats Renderer::drawEyes(FrameSubmission& submission, const EyeView (&eyes)[2]) {
    const LyN::K3D::RenderGlobalsScope globals(submission.globals);
    impl_->apply(submission);
    const FrameStats stats = impl_->encodeEyes(eyes);
    if (!submission.capturePath.empty())
        impl_->captureOutput((__bridge id<MTLCommandBuffer>)eyes[0].target.commandBuffer.native,
                             (__bridge MTLRenderPassDescriptor*)eyes[0].target.pass.native, submission.capturePath);
    return stats;
}

}  // namespace Host::Render
