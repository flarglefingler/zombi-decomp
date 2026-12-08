// What the plain C++ half of the renderer needs from Objective-C: the reference counting of the Metal objects it holds
// (Render/MetalForPlainCpp.h), the retain count the sweep reads, and the check that Renderer::Impl has the same layout
// in a plain C++ file as in an Objective-C++ one.
//   gpuObjectRetain, gpuObjectRelease, gpuObjectRetainCount   what ARC does for an `id` member, for a GpuRef
//   gpuBufferContents, gpuBufferLength                        a buffer's bytes, for the hashes of the shadow casters
//   layoutObjc, checkLayout                                   the measurement here, and the comparison Impl's
//                                                             constructor runs (Device.mm)
// Nothing in the original: a tool of the port, replaced by the GPU layer's handles (vulkan-backend.md, V3).
#include <CoreFoundation/CoreFoundation.h>

#include "Gear/Logging/Assert.h"
#include "Render/Metal/ImplLayout.h"
#include "Render/Metal/RendererImpl.h"

void gpuObjectRetain(void* object) {
    if (object) CFBridgingRetain((__bridge id)object);
}

void gpuObjectRelease(void* object) {
    if (object) CFBridgingRelease(object);
}

long gpuObjectRetainCount(const void* object) { return object ? long(CFGetRetainCount(object)) : 0; }

const void* gpuBufferContents(const void* buffer) {
    return buffer ? [(__bridge id<MTLBuffer>)buffer contents] : nullptr;
}

size_t gpuBufferLength(const void* buffer) { return buffer ? size_t([(__bridge id<MTLBuffer>)buffer length]) : 0; }

namespace Host::Render {

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-offsetof"

ImplLayout Renderer::Impl::layoutObjc() {
    return {sizeof(Renderer::Impl),
            offsetof(Renderer::Impl, device),
            offsetof(Renderer::Impl, gbufferOpaque),
            offsetof(Renderer::Impl, textures),
            offsetof(Renderer::Impl, lightBuffer),
            offsetof(Renderer::Impl, noiseTexture),
            offsetof(Renderer::Impl, benchTargets),
            offsetof(Renderer::Impl, firePass),
            offsetof(Renderer::Impl, sun)};
}

#pragma clang diagnostic pop

void Renderer::Impl::checkLayout() {
    GEAR_ASSERT(layoutPlain() == layoutObjc(),
                "Renderer::Impl has another layout in the plain C++ files (Render/MetalForPlainCpp.h)");
}

}  // namespace Host::Render
