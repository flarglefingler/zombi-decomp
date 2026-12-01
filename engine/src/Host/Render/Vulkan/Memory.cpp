// A buffer or an image with its own memory (Memory.h).
#include "Render/Vulkan/Memory.h"

namespace Host::Render::Vulkan {

bool createBuffer(Context& context, VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible, Buffer& buffer) {
    const FunctionTable& calls = context.functions;
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (calls.vkCreateBuffer(context.device, &info, nullptr, &buffer.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements requirements{};
    calls.vkGetBufferMemoryRequirements(context.device, buffer.buffer, &requirements);
    const VkMemoryPropertyFlags wanted =
        hostVisible ? (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
                    : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    const i32 type = context.memoryType(requirements.memoryTypeBits, wanted);
    if (type < 0) return false;
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = u32(type);
    if (calls.vkAllocateMemory(context.device, &allocation, nullptr, &buffer.memory) != VK_SUCCESS) return false;
    calls.vkBindBufferMemory(context.device, buffer.buffer, buffer.memory, 0);
    buffer.size = size;
    if (hostVisible &&
        calls.vkMapMemory(context.device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped) != VK_SUCCESS)
        return false;
    return true;
}

void destroyBuffer(Context& context, Buffer& buffer) {
    const FunctionTable& calls = context.functions;
    if (buffer.mapped) calls.vkUnmapMemory(context.device, buffer.memory);
    if (buffer.buffer) calls.vkDestroyBuffer(context.device, buffer.buffer, nullptr);
    if (buffer.memory) calls.vkFreeMemory(context.device, buffer.memory, nullptr);
    buffer = {};
}

bool createImage(Context& context, u32 width, u32 height, VkFormat format, VkImageUsageFlags usage, Image& image) {
    const FunctionTable& calls = context.functions;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {width, height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (calls.vkCreateImage(context.device, &info, nullptr, &image.image) != VK_SUCCESS) return false;
    VkMemoryRequirements requirements{};
    calls.vkGetImageMemoryRequirements(context.device, image.image, &requirements);
    const i32 type = context.memoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type < 0) return false;
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = u32(type);
    if (calls.vkAllocateMemory(context.device, &allocation, nullptr, &image.memory) != VK_SUCCESS) return false;
    calls.vkBindImageMemory(context.device, image.image, image.memory, 0);
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = image.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (calls.vkCreateImageView(context.device, &view, nullptr, &image.view) != VK_SUCCESS) return false;
    image.format = format;
    image.width = width;
    image.height = height;
    return true;
}

void destroyImage(Context& context, Image& image) {
    const FunctionTable& calls = context.functions;
    if (image.view) calls.vkDestroyImageView(context.device, image.view, nullptr);
    if (image.image) calls.vkDestroyImage(context.device, image.image, nullptr);
    if (image.memory) calls.vkFreeMemory(context.device, image.memory, nullptr);
    image = {};
}

}  // namespace Host::Render::Vulkan
