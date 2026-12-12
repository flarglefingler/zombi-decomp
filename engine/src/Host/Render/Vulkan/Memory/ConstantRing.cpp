// The per-frame constant ring (ConstantRing.h).
#include "Render/Vulkan/Memory/ConstantRing.h"

#include <algorithm>
#include <cstring>

namespace Host::Render::Vulkan {

bool ConstantRing::create(Context& context, Allocator& allocator, VkDeviceSize capacity) {
    allocator_ = &allocator;
    alignment_ = std::max<u32>(
        {u32(context.limits.minUniformBufferOffsetAlignment), u32(context.limits.minStorageBufferOffsetAlignment), 4});
    maxRange_ = context.limits.maxUniformBufferRange;
    BufferDescription description;
    description.size = capacity;
    description.usage =
        VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    description.use = MemoryUse::Upload;
    used_ = 0;
    peak_ = 0;
    return allocator.createBuffer(description, buffer_);
}

void ConstantRing::destroy() {
    if (allocator_) allocator_->destroyBuffer(buffer_);
    allocator_ = nullptr;
}

bool ConstantRing::allocate(u32 size, ConstantBlock& block, u32 range) {
    range = std::max(range, size);
    if (range > maxRange_) return false;
    const VkDeviceSize start = (used_ + alignment_ - 1) / alignment_ * alignment_;
    // The descriptor's range may not run past the buffer: the block plus the rest of its declared range must fit
    if (start + range > buffer_.size) return false;
    block.dynamicOffset = u32(start);
    block.pointer = static_cast<u8*>(buffer_.mapped) + start;
    block.range = range;
    used_ = start +
            range;  // the whole declared range is the block's: the next block does not overlap what the shader may read
    peak_ = std::max(peak_, used_);
    return true;
}

bool ConstantRing::write(const void* data, u32 size, ConstantBlock& block, u32 range) {
    if (!allocate(size, block, range)) return false;
    std::memcpy(block.pointer, data, size);
    // A block declared larger than what was written is zeroed past the data, so the shader reads no stale bytes
    if (block.range > size) std::memset(block.pointer + size, 0, block.range - size);
    return true;
}

void ConstantRing::flush() {
    if (used_) allocator_->flush(buffer_, 0, used_);  // VMA rounds the range to nonCoherentAtomSize
}

void ConstantRing::reset() { used_ = 0; }

}  // namespace Host::Render::Vulkan
