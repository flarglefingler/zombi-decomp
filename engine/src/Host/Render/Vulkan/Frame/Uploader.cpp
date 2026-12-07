// Uploads through the frame's staging buffer (Uploader.h).
#include "Render/Vulkan/Frame/Uploader.h"

#include <algorithm>
#include <cstring>
#include <memory>

namespace Host::Render::Vulkan {

bool Uploader::stage(Frame& frame, const void* data, VkDeviceSize size, VkBuffer& buffer, VkDeviceSize& offset) {
    // A buffer-to-image copy's offset must be a multiple of optimalBufferCopyOffsetAlignment and of the texel block (at most
    // 16 bytes: a power of two), and 4: the larger of the two is a multiple of each
    const VkDeviceSize alignment = std::max<VkDeviceSize>(context_.limits.optimalBufferCopyOffsetAlignment, 16);
    StagingSlice slice;
    if (frame.staging.allocate(size, alignment, slice)) {
        std::memcpy(slice.pointer, data, size);
        buffer = slice.buffer;
        offset = slice.offset;
        return true;
    }
    // The frame's budget is spent, or this one upload is bigger than all of it: a one-off buffer, retired with the frame
    auto oneOff = std::make_shared<Buffer>();
    BufferDescription description;
    description.size = size;
    description.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    description.use = MemoryUse::Upload;
    if (!allocator_.createBuffer(description, *oneOff)) return false;
    std::memcpy(oneOff->mapped, data, size);
    allocator_.flush(*oneOff);
    buffer = oneOff->buffer;
    offset = 0;
    Allocator* allocator = &allocator_;
    frame.retire([allocator, oneOff] { allocator->destroyBuffer(*oneOff); });
    oneOff_++;
    return true;
}

bool Uploader::uploadBuffer(Frame& frame, const Buffer& destination, VkDeviceSize offset, const void* data,
                            VkDeviceSize size) {
    VkBuffer source = VK_NULL_HANDLE;
    VkDeviceSize sourceOffset = 0;
    if (!stage(frame, data, size, source, sourceOffset)) return false;
    tracker_.useBuffer(destination.buffer, BufferUse::TransferDestination);
    tracker_.flush(context_.functions, frame.commands);
    const VkBufferCopy region{sourceOffset, offset, size};
    context_.functions.vkCmdCopyBuffer(frame.commands, source, destination.buffer, 1, &region);
    return true;
}

bool Uploader::uploadImage(Frame& frame, const Image& image, u32 mipLevel, u32 arrayLayer, const void* data,
                           VkDeviceSize size) {
    VkBuffer source = VK_NULL_HANDLE;
    VkDeviceSize sourceOffset = 0;
    if (!stage(frame, data, size, source, sourceOffset)) return false;
    SubresourceRange range;
    range.baseMip = mipLevel;
    range.mipCount = 1;
    range.baseLayer = arrayLayer;
    range.layerCount = 1;
    tracker_.use(image.image, ImageUse::TransferDestination, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, range);
    tracker_.flush(context_.functions, frame.commands);
    VkBufferImageCopy region{};
    region.bufferOffset = sourceOffset;
    region.imageSubresource = {image.aspect, mipLevel, arrayLayer, 1};
    region.imageExtent = {std::max(image.width >> mipLevel, 1u), std::max(image.height >> mipLevel, 1u),
                          std::max(image.depth >> mipLevel, 1u)};
    context_.functions.vkCmdCopyBufferToImage(frame.commands, source, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                              1, &region);
    return true;
}

}  // namespace Host::Render::Vulkan
