#pragma once

#include "Gear/Types.h"

// PixelFormat: the formats the renderer's interface names (Renderer::kColorFormat, kDepthFormat, FrameTarget::format), as the
// backend-neutral words each backend maps to its own: Render/Metal/PixelFormatMetal.h gives MTLPixelFormat's numbers (80 and
// 252), a Vulkan backend gives VkFormat's (B8G8R8A8_UNORM, D32_SFLOAT; docs/after-finishing/vulkan-backend.md 3.8). The
// renderer's own targets name more formats (RGBA16Float, RGB10A2, the block formats); those are the backend's and do not
// cross this interface.
// Nothing in the original: a tool of the port (the exe's formats are Direct3D 9's D3DFORMAT).

namespace Host::Render {

enum class PixelFormat : u32 {
    Bgra8Unorm,  // the window's colour target: the swapchain's, the offscreen frames' (blue, green, red, alpha, 8 bits each)
    Depth32Float,  // the renderer's own depth targets (the G-buffer's, the shadow maps', the environment captures')
};

}  // namespace Host::Render
