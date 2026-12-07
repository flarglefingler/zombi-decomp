// The frame's staging buffer (StagingBuffer.h).
#include "Render/Vulkan/Memory/StagingBuffer.h"

#include <algorithm>

namespace Host::Render::Vulkan {

bool StagingBuffer::create(Allocator& allocator, VkDeviceSize capacity) {
    allocator_ = &allocator;
    BufferDescription description;
    description.size = capacity;
    description.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    description.use = MemoryUse::Upload;
    used_ = 0;
    peak_ = 0;
    return allocator.createBuffer(description, buffer_);
}

void StagingBuffer::destroy() {
    if (allocator_) allocator_->destroyBuffer(buffer_);
    allocator_ = nullptr;
}

bool StagingBuffer::allocate(VkDeviceSize size, VkDeviceSize alignment, StagingSlice& slice) {
    const VkDeviceSize start = (used_ + alignment - 1) / alignment * alignment;
    if (size > buffer_.size || start > buffer_.size - size) return false;
    slice.buffer = buffer_.buffer;
    slice.offset = start;
    slice.pointer = static_cast<u8*>(buffer_.mapped) + start;
    slice.size = size;
    used_ = start + size;
    peak_ = std::max(peak_, used_);
    return true;
}

void StagingBuffer::flush() {
    if (used_) allocator_->flush(buffer_, 0, used_);
}

void StagingBuffer::reset() { used_ = 0; }

}  // namespace Host::Render::Vulkan
