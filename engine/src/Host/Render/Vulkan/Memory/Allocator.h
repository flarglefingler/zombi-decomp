#pragma once

#include "Gear/Types.h"
#include "Render/Vulkan/Context.h"

// Allocator: the backend's buffers and images, with their memory sub-allocated from big blocks by the Vulkan Memory
// Allocator (VMA, one MIT header, fetched at a pinned release by Vulkan.cmake). docs/after-finishing/vulkan-backend.md, 3.2.
//
// Why VMA and not one allocation per resource: the specification guarantees only 4,096 live vkAllocateMemory allocations
// (maxMemoryAllocationCount), and the Safe House alone holds 1,537 textures. VMA also decides where a resource lives (a
// unified-memory Mac next to a discrete GPU with a host-visible window), maps the host-visible ones for good, and tells
// the heap budgets. VMA's own types stay in Allocator.cpp: a handle here is a `void*`.
//
// Memory that the host writes (the staging buffers, the constant ring) may not be coherent on a desktop GPU: after writing,
// call flush(); after the GPU wrote what the host reads back, call invalidate(). Both are no-ops on coherent memory.

namespace Host::Render::Vulkan {

// How a buffer is used by the host, which picks the memory
enum class MemoryUse : u8 {
    GpuOnly,  // device-local, never mapped: vertex, index and storage buffers the host fills through staging
    Upload,  // host-visible and mapped, written sequentially by the host, read by the GPU once: staging, the constant ring
    Readback,  // host-visible, mapped, cached for the host's reads: captures, the benchmark's results
};

struct BufferDescription {
    VkDeviceSize size = 0;
    VkBufferUsageFlags usage = 0;
    MemoryUse use = MemoryUse::GpuOnly;
    bool dedicated = false;  // its own VkDeviceMemory (very large buffers)
};

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    void* allocation = nullptr;  // the allocator's handle (VmaAllocation)
    void* mapped = nullptr;  // set for an Upload or Readback buffer
    VkDeviceSize size = 0;
};

struct ImageDescription {
    u32 width = 1;
    u32 height = 1;
    u32 depth = 1;
    u32 mipLevels = 1;
    u32 arrayLayers = 1;
    VkComponentMapping swizzle{};
    bool arrayView = false;
    bool cube = false;  // six layers (a multiple of 6) viewed as a cube map
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageUsageFlags usage = 0;
    bool dedicated = false;  // the render targets and the big textures: their own VkDeviceMemory
};

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceSize bytes = 0;
    VkImageView view = VK_NULL_HANDLE;  // every level and layer, as a 2D, 2D array, cube or 3D view
    VkImageView depthView = VK_NULL_HANDLE;  // a depth-stencil image's depth aspect alone, the one a shader samples
    void* allocation = nullptr;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageAspectFlags aspect = 0;  // the image's aspects (colour, or depth and stencil)
    u32 width = 0, height = 0, depth = 1, mipLevels = 1, arrayLayers = 1;
};

// What the allocator holds, for the report: blocks are the vkAllocateMemory calls, allocations the resources in them
struct AllocatorStatistics {
    u32 blockCount = 0;
    u32 allocationCount = 0;
    u64 blockBytes = 0;
    u64 allocationBytes = 0;
};

class Allocator {
public:
    bool create(Context& context, std::string& error);
    void destroy();

    bool createBuffer(const BufferDescription& description, Buffer& buffer);
    void destroyBuffer(Buffer& buffer);

    bool createImage(const ImageDescription& description, Image& image);
    void destroyImage(Image& image);

    // Makes the host's writes to [offset, offset + size) of an Upload buffer visible to the GPU; and the GPU's writes to a
    // Readback buffer visible to the host
    void flush(const Buffer& buffer, VkDeviceSize offset = 0, VkDeviceSize size = VK_WHOLE_SIZE);
    void invalidate(const Buffer& buffer, VkDeviceSize offset = 0, VkDeviceSize size = VK_WHOLE_SIZE);

    AllocatorStatistics statistics() const;

    // The memory budget of each heap (the driver's, through VK_EXT_memory_budget when it is on): [0] to [heapCount)
    struct HeapBudget {
        u64 usage = 0, budget = 0;
    };
    u32 heapBudgets(HeapBudget* budgets, u32 capacity) const;

private:
    Context* context_ = nullptr;
    void* vma_ = nullptr;  // VmaAllocator
};

}  // namespace Host::Render::Vulkan
