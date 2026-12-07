// The barrier inference of images and buffers (StateTracker.h).
#include "Render/Vulkan/Sync/StateTracker.h"

#include <algorithm>

namespace Host::Render::Vulkan {

namespace {

constexpr VkAccessFlags2 kWriteAccesses = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                                          VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                          VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_WRITE_BIT |
                                          VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;

// What a use is to the GPU: the layout the image is in, the stages that touch it and how
struct UseInfo {
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkPipelineStageFlags2 stages = 0;
    VkAccessFlags2 access = 0;
};

UseInfo describeUse(ImageUse use, VkPipelineStageFlags2 shaderStages) {
    switch (use) {
        case ImageUse::ColorAttachment:
            return {VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
        case ImageUse::ColorAttachmentLocalRead:
            return {VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                        VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT};
        case ImageUse::DepthStencilAttachment:
            return {VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
        case ImageUse::DepthStencilReadOnly:
            return {VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
        case ImageUse::Sampled:
            return {VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, shaderStages, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
        case ImageUse::StorageRead:
            return {VK_IMAGE_LAYOUT_GENERAL, shaderStages, VK_ACCESS_2_SHADER_STORAGE_READ_BIT};
        case ImageUse::StorageWrite:
            return {VK_IMAGE_LAYOUT_GENERAL, shaderStages, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
        case ImageUse::StorageReadWrite:
            return {VK_IMAGE_LAYOUT_GENERAL, shaderStages,
                    VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
        case ImageUse::TransferSource:
            return {VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                    VK_ACCESS_2_TRANSFER_READ_BIT};
        case ImageUse::TransferDestination:
            return {VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT};
        case ImageUse::Present:
            // Nothing in the queue touches it after this: the presentation engine waits on the submit's semaphore
            return {VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
    }
    return {};
}

UseInfo describeBufferUse(BufferUse use, VkPipelineStageFlags2 shaderStages) {
    switch (use) {
        case BufferUse::TransferSource:
            return {VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT};
        case BufferUse::TransferDestination:
            return {VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT};
        case BufferUse::VertexRead:
            return {VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT,
                    VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT};
        case BufferUse::IndexRead:
            return {VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT, VK_ACCESS_2_INDEX_READ_BIT};
        case BufferUse::UniformRead:
            return {VK_IMAGE_LAYOUT_UNDEFINED, shaderStages, VK_ACCESS_2_UNIFORM_READ_BIT};
        case BufferUse::StorageRead:
            return {VK_IMAGE_LAYOUT_UNDEFINED, shaderStages, VK_ACCESS_2_SHADER_STORAGE_READ_BIT};
        case BufferUse::StorageWrite:
            return {VK_IMAGE_LAYOUT_UNDEFINED, shaderStages, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
        case BufferUse::StorageReadWrite:
            return {VK_IMAGE_LAYOUT_UNDEFINED, shaderStages,
                    VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
        case BufferUse::IndirectRead:
            return {VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                    VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT};
    }
    return {};
}

// The dependency one use needs from the state a cell is in
struct Dependency {
    VkPipelineStageFlags2 sourceStages = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 sourceAccess = VK_ACCESS_2_NONE;
    VkPipelineStageFlags2 destinationStages = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 destinationAccess = VK_ACCESS_2_NONE;
    VkImageLayout oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageLayout newLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    bool operator==(const Dependency& other) const {
        return sourceStages == other.sourceStages && sourceAccess == other.sourceAccess &&
               destinationStages == other.destinationStages && destinationAccess == other.destinationAccess &&
               oldLayout == other.oldLayout && newLayout == other.newLayout;
    }
};

}  // namespace

// What a cell becomes under a use, and the barrier that gets it there (false: none)
template <class Cell>
static bool step(Cell& cell, const UseInfo& use, Dependency& dependency, bool tracksLayout) {
    const bool writes = (use.access & kWriteAccesses) != 0;
    const bool layoutChange = tracksLayout && cell.layout != use.layout;
    const bool pendingWrite = cell.writeAccess != 0;
    const bool visibleToUse = (use.stages & ~cell.visibleStages) == 0 && (use.access & ~cell.visibleAccess) == 0;
    // A write the use must wait for (a read of it that no barrier has covered yet, or a second write), reads the use
    // must wait for (a write after them), or a layout to change
    const bool needBarrier =
        layoutChange || (pendingWrite && (writes || !visibleToUse)) || (writes && cell.readStages != 0);
    if (!needBarrier) {
        if (writes) {
            cell.writeStages = use.stages;
            cell.writeAccess = use.access & kWriteAccesses;
            cell.visibleStages = cell.visibleAccess = 0;
        } else {
            cell.readStages |= use.stages;
        }
        return false;
    }
    dependency.oldLayout = cell.layout;
    dependency.newLayout = use.layout;
    dependency.sourceStages = cell.writeStages | ((layoutChange || writes) ? cell.readStages : 0);
    dependency.sourceAccess = cell.writeAccess;
    if (!dependency.sourceStages) dependency.sourceStages = VK_PIPELINE_STAGE_2_NONE;
    dependency.destinationStages = use.stages;
    dependency.destinationAccess = use.access;
    if (tracksLayout) cell.layout = use.layout;
    if (writes) {
        cell.writeStages = use.stages;
        cell.writeAccess = use.access & kWriteAccesses;
        cell.readStages = 0;
        cell.visibleStages = cell.visibleAccess = 0;
    } else {
        cell.readStages |= use.stages;
        if (pendingWrite) {
            cell.visibleStages |= use.stages;
            cell.visibleAccess |= use.access;
        }
    }
    return true;
}

void StateTracker::addImage(VkImage image, VkImageAspectFlags aspect, u32 mipLevels, u32 arrayLayers,
                            VkImageLayout layout) {
    ImageState& state = images_[image];
    state.aspect = aspect;
    state.mipLevels = mipLevels;
    state.arrayLayers = arrayLayers;
    state.cells.assign(size_t(mipLevels) * arrayLayers, Cell());
    for (Cell& cell : state.cells) cell.layout = layout;
}

void StateTracker::removeImage(VkImage image) { images_.erase(image); }

void StateTracker::addBuffer(VkBuffer buffer) { buffers_[buffer] = Cell(); }

void StateTracker::removeBuffer(VkBuffer buffer) { buffers_.erase(buffer); }

void StateTracker::invalidateImage(VkImage image, VkPipelineStageFlags2 waitStage) {
    const auto found = images_.find(image);
    if (found == images_.end()) return;
    for (Cell& cell : found->second.cells) {
        cell = Cell();
        // The semaphore the submit waits on orders the first use after this stage: that stage is the "write" it follows
        cell.writeStages = waitStage;
    }
}

void StateTracker::use(VkImage image, ImageUse use, VkPipelineStageFlags2 shaderStages, const SubresourceRange& range) {
    const auto found = images_.find(image);
    if (found == images_.end()) return;
    ImageState& state = found->second;
    const UseInfo info = describeUse(use, shaderStages);
    const u32 firstMip = std::min(range.baseMip, state.mipLevels);
    const u32 lastMip = range.mipCount == VK_REMAINING_MIP_LEVELS
                            ? state.mipLevels
                            : std::min(firstMip + range.mipCount, state.mipLevels);
    const u32 firstLayer = std::min(range.baseLayer, state.arrayLayers);
    const u32 lastLayer = range.layerCount == VK_REMAINING_ARRAY_LAYERS
                              ? state.arrayLayers
                              : std::min(firstLayer + range.layerCount, state.arrayLayers);
    // The barriers of this use, merged: layers that need the same dependency are one range, and so are mip levels whose
    // layer ranges and dependencies are the same
    const size_t firstOfThisUse = imageBarriers_.size();
    for (u32 mip = firstMip; mip < lastMip; mip++) {
        for (u32 layer = firstLayer; layer < lastLayer; layer++) {
            Cell& cell = state.cells[size_t(mip) * state.arrayLayers + layer];
            Dependency dependency;
            if (!step(cell, info, dependency, true)) continue;
            VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            barrier.srcStageMask = dependency.sourceStages;
            barrier.srcAccessMask = dependency.sourceAccess;
            barrier.dstStageMask = dependency.destinationStages;
            barrier.dstAccessMask = dependency.destinationAccess;
            barrier.oldLayout = dependency.oldLayout;
            barrier.newLayout = dependency.newLayout;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = image;
            barrier.subresourceRange = {state.aspect, mip, 1, layer, 1};
            // Merge into the barrier of this use that is the same but for one more layer of this mip level
            bool merged = false;
            for (size_t i = firstOfThisUse; i < imageBarriers_.size() && !merged; i++) {
                VkImageMemoryBarrier2& other = imageBarriers_[i];
                const bool same =
                    other.srcStageMask == barrier.srcStageMask && other.srcAccessMask == barrier.srcAccessMask &&
                    other.dstStageMask == barrier.dstStageMask && other.dstAccessMask == barrier.dstAccessMask &&
                    other.oldLayout == barrier.oldLayout && other.newLayout == barrier.newLayout;
                const VkImageSubresourceRange& r = other.subresourceRange;
                if (same && r.baseMipLevel == mip && r.levelCount == 1 && r.baseArrayLayer + r.layerCount == layer) {
                    other.subresourceRange.layerCount++;
                    merged = true;
                }
            }
            if (!merged) imageBarriers_.push_back(barrier);
        }
    }
    // Second pass: rows of different mip levels with the same layers and the same dependency are one range
    for (size_t i = firstOfThisUse; i < imageBarriers_.size(); i++) {
        for (size_t j = i + 1; j < imageBarriers_.size();) {
            VkImageMemoryBarrier2 &a = imageBarriers_[i], &b = imageBarriers_[j];
            const bool same = a.srcStageMask == b.srcStageMask && a.srcAccessMask == b.srcAccessMask &&
                              a.dstStageMask == b.dstStageMask && a.dstAccessMask == b.dstAccessMask &&
                              a.oldLayout == b.oldLayout && a.newLayout == b.newLayout;
            if (same && a.subresourceRange.baseArrayLayer == b.subresourceRange.baseArrayLayer &&
                a.subresourceRange.layerCount == b.subresourceRange.layerCount &&
                a.subresourceRange.baseMipLevel + a.subresourceRange.levelCount == b.subresourceRange.baseMipLevel) {
                a.subresourceRange.levelCount += b.subresourceRange.levelCount;
                imageBarriers_.erase(imageBarriers_.begin() + long(j));
            } else {
                j++;
            }
        }
    }
}

void StateTracker::useBuffer(VkBuffer buffer, BufferUse use, VkPipelineStageFlags2 shaderStages) {
    const auto found = buffers_.find(buffer);
    if (found == buffers_.end()) return;
    Dependency dependency;
    if (!step(found->second, describeBufferUse(use, shaderStages), dependency, false)) return;
    VkBufferMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
    barrier.srcStageMask = dependency.sourceStages;
    barrier.srcAccessMask = dependency.sourceAccess;
    barrier.dstStageMask = dependency.destinationStages;
    barrier.dstAccessMask = dependency.destinationAccess;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.buffer = buffer;
    barrier.offset = 0;
    barrier.size = VK_WHOLE_SIZE;
    bufferBarriers_.push_back(barrier);
}

u32 StateTracker::flush(const FunctionTable& calls, VkCommandBuffer commands) {
    const u32 count = pendingBarriers();
    if (!count) return 0;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = u32(imageBarriers_.size());
    dependency.pImageMemoryBarriers = imageBarriers_.data();
    dependency.bufferMemoryBarrierCount = u32(bufferBarriers_.size());
    dependency.pBufferMemoryBarriers = bufferBarriers_.data();
    calls.vkCmdPipelineBarrier2(commands, &dependency);
    imageBarriers_.clear();
    bufferBarriers_.clear();
    emitted_ += count;
    return count;
}

void StateTracker::recordLocalReadBarrier(const FunctionTable& calls, VkCommandBuffer commands) {
    VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    memory.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    memory.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    memory.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    memory.dstAccessMask = VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &memory;
    calls.vkCmdPipelineBarrier2(commands, &dependency);
}

VkImageLayout StateTracker::layout(VkImage image, u32 mipLevel, u32 arrayLayer) const {
    const auto found = images_.find(image);
    if (found == images_.end()) return VK_IMAGE_LAYOUT_UNDEFINED;
    const ImageState& state = found->second;
    if (mipLevel >= state.mipLevels || arrayLayer >= state.arrayLayers) return VK_IMAGE_LAYOUT_UNDEFINED;
    return state.cells[size_t(mipLevel) * state.arrayLayers + arrayLayer].layout;
}

}  // namespace Host::Render::Vulkan
