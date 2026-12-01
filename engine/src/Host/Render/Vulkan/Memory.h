#pragma once

#include "Gear/Types.h"
#include "Render/Vulkan/Context.h"

// Memory: a buffer or an image with its own device memory, the one allocation per resource that the spike needs.
//
// This is NOT the backend's allocator: the game keeps 1,537 textures resident in the Safe House alone
// (docs/performance_report.md, section 5), and the specification guarantees only 4,096 live allocations
// (maxMemoryAllocationCount), so the backend sub-allocates from big blocks; vulkan-backend.md 3.2 chooses the Vulkan
// Memory Allocator for that. These helpers are what the spike, the first frames and the small targets use until it lands.

namespace Host::Render::Vulkan {

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;  // set for a host-visible buffer
    VkDeviceSize size = 0;
};

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    u32 width = 0, height = 0;
};

// A buffer of `size` bytes; `hostVisible` maps it (coherent) for the CPU
bool createBuffer(Context& context, VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible, Buffer& buffer);
void destroyBuffer(Context& context, Buffer& buffer);

// A 2D image of one mip and layer, optimal tiling, with a colour view
bool createImage(Context& context, u32 width, u32 height, VkFormat format, VkImageUsageFlags usage, Image& image);
void destroyImage(Context& context, Image& image);

}  // namespace Host::Render::Vulkan
