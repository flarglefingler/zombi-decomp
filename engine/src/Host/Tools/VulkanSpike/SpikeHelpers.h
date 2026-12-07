#pragma once

#include <cstring>
#include <vector>

#include "Tools/VulkanSpike/FullScreenPass.h"

// The small things every part of the spike does through the backend: an image the tracker knows, a frame that runs one
// recording and waits, and a read-back of an image or a buffer.
namespace Host::Render::Vulkan::Spike {

inline bool makeImage(Services& services, u32 width, u32 height, VkFormat format, VkImageUsageFlags usage,
                      Image& image) {
    ImageDescription description;
    description.width = width;
    description.height = height;
    description.format = format;
    description.usage = usage;
    if (!services.allocator.createImage(description, image)) return false;
    services.tracker.addImage(image.image, image.aspect, image.mipLevels, image.arrayLayers);
    return true;
}

inline void dropImage(Services& services, Image& image) {
    if (!image.image) return;
    services.tracker.removeImage(image.image);
    services.allocator.destroyImage(image);
}

inline bool makeBuffer(Services& services, VkDeviceSize size, VkBufferUsageFlags usage, MemoryUse use, Buffer& buffer) {
    BufferDescription description;
    description.size = size;
    description.usage = usage;
    description.use = use;
    if (!services.allocator.createBuffer(description, buffer)) return false;
    services.tracker.addBuffer(buffer.buffer);
    return true;
}

inline void dropBuffer(Services& services, Buffer& buffer) {
    if (!buffer.buffer) return;
    services.tracker.removeBuffer(buffer.buffer);
    services.allocator.destroyBuffer(buffer);
}

// One frame of the backend: begins it, lets `record` fill its command buffer, submits and waits for the GPU. `record`
// returns false when it cannot (the frame is then cancelled and its slot comes round again).
template <class Record>
bool runFrame(Services& services, Record&& record) {
    Frame& frame = services.frames.begin();
    if (!record(frame)) {
        services.frames.cancel(frame);
        return false;
    }
    services.tracker.flush(services.context.functions, frame.commands);
    if (!services.frames.submit(frame)) return false;
    services.frames.wait(frame);
    return true;
}

// Copies the image's first level into a read-back buffer (the barrier from whatever the image was doing comes from the tracker)
inline void copyImageToBuffer(Services& services, Frame& frame, const Image& image, VkExtent2D extent,
                              VkBuffer buffer) {
    services.tracker.use(image.image, ImageUse::TransferSource);
    services.tracker.flush(services.context.functions, frame.commands);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {extent.width, extent.height, 1};
    services.context.functions.vkCmdCopyImageToBuffer(frame.commands, image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                                      buffer, 1, &region);
}

}  // namespace Host::Render::Vulkan::Spike
