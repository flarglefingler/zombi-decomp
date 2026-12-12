#pragma once

#include <deque>
#include <map>
#include <vector>

#include "Render/Vulkan/Context.h"

// DescriptorAllocator: descriptor sets handed out of growing pools, and the writer that fills them.
//
// A frame in flight owns one allocator that is reset when the GPU has finished the frame (a set the GPU is still reading
// cannot be rewritten, which the spike's first version learned from the validation layer: the sets are per frame in flight,
// as the constants' ring is, vulkan-backend.md 3.3). The material sets of V4d, one per GpuMaterial and made once, are a
// second allocator that is never reset.
//
// A pool holds a fixed number of sets and of each descriptor type; when one runs out the allocator opens the next, so a
// frame never fails for the size of its pass list.

namespace Host::Render::Vulkan {

class DescriptorAllocator {
public:
    // setsPerPool: sets in each pool; the pool holds that many of each descriptor type times a factor of the usual mix
    void create(Context& context, u32 setsPerPool = 256);
    void destroy();

    // A set of `layout`; null (and a message on stderr) when the driver cannot give one
    VkDescriptorSet allocate(VkDescriptorSetLayout layout);

    // Makes every set handed out free again (the GPU has finished the frame that used them); the pools are kept
    void reset();

    u32 poolCount() const { return u32(pools_.size()); }
    u32 allocated() const { return allocated_; }  // sets handed out since the last reset

private:
    friend class DescriptorWriter;
    std::map<std::vector<u64>, VkDescriptorSet> sets_;
    VkDescriptorPool openPool();

    Context* context_ = nullptr;
    u32 setsPerPool_ = 256;
    std::vector<VkDescriptorPool> pools_;
    size_t current_ = 0;  // the pool allocate() takes from
    u32 allocated_ = 0;
};

// Collects descriptor writes for one set and applies them in one vkUpdateDescriptorSets. The infos are copied, so a
// writer can be filled from temporaries.
class DescriptorWriter {
public:
    explicit DescriptorWriter(VkDescriptorSet set) : set_(set) {}

    // A uniform buffer at the ring (dynamic offset): the range is what the shader declares of the block
    DescriptorWriter& uniformBufferDynamic(u32 binding, VkBuffer buffer, VkDeviceSize range, VkDeviceSize offset = 0);
    DescriptorWriter& storageBuffer(u32 binding, VkBuffer buffer, VkDeviceSize offset = 0,
                                    VkDeviceSize range = VK_WHOLE_SIZE);
    DescriptorWriter& sampledImage(u32 binding, VkImageView view, VkImageLayout layout, u32 arrayElement = 0);
    DescriptorWriter& storageImage(u32 binding, VkImageView view);
    DescriptorWriter& sampler(u32 binding, VkSampler sampler);  // not for a baked (immutable) one
    DescriptorWriter& inputAttachment(u32 binding, VkImageView view, VkImageLayout layout);

    void update(Context& context);
    // Resolve a complete set in layout order. The frame owns all referenced
    // objects until its allocator resets. Dynamic offsets belong to the bind.
    VkDescriptorSet resolve(DescriptorAllocator& pool, VkDescriptorSetLayout layout);

private:
    std::vector<u64> key_;
    VkDescriptorSet set_;
    std::deque<VkDescriptorBufferInfo> buffers_;  // deques: the writes point into them
    std::deque<VkDescriptorImageInfo> images_;
    std::vector<VkWriteDescriptorSet> writes_;
};

}  // namespace Host::Render::Vulkan
