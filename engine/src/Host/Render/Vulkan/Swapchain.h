#pragma once

#include <vector>

#include "Gear/Types.h"
#include "Render/Vulkan/Context.h"

// Swapchain: the window's images, the Vulkan side of Platform::drawFrame (acquire, draw, present).
//
// The format is B8G8R8A8_UNORM, the Metal layer's pixel format (Renderer::kColorFormat 80, BGRA8Unorm): the game's
// frames are display-referred 8-bit and the gamma ramp is applied by the game's own pass, so the presentation is not
// sRGB-encoded by the surface. The images carry TRANSFER_SRC so a frame can be read back (the capture, the spike's
// comparison). One render-finished semaphore per image, not per frame in flight: the presentation engine holds the
// semaphore until the image comes back (vulkan-backend.md 3.5). At least kFramesInFlight (3) images.

namespace Host::Render::Vulkan {

class Swapchain {
public:
    // Makes the swapchain, or remakes it over the old one (a resize, or an out-of-date image): the caller has waited for the
    // GPU to be idle first. `vsync`: FIFO, the mode every driver has; off: MAILBOX or IMMEDIATE where there is one.
    bool create(Context& context, u32 width, u32 height, bool vsync = true);
    void destroy(Context& context);

    // The next image: 0 on success with `index` set, 1 when the swapchain is out of date (recreate it), -1 on a failure or when
    // no image came within `timeoutNanoseconds` (a window the system does not show: the run says so and does not hang)
    int acquire(Context& context, VkSemaphore imageAvailable, u32& index, u64 timeoutNanoseconds = 5000000000ull);

    // Presents `index` once its render-finished semaphore is signalled; same return as acquire
    int present(Context& context, u32 index);

    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_B8G8R8A8_UNORM;
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    VkExtent2D extent{};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkSemaphore> renderFinished;  // per image
};

}  // namespace Host::Render::Vulkan
