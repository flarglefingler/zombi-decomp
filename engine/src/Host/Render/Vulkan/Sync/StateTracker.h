#pragma once

#include <unordered_map>
#include <vector>

#include "Gear/Types.h"
#include "Render/Vulkan/FunctionTable.h"

// StateTracker: the barriers of a frame, inferred from how each image and buffer is used instead of placed by hand
// (docs/after-finishing/vulkan-backend.md, 3.5). The frame has about 30 targets read and written by 50 passes; Metal
// orders them itself, Vulkan wants a synchronization2 barrier whenever the use of a resource changes. Each tracked image
// remembers, for every mip level and array layer, its layout, the stages and accesses of its last write, the stages that
// have read it since, and what the last barrier already made visible. A pass says how it is about to use a resource and the
// tracker queues the barrier that makes it correct, or none when none is needed:
//
//   - a change of layout (colour attachment to sampled, transfer destination to sampled, ...);
//   - a read after a write (the write is made available and visible to the reader's stages and accesses), and a second
//     reader in a stage the first barrier did not cover;
//   - a write after a write, and a write after reads (an execution dependency on the readers);
//   - nothing between two reads in one layout.
//
// The tracker is the recording order's state: the one queue executes commands in submission order, so the state at the end
// of a frame is the state the next frame starts with. Queued barriers are emitted by flush(), as one vkCmdPipelineBarrier2
// for all of them: call it before the command that depends on the new use (a pass's vkCmdBeginRendering, a copy).
//
// A swapchain image is `invalidate`d when it is acquired: its contents are dropped (UNDEFINED) and the first use waits on
// the stage the acquire semaphore is waited at.

namespace Host::Render::Vulkan {

enum class ImageUse : u8 {
    ColorAttachment,  // a colour target the pass writes (and blends with)
    ColorAttachmentLocalRead,  // a colour target the pass also reads as an input attachment (dynamic rendering local read)
    DepthStencilAttachment,  // depth and stencil tested and written
    DepthStencilReadOnly,  // depth tested without writes, and samplable in the same pass
    Sampled,  // a shader reads it through a sampler; the stages are the shader stages named in use()
    StorageRead,
    StorageWrite,
    StorageReadWrite,
    TransferSource,
    TransferDestination,
    Present,
};

enum class BufferUse : u8 {
    TransferSource,
    TransferDestination,
    VertexRead,
    IndexRead,
    UniformRead,
    StorageRead,
    StorageWrite,
    StorageReadWrite,
    IndirectRead,
};

// The part of an image a use covers (all of it by default)
struct SubresourceRange {
    u32 baseMip = 0;
    u32 mipCount = VK_REMAINING_MIP_LEVELS;
    u32 baseLayer = 0;
    u32 layerCount = VK_REMAINING_ARRAY_LAYERS;
};

class StateTracker {
public:
    // The image is known to the tracker from here, in `layout` (UNDEFINED for a new one)
    void addImage(VkImage image, VkImageAspectFlags aspect, u32 mipLevels, u32 arrayLayers,
                  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED);
    void removeImage(VkImage image);
    void addBuffer(VkBuffer buffer);
    void removeBuffer(VkBuffer buffer);

    // The image's contents are dropped (a swapchain image just acquired): UNDEFINED, and the first use waits on `waitStage`
    void invalidateImage(VkImage image, VkPipelineStageFlags2 waitStage);

    // Queues the barrier the use needs, if any, and records the new state. `shaderStages` is the stage that reads or writes
    // it for the shader uses (Sampled, Storage*, UniformRead): fragment shader by default
    void use(VkImage image, ImageUse use, VkPipelineStageFlags2 shaderStages = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
             const SubresourceRange& range = {});
    void useBuffer(VkBuffer buffer, BufferUse use,
                   VkPipelineStageFlags2 shaderStages = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);

    // Emits the queued barriers into `commands` as one vkCmdPipelineBarrier2; returns how many barriers there were
    u32 flush(const FunctionTable& calls, VkCommandBuffer commands);

    // Inside a rendering that reads its own colour target through an input attachment (the shaft composite, the LDR bloom
    // composite): what an earlier draw wrote is made visible to the fragment shader's input read, pixel by pixel. Between two
    // draws of the rendering that overlap, the barrier is recorded again.
    static void recordLocalReadBarrier(const FunctionTable& calls, VkCommandBuffer commands);

    VkImageLayout layout(VkImage image, u32 mipLevel = 0, u32 arrayLayer = 0) const;
    u32 pendingBarriers() const { return u32(imageBarriers_.size() + bufferBarriers_.size()); }
    const std::vector<VkImageMemoryBarrier2>& pendingImageBarriers() const { return imageBarriers_; }  // for the check
    u64 totalBarriers() const { return emitted_; }  // every barrier flush() has emitted, for the report

private:
    struct Cell {
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkPipelineStageFlags2 writeStages = 0;  // the last write
        VkAccessFlags2 writeAccess = 0;
        VkPipelineStageFlags2 readStages = 0;  // the reads since it
        VkPipelineStageFlags2 visibleStages = 0;  // what a barrier since the write already made it visible to
        VkAccessFlags2 visibleAccess = 0;
    };
    struct ImageState {
        VkImageAspectFlags aspect = 0;
        u32 mipLevels = 1, arrayLayers = 1;
        std::vector<Cell> cells;  // [mip * arrayLayers + layer]
    };

    std::unordered_map<VkImage, ImageState> images_;
    std::unordered_map<VkBuffer, Cell> buffers_;
    std::vector<VkImageMemoryBarrier2> imageBarriers_;
    std::vector<VkBufferMemoryBarrier2> bufferBarriers_;
    u64 emitted_ = 0;
};

}  // namespace Host::Render::Vulkan
