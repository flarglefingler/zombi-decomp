// The layout of Renderer::Impl in a plain C++ file (ImplLayout.h): what the Metal objects of its members are when
// Render/MetalForPlainCpp.h gives them as GpuRef. Compared with the Objective-C++ measurement when the renderer starts.
// Nothing in the original: a tool of the port.
#include "Render/Metal/ImplLayout.h"

#include "Render/Metal/RendererImpl.h"

namespace Host::Render {

// offsetof on a struct that is not standard layout: the compiler measures it, which is the point
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-offsetof"

ImplLayout Renderer::Impl::layoutPlain() {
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

}  // namespace Host::Render
