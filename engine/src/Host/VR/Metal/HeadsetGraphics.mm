#include "VR/HeadsetGraphics.h"

#include <algorithm>
#include <atomic>

#import <Metal/Metal.h>

#define XR_USE_GRAPHICS_API_METAL
#include <openxr/openxr_platform.h>

#include "Gear/Logging/Log.h"
#include "Platform/MacOS/WindowQueue.h"

namespace Host::VR {
namespace {

constexpr i64 kFramesAhead = 2;              // on the GPU at once: more only makes the picture later
constexpr size_t kPasses = 24;               // more than two frames make
constexpr i64 kLongestWait = 1'000'000'000;  // nanoseconds

id<MTLCommandBuffer> bufferOf(Render::CommandBufferHandle commands) {
    return (__bridge id<MTLCommandBuffer>)commands.native;
}

id<MTLTexture> textureOf(const EyeImage& image) { return (__bridge id<MTLTexture>)image.texture.native; }

// Made empty and filled: it may be let go while a frame is still on the GPU
dispatch_semaphore_t framesAheadMake() {
    dispatch_semaphore_t made = dispatch_semaphore_create(0);
    for (i64 i = 0; i < kFramesAhead; ++i) dispatch_semaphore_signal(made);
    return made;
}

}  // namespace

struct HeadsetGraphics::Impl {
    NSMutableArray<id<MTLTexture>>* images = [NSMutableArray new];
    MTLRenderPassDescriptor* passes[kPasses];  // a FrameTarget only points at its pass
    size_t nextPass = 0;
    dispatch_semaphore_t framesAhead = framesAheadMake();
    std::unique_ptr<EyeOverlay> overlay;
    std::atomic<u32> frames{0};
    std::atomic<u64> microseconds{0};
    std::atomic<f32> last{0};

    EyeImage keep(id<MTLTexture> texture) {
        [images addObject:texture];
        return {{(__bridge void*)texture}, u32(texture.width), u32(texture.height)};
    }
};

HeadsetGraphics::HeadsetGraphics() : impl_(std::make_unique<Impl>()) {}
HeadsetGraphics::~HeadsetGraphics() = default;

const char* HeadsetGraphics::extension() { return XR_KHR_METAL_ENABLE_EXTENSION_NAME; }
bool HeadsetGraphics::prepare(XrInstance, XrSystemId) { return true; }
bool HeadsetGraphics::ready() const { return Platform::windowQueue() != nil; }

XrResult HeadsetGraphics::createSession(XrInstance instance, XrSystemId system, XrSession& session) {
    PFN_xrGetMetalGraphicsRequirementsKHR requirementsOf = nullptr;
    XrResult result = xrGetInstanceProcAddr(instance, "xrGetMetalGraphicsRequirementsKHR",
                                            reinterpret_cast<PFN_xrVoidFunction*>(&requirementsOf));
    if (XR_FAILED(result)) return result;
    XrGraphicsRequirementsMetalKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_METAL_KHR};
    result = requirementsOf(instance, system, &requirements);
    if (XR_FAILED(result)) return result;

    id<MTLCommandQueue> queue = Platform::windowQueue();
    if (requirements.metalDevice && (__bridge id<MTLDevice>)requirements.metalDevice != queue.device)
        LOG_WARN("vr: the runtime asks for another GPU than the renderer's");

    XrGraphicsBindingMetalKHR binding{XR_TYPE_GRAPHICS_BINDING_METAL_KHR};
    binding.commandQueue = (__bridge void*)queue;
    XrSessionCreateInfo info{XR_TYPE_SESSION_CREATE_INFO};
    info.next = &binding;
    info.systemId = system;
    return xrCreateSession(instance, &info, &session);
}

bool HeadsetGraphics::chooseFormat(const std::vector<i64>& offered, i64& format) {
    format = MTLPixelFormatBGRA8Unorm_sRGB;
    return std::ranges::find(offered, format) != offered.end();
}

XrSwapchainUsageFlags HeadsetGraphics::swapchainUsage() {
    return XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT |
           XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_MUTABLE_FORMAT_BIT;
}

bool HeadsetGraphics::swapchainImages(XrSwapchain swapchain, u32, u32, std::vector<EyeImage>& images) {
    u32 count = 0;
    xrEnumerateSwapchainImages(swapchain, 0, &count, nullptr);
    std::vector<XrSwapchainImageMetalKHR> given(count, {XR_TYPE_SWAPCHAIN_IMAGE_METAL_KHR});
    if (XR_FAILED(xrEnumerateSwapchainImages(swapchain, count, &count,
                                             reinterpret_cast<XrSwapchainImageBaseHeader*>(given.data()))))
        return false;
    for (const XrSwapchainImageMetalKHR& image : given) {
        // The runtime's sRGB image seen as plain 8-bit: the frame is encoded already
        id<MTLTexture> plain =
            [(__bridge id<MTLTexture>)image.texture newTextureViewWithPixelFormat:MTLPixelFormatBGRA8Unorm];
        if (!plain) {
            LOG_ERROR("vr: the runtime's image can't be seen as BGRA8");
            return false;
        }

        images.push_back(impl_->keep(plain));
    }

    return true;
}

