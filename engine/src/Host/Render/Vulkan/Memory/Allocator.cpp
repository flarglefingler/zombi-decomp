// Buffers and images over the Vulkan Memory Allocator (Allocator.h).
//
// VMA is configured here and nowhere else: its functions are not linked (the table of FunctionTable.h gives it
// vkGetInstanceProcAddr and vkGetDeviceProcAddr, and it fetches the rest, VMA_DYNAMIC_VULKAN_FUNCTIONS), and it is
// told the Vulkan version the backend is written for.
#include "Render/Vulkan/Memory/Allocator.h"

#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#define VMA_VULKAN_VERSION 1003000
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>

#include <algorithm>
#include <cstdio>

namespace Host::Render::Vulkan {

namespace {

VmaAllocator allocatorOf(void* handle) { return static_cast<VmaAllocator>(handle); }

bool hasDepth(VkFormat format) {
    return format >= VK_FORMAT_D16_UNORM && format <= VK_FORMAT_D32_SFLOAT_S8_UINT && format != VK_FORMAT_S8_UINT;
}

bool hasStencil(VkFormat format) {
    return format == VK_FORMAT_S8_UINT || format == VK_FORMAT_D16_UNORM_S8_UINT ||
           format == VK_FORMAT_D24_UNORM_S8_UINT || format == VK_FORMAT_D32_SFLOAT_S8_UINT;
}

}  // namespace

bool Allocator::create(Context& context, std::string& error) {
    context_ = &context;
    VmaVulkanFunctions functions{};
    functions.vkGetInstanceProcAddr = context.functions.vkGetInstanceProcAddr;
    functions.vkGetDeviceProcAddr = context.functions.vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo info{};
    info.physicalDevice = context.physicalDevice;
    info.device = context.device;
    info.instance = context.instance;
    info.vulkanApiVersion = context.report.negotiatedVersion;
    info.pVulkanFunctions = &functions;
    if (context.report.memoryBudget) info.flags |= VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT;
    VmaAllocator allocator = VK_NULL_HANDLE;
    const VkResult result = vmaCreateAllocator(&info, &allocator);
    if (result != VK_SUCCESS) {
        error = "vmaCreateAllocator failed (" + std::to_string(int(result)) + ")";
        return false;
    }
    vma_ = allocator;
    return true;
}

void Allocator::destroy() {
    if (vma_) vmaDestroyAllocator(allocatorOf(vma_));
    vma_ = nullptr;
    context_ = nullptr;
}

bool Allocator::createBuffer(const BufferDescription& description, Buffer& buffer) {
    buffer = Buffer();
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = description.size;
    info.usage = description.usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO;
    if (description.dedicated) allocation.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    switch (description.use) {
        case MemoryUse::GpuOnly:
            allocation.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
            break;
        case MemoryUse::Upload:
            // Sequential writes: write-combined memory is fine, and on a GPU with a host-visible device-local heap VMA uses it
            allocation.flags |=
                VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
            break;
        case MemoryUse::Readback:
            allocation.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
            allocation.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            allocation.flags |= VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
            break;
    }
    VmaAllocationInfo allocationInfo{};
    VmaAllocation handle = VK_NULL_HANDLE;
    if (vmaCreateBuffer(allocatorOf(vma_), &info, &allocation, &buffer.buffer, &handle, &allocationInfo) !=
        VK_SUCCESS) {
        buffer = Buffer();
        return false;
    }
    buffer.allocation = handle;
    buffer.mapped = allocationInfo.pMappedData;
    buffer.size = description.size;
    return true;
}

void Allocator::destroyBuffer(Buffer& buffer) {
    if (buffer.buffer)
        vmaDestroyBuffer(allocatorOf(vma_), buffer.buffer, static_cast<VmaAllocation>(buffer.allocation));
    buffer = Buffer();
}

bool Allocator::createImage(const ImageDescription& description, Image& image) {
    image = Image();
    const FunctionTable& calls = context_->functions;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = description.depth > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    info.format = description.format;
    info.extent = {description.width, description.height, description.depth};
    info.mipLevels = description.mipLevels;
    info.arrayLayers = description.arrayLayers;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = description.usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (description.cube) info.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (description.dedicated) allocation.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    VmaAllocation handle = VK_NULL_HANDLE;
    if (vmaCreateImage(allocatorOf(vma_), &info, &allocation, &image.image, &handle, nullptr) != VK_SUCCESS) {
        image = Image();
        return false;
    }
    image.allocation = handle;
    VmaAllocationInfo allocationInfo{};
    vmaGetAllocationInfo(allocatorOf(vma_), handle, &allocationInfo);
    image.bytes = allocationInfo.size;
    image.format = description.format;
    image.width = description.width;
    image.height = description.height;
    image.depth = description.depth;
    image.mipLevels = description.mipLevels;
    image.arrayLayers = description.arrayLayers;
    if (hasDepth(description.format)) image.aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
    if (hasStencil(description.format)) image.aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
    if (!image.aspect) image.aspect = VK_IMAGE_ASPECT_COLOR_BIT;

    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = image.image;
    view.format = description.format;
    view.components = description.swizzle;
    if (description.depth > 1)
        view.viewType = VK_IMAGE_VIEW_TYPE_3D;
    else if (description.cube)
        view.viewType = description.arrayLayers > 6 ? VK_IMAGE_VIEW_TYPE_CUBE_ARRAY : VK_IMAGE_VIEW_TYPE_CUBE;
    else
        view.viewType =
            description.arrayView || description.arrayLayers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    view.subresourceRange = {image.aspect, 0, description.mipLevels, 0, description.arrayLayers};
    // The view above has every aspect the image has, which an attachment may use; a shader samples one aspect, so a depth
    // image that is sampled gets a second view of its depth alone below
    if (calls.vkCreateImageView(context_->device, &view, nullptr, &image.view) != VK_SUCCESS) {
        destroyImage(image);
        return false;
    }
    if (hasDepth(description.format) && (description.usage & VK_IMAGE_USAGE_SAMPLED_BIT)) {
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (calls.vkCreateImageView(context_->device, &view, nullptr, &image.depthView) != VK_SUCCESS) {
            destroyImage(image);
            return false;
        }
    }
    return true;
}

void Allocator::destroyImage(Image& image) {
    const FunctionTable& calls = context_->functions;
    if (image.depthView) calls.vkDestroyImageView(context_->device, image.depthView, nullptr);
    if (image.view) calls.vkDestroyImageView(context_->device, image.view, nullptr);
    if (image.image) vmaDestroyImage(allocatorOf(vma_), image.image, static_cast<VmaAllocation>(image.allocation));
    image = Image();
}

void Allocator::flush(const Buffer& buffer, VkDeviceSize offset, VkDeviceSize size) {
    vmaFlushAllocation(allocatorOf(vma_), static_cast<VmaAllocation>(buffer.allocation), offset, size);
}

void Allocator::invalidate(const Buffer& buffer, VkDeviceSize offset, VkDeviceSize size) {
    vmaInvalidateAllocation(allocatorOf(vma_), static_cast<VmaAllocation>(buffer.allocation), offset, size);
}

AllocatorStatistics Allocator::statistics() const {
    VmaTotalStatistics total{};
    vmaCalculateStatistics(allocatorOf(vma_), &total);
    AllocatorStatistics statistics;
    statistics.blockCount = total.total.statistics.blockCount;
    statistics.allocationCount = total.total.statistics.allocationCount;
    statistics.blockBytes = total.total.statistics.blockBytes;
    statistics.allocationBytes = total.total.statistics.allocationBytes;
    return statistics;
}

u32 Allocator::heapBudgets(HeapBudget* budgets, u32 capacity) const {
    VmaBudget all[VK_MAX_MEMORY_HEAPS] = {};
    vmaGetHeapBudgets(allocatorOf(vma_), all);
    const u32 count = std::min<u32>(context_->memory.memoryHeapCount, capacity);
    for (u32 i = 0; i < count; i++) budgets[i] = {all[i].usage, all[i].budget};
    return count;
}

}  // namespace Host::Render::Vulkan
