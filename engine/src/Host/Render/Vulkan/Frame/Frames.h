#pragma once

#include <functional>
#include <vector>

#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/Descriptor/DescriptorAllocator.h"
#include "Render/Vulkan/Memory/Allocator.h"
#include "Render/Vulkan/Memory/ConstantRing.h"
#include "Render/Vulkan/Memory/StagingBuffer.h"

// Frames: the three frames in flight and what each owns (docs/after-finishing/vulkan-backend.md, 3.5). Metal's layer keeps
// three drawables in flight (`kBenchDrawableSlots`); Vulkan makes that explicit. A frame has
//
//   - a command pool and the one primary command buffer the frame records into, reset together when the frame comes round;
//   - a fence, signalled when the GPU has finished the frame, which begin() waits on before reusing anything;
//   - the semaphore the swapchain's acquire signals (imageAvailable); the semaphore the presentation engine waits on is per
//     swapchain image, not per frame (Swapchain.h: it is held until the image comes back);
//   - the constant ring (the shaders' constants, bound with dynamic offsets), the staging buffer and a descriptor allocator,
//     all emptied when the frame comes round: a set or a buffer the GPU is still reading is never rewritten;
//   - a list of things to destroy once the GPU is done with the frame (a one-off staging buffer, a texture that was
//     replaced), which is what makes freeing a resource that the last frames used safe.
//
// One queue runs everything in submission order, so the frames need no ordering between themselves beyond their fences.

namespace Host::Render::Vulkan {

constexpr u32 kFramesInFlight = 3;
constexpr VkPipelineStageFlags2 kAcquireStage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

struct Frame {
    u32 index = 0;  // 0 to kFramesInFlight - 1
    u64 number = 0;  // since the start, from 1
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;  // begun by Frames::begin, ended by submit
    VkFence fence = VK_NULL_HANDLE;
    VkSemaphore imageAvailable = VK_NULL_HANDLE;
    ConstantRing constants;
    StagingBuffer staging;
    DescriptorAllocator descriptors;

    // `destroy` runs when the GPU has finished this frame
    void retire(std::function<void()> destroy) { retired_.push_back(std::move(destroy)); }

private:
    friend class Frames;
    std::vector<std::function<void()>> retired_;
    bool submitted_ = false;
};

struct FramesOptions {
    VkDeviceSize constantCapacity = 8u << 20;  // per frame: the Safe House needs well under 4 MiB
    VkDeviceSize stagingCapacity = 16u << 20;  // per frame: the budget of texture uploads a frame
    u32 descriptorSetsPerPool = 256;
    void (*diagnostic)(const char*) = nullptr;
};

class Frames {
public:
    bool create(Context& context, Allocator& allocator, const FramesOptions& options, std::string& error);
    void destroy();

    // The next frame: waits for the GPU to have finished its last use, empties its ring, staging buffer and descriptors, runs
    // what it retired, resets its command pool and begins the command buffer (one-time submit)
    Frame& begin();

    // Ends the command buffer and submits it: waits `imageAvailable` at the colour-attachment-output stage when
    // `waitImageAvailable`, signals `signal` (the swapchain image's render-finished semaphore) when it is not null, and the
    // frame's fence when it is done. The ring and the staging buffer are flushed first (non-coherent memory).
    bool submit(Frame& frame, bool waitImageAvailable = false, VkSemaphore signal = VK_NULL_HANDLE);

    // The frame was begun and cannot be submitted (the swapchain was out of date): its slot is the next begin()'s again
    void cancel(Frame& frame);

    // Waits for every frame the GPU has (before a resize, or the end)
    void waitIdle();

    // Waits for this frame's fence (a capture reads what the frame wrote)
    void wait(Frame& frame);

    Frame& at(u32 index) { return frames_[index]; }
    u64 framesBegun() const { return counter_; }

private:
    void (*diagnostic_)(const char*) = nullptr;
    void check(VkResult result, const char* operation, const Frame& frame) const;
    Context* context_ = nullptr;
    Frame frames_[kFramesInFlight];
    u64 counter_ = 0;
    u32 next_ = 0;
};

}  // namespace Host::Render::Vulkan