EyeImage HeadsetGraphics::makeImage(u32 width, u32 height, bool mipmapped) {
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                          width:width
                                                                                         height:height
                                                                                      mipmapped:mipmapped];
    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    descriptor.storageMode = MTLStorageModePrivate;
    return impl_->keep([Platform::windowQueue().device newTextureWithDescriptor:descriptor]);
}

void HeadsetGraphics::drop(EyeImage& image) {
    if (image) [impl_->images removeObjectIdenticalTo:textureOf(image)];
    image = {};
}

Render::CommandBufferHandle HeadsetGraphics::begin() {
    return {(__bridge void*)[Platform::windowQueue() commandBuffer]};
}

void HeadsetGraphics::commit(Render::CommandBufferHandle commands, const std::vector<EyeImage>&) {
    dispatch_semaphore_t counted = impl_->framesAhead;
    if (dispatch_semaphore_wait(counted, DISPATCH_TIME_NOW) == 0)
        [bufferOf(commands) addCompletedHandler:^(id<MTLCommandBuffer>) { dispatch_semaphore_signal(counted); }];
    [bufferOf(commands) commit];
}

Platform::FrameTarget HeadsetGraphics::target(Render::CommandBufferHandle commands, const EyeImage& image) {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = textureOf(image);
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    impl_->passes[impl_->nextPass++ % kPasses] = pass;
    Platform::FrameTarget target;
    target.commandBuffer = commands;
    target.pass = {(__bridge void*)pass};
    target.width = image.width;
    target.height = image.height;
    return target;
}

void HeadsetGraphics::clear(Render::CommandBufferHandle commands, const EyeImage& image) {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = textureOf(image);
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    [[bufferOf(commands) renderCommandEncoderWithDescriptor:pass] endEncoding];
}

void HeadsetGraphics::makeMipmaps(Render::CommandBufferHandle commands, const EyeImage& image) {
    id<MTLBlitCommandEncoder> blit = [bufferOf(commands) blitCommandEncoder];
    [blit generateMipmapsForTexture:textureOf(image)];
    [blit endEncoding];
}

void HeadsetGraphics::copy(Render::CommandBufferHandle commands, const EyeImage& from, const Platform::FrameTarget& to,
                           u32 x) {
    id<MTLBlitCommandEncoder> blit = [bufferOf(commands) blitCommandEncoder];
    [blit copyFromTexture:textureOf(from)
              sourceSlice:0
              sourceLevel:0
             sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(from.width, from.height, 1)
                toTexture:((__bridge MTLRenderPassDescriptor*)to.pass.native).colorAttachments[0].texture
         destinationSlice:0
         destinationLevel:0
        destinationOrigin:MTLOriginMake(x, 0, 0)];
    [blit endEncoding];
}

void HeadsetGraphics::overlay(Render::CommandBufferHandle commands, const EyeImage& image, void* depth,
                              const Gear::Mat4& viewProjection, Gear::Vec3 eye, const OverlayFrame& frame) {
    if (!impl_->overlay) impl_->overlay = EyeOverlay::create({(__bridge void*)bufferOf(commands).device});
    if (impl_->overlay) impl_->overlay->draw(commands, image.texture, depth, viewProjection, eye, frame);
}

void HeadsetGraphics::waitForRoom() {
    dispatch_semaphore_wait(impl_->framesAhead, dispatch_time(DISPATCH_TIME_NOW, kLongestWait));
    dispatch_semaphore_signal(impl_->framesAhead);
}

// The last frame's completion handler writes the times: a command buffer after it on the queue waits it out
void HeadsetGraphics::waitIdle() {
    id<MTLCommandBuffer> last = [Platform::windowQueue() commandBuffer];
    [last commit];
    [last waitUntilCompleted];
}

void HeadsetGraphics::measure(Render::CommandBufferHandle commands) {
    Impl* own = impl_.get();
    [bufferOf(commands) addCompletedHandler:^(id<MTLCommandBuffer> done) {
      const f64 seconds = done.GPUEndTime - done.GPUStartTime;
      own->microseconds += u64(seconds * 1e6);
      own->last = f32(seconds);
      ++own->frames;
    }];
}

GpuTimes HeadsetGraphics::takeTimes() {
    return {impl_->frames.exchange(0), f64(impl_->microseconds.exchange(0)) * 1e-6, impl_->last.exchange(0)};
}

}  // namespace Host::VR
