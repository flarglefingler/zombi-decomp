#include "Render/Vulkan/Passes/Runtime.h"
#include "Render/Resources/ResourceStats.h"
#include "Platform/Platform.h"
#include <chrono>

namespace Host::Render {
using Vulkan::runtime;
f64 Renderer::submitOffscreenFrame(u32 width, u32 height,
                                   const std::function<void(const Platform::FrameTarget&)>& encode) {
    auto start = std::chrono::steady_clock::now();
    auto command = impl_->queue->commandBuffer();
    auto wait = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    auto& target = impl_->benchTargets[command->frame->index];
    if (!target || target->width != width || target->height != height)
        target = impl_->makeTarget(MTLPixelFormatBGRA8Unorm, width, height);
    MTLRenderPassDescriptor pass;
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    encode({{command.raw()}, {&pass}, kColorFormat, width, height});
    command->commit();
    return wait;
}
void Renderer::finishOffscreenFrames() {
    runtime().frames.waitIdle();
    for (u32 i = 0; i < Vulkan::kFramesInFlight; i++) runtime().readTimes(i);
}
void Renderer::enableDrawCounters() { resetDrawCounters(); }
void Renderer::resetDrawCounters() { runtime().counts = {}; }
Renderer::DrawCounters Renderer::drawCounters() const { return runtime().counts; }
void Renderer::resetGpuProfile() { resetOffscreenGpu(); }
void Renderer::resetOffscreenGpu() {
    runtime().gpuTotal = 0;
    runtime().gpuCount = 0;
}
f64 Renderer::offscreenGpuMs() const { return runtime().gpuCount ? runtime().gpuTotal / runtime().gpuCount : 0; }
Renderer::ResourceStats Renderer::resourceStats() const {
    const Impl& renderer = *impl_;
    ResourceStats stats;
    stats.deviceAllocatedBytes = runtime().allocator.statistics().allocationBytes;
    stats.deviceWorkingSetBytes = runtime().allocator.statistics().blockBytes;

    collectResourceStats(
        renderer, stats, [](id<MTLTexture> texture) { return texture->image.bytes; },
        [](id<MTLBuffer> buffer) { return buffer->length; });
    return stats;
}

}  // namespace Host::Render
