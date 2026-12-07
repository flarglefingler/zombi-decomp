#pragma once

#include "Render/Vulkan/Memory/Allocator.h"

// ConstantRing: the shaders' constants, one host-visible buffer per frame in flight, written once per use and bound with a
// dynamic uniform-buffer offset (vulkan-backend.md 3.4). Metal passes the same 93 blocks inline (`setVertexBytes`,
// `setFragmentBytes`); Vulkan's push constants are only 128 bytes guaranteed and `DrawUniforms` is about 0.7 KB.
//
// The set-0 uniform bindings are UNIFORM_BUFFER_DYNAMIC (Descriptor/PipelineLayouts.h): a pass writes a descriptor that
// names the ring's buffer with the block's size as the range, once, and then binds it with a different dynamic offset for
// every block the ring hands out. Each block is aligned to limits.minUniformBufferOffsetAlignment, which the ring reads
// from the device (16 on this Mac, up to 256 on some desktop GPUs): the ring never assumes 16.
//
// A frame's ring is a linear buffer, emptied (reset) when the GPU has finished the frame. Safe House frames need well under
// 4 MiB (1,176 draws of about 0.7 KB, plus the frame's blocks); the default is 8 MiB, and peak() says what a frame used.

namespace Host::Render::Vulkan {

struct ConstantBlock {
    u32 dynamicOffset = 0;  // for vkCmdBindDescriptorSets
    u8* pointer = nullptr;  // where the host wrote
    u32 range = 0;  // the descriptor's range: what the shader declares of the block
};

class ConstantRing {
public:
    bool create(Context& context, Allocator& allocator, VkDeviceSize capacity = 8u << 20);
    void destroy();

    // Copies `size` bytes into the ring (aligned) and returns where; `range` is the size the descriptor will declare for
    // the block (the shader's declared block size, at least `size`; 0: `size`). False when the ring is full this frame.
    bool write(const void* data, u32 size, ConstantBlock& block, u32 range = 0);

    // A block to fill in place, without a copy
    bool allocate(u32 size, ConstantBlock& block, u32 range = 0);

    // The descriptor write that names the ring for a block of `range` bytes (offset 0: the dynamic offset moves it)
    VkDescriptorBufferInfo descriptor(u32 range) const { return {buffer_.buffer, 0, range}; }

    void flush();  // the host's writes are visible to the GPU: before the submit
    void reset();  // the GPU has finished the frame

    VkBuffer buffer() const { return buffer_.buffer; }
    VkDeviceSize capacity() const { return buffer_.size; }
    VkDeviceSize used() const { return used_; }
    VkDeviceSize peak() const { return peak_; }
    u32 alignment() const { return alignment_; }

private:
    Allocator* allocator_ = nullptr;
    Buffer buffer_;
    VkDeviceSize used_ = 0;
    VkDeviceSize peak_ = 0;
    u32 alignment_ = 16;
    u32 maxRange_ = 16384;
};

}  // namespace Host::Render::Vulkan
