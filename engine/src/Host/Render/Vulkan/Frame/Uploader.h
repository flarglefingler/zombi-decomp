#pragma once

#include "Render/Vulkan/Frame/Frames.h"
#include "Render/Vulkan/Sync/StateTracker.h"

// Uploader: copies the host's bytes to device buffers and images through the frame's staging buffer, with the barriers the
// StateTracker infers. Metal fills a texture with `replaceRegion` and has no staging; Vulkan writes the bytes into the
// frame's host-visible staging buffer and records vkCmdCopyBufferToImage on the frame's command buffer, on the same queue
// (docs/after-finishing/vulkan-backend.md, 3.5). The copy waits its turn in the frame's command stream, so a texture that is
// uploaded and then sampled by a later pass of the same frame needs nothing more than the tracker's barrier.
//
// A frame's staging buffer is a budget (the loading frames' texture uploads, `prepareSceneResources` already spreads the
// preparation); when it is full, or one upload is bigger than all of it, the upload goes through a one-off host-visible
// buffer that the frame retires once the GPU has finished with it. So an upload always succeeds, and staging.peak() says how
// close to the budget the frames came.

namespace Host::Render::Vulkan {

class Uploader {
public:
    Uploader(Context& context, Allocator& allocator, StateTracker& tracker)
        : context_(context), allocator_(allocator), tracker_(tracker) {}

    // `size` bytes to `destination` at `offset`; the buffer is left as a transfer destination in the tracker
    bool uploadBuffer(Frame& frame, const Buffer& destination, VkDeviceSize offset, const void* data,
                      VkDeviceSize size);

    // One mip level of one layer of `image` (tightly packed rows of `width` by `height` texels, or blocks for a compressed
    // format); the subresource is left as a transfer destination in the tracker. The caller then uses the image
    // (ImageUse::Sampled) and the tracker emits the barrier.
    bool uploadImage(Frame& frame, const Image& image, u32 mipLevel, u32 arrayLayer, const void* data,
                     VkDeviceSize size);

    // How many uploads went through a one-off buffer because the frame's staging buffer was full
    u32 oneOffUploads() const { return oneOff_; }

private:
    bool stage(Frame& frame, const void* data, VkDeviceSize size, VkBuffer& buffer, VkDeviceSize& offset);

    Context& context_;
    Allocator& allocator_;
    StateTracker& tracker_;
    u32 oneOff_ = 0;
};

}  // namespace Host::Render::Vulkan
