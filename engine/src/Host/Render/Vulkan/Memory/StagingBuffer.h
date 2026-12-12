#pragma once

#include "Render/Vulkan/Memory/Allocator.h"

// StagingBuffer: the host-visible memory the host writes texel and vertex data into before a copy command moves it to the
// device. Metal fills a texture with `replaceRegion` and needs none; Vulkan uploads through a staging buffer and
// vkCmdCopyBufferToImage on the same queue (vulkan-backend.md 3.5). One per frame in flight: a linear buffer that is
// handed out in order, and emptied (reset) once the GPU has finished the frame that used it.
//
// When a frame asks for more than is left (a level's loading frames), allocate() says no and the caller defers the rest to
// the next frame: the budget a frame (docs/performance_report.md, section 7) is the buffer's size. Frame/Uploader.h does
// that, and falls back to a one-off buffer for a single upload bigger than the whole staging buffer.

namespace Host::Render::Vulkan {

struct StagingSlice {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    u8* pointer = nullptr;  // where the host writes
    VkDeviceSize size = 0;
};

class StagingBuffer {
public:
    bool create(Allocator& allocator, VkDeviceSize capacity);
    void destroy();

    // The next `size` bytes at a multiple of `alignment`; false when the buffer has not that much left this frame
    bool allocate(VkDeviceSize size, VkDeviceSize alignment, StagingSlice& slice);

    // Makes everything written since reset() visible to the GPU (a no-op on coherent memory): call before the submit
    void flush();

    // The GPU is done with the frame: the whole buffer is free again
    void reset();

    VkDeviceSize capacity() const { return buffer_.size; }
    VkDeviceSize used() const { return used_; }
    VkDeviceSize peak() const { return peak_; }  // the most any frame has used so far

private:
    Allocator* allocator_ = nullptr;
    Buffer buffer_;
    VkDeviceSize used_ = 0;
    VkDeviceSize peak_ = 0;
};

}  // namespace Host::Render::Vulkan
