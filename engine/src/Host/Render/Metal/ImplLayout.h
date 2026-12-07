#pragma once

// The layout of Renderer::Impl as the two kinds of file see it: the Objective-C++ files that hold its Metal objects as
// `id` and the plain C++ files that hold them as GpuRef (Render/MetalForPlainCpp.h). They must agree on the size and on
// where the members are; `checkImplLayout` compares them when the renderer starts (Impl's constructor), because a
// layout that differs would corrupt the renderer without a message. Each side measures in its own file
// (ImplLayout.cpp, MetalObjects.mm: not inline, so that the two measurements are two functions).
// Nothing in the original: a tool of the port.

#include <cstddef>

namespace Host::Render {

// sizeof(Renderer::Impl) and the offsets of members spread through it, from its first heading to its last
struct ImplLayout {
    size_t size;
    size_t device;
    size_t gbufferOpaque;
    size_t textures;
    size_t lightBuffer;
    size_t noiseTexture;
    size_t benchTargets;
    size_t firePass;
    size_t sun;

    bool operator==(const ImplLayout&) const = default;
};

// The two measurements are Renderer::Impl::layoutPlain (ImplLayout.cpp, a plain C++ file) and layoutObjc
// (MetalObjects.mm, an Objective-C++ file); Renderer::Impl::checkLayout compares them and stops the run when they differ

}  // namespace Host::Render
