// Descriptor sets from pools, and their writes (DescriptorAllocator.h).
#include "Render/Vulkan/Descriptor/DescriptorAllocator.h"

#include <cstdio>

namespace Host::Render::Vulkan {

void DescriptorAllocator::create(Context& context, u32 setsPerPool) {
    context_ = &context;
    setsPerPool_ = setsPerPool;
    pools_.clear();
    current_ = 0;
    allocated_ = 0;
}

void DescriptorAllocator::destroy() {
    sets_.clear();
    if (context_) {
        for (VkDescriptorPool pool : pools_)
            context_->functions.vkDestroyDescriptorPool(context_->device, pool, nullptr);
    }
    pools_.clear();
    context_ = nullptr;
}

VkDescriptorPool DescriptorAllocator::openPool() {
    // The mix of a pass: constants and textures most, a few samplers, storage buffers and input attachments; each type
    // gets a few descriptors per set so a set of the widest layout (the lighting pass: 12 textures, 4 buffers) fits
    const u32 sets = setsPerPool_;
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, sets * 4},
                                          {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, sets},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, sets * 2},
                                          {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, sets * 12},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sets},
                                          {VK_DESCRIPTOR_TYPE_SAMPLER, sets * 4},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sets},
                                          {VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, sets}};
    VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    info.maxSets = sets;
    info.poolSizeCount = u32(sizeof sizes / sizeof sizes[0]);
    info.pPoolSizes = sizes;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    if (context_->functions.vkCreateDescriptorPool(context_->device, &info, nullptr, &pool) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    pools_.push_back(pool);
    return pool;
}

VkDescriptorSet DescriptorAllocator::allocate(VkDescriptorSetLayout layout) {
    VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    info.descriptorSetCount = 1;
    info.pSetLayouts = &layout;
    // The pool in use, then the next; a new pool when all are full
    for (int attempt = 0; attempt < 2; attempt++) {
        if (current_ >= pools_.size() && !openPool()) break;
        info.descriptorPool = pools_[current_];
        VkDescriptorSet set = VK_NULL_HANDLE;
        const VkResult result = context_->functions.vkAllocateDescriptorSets(context_->device, &info, &set);
        if (result == VK_SUCCESS) {
            allocated_++;
            return set;
        }
        if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL) break;
        current_++;
    }
    std::fprintf(stderr, "vulkan: a descriptor set could not be allocated\n");
    return VK_NULL_HANDLE;
}

void DescriptorAllocator::reset() {
    sets_.clear();
    for (VkDescriptorPool pool : pools_) context_->functions.vkResetDescriptorPool(context_->device, pool, 0);
    current_ = 0;
    allocated_ = 0;
}

DescriptorWriter& DescriptorWriter::uniformBufferDynamic(u32 binding, VkBuffer buffer, VkDeviceSize range,
                                                         VkDeviceSize offset) {
    buffers_.push_back({buffer, offset, range});
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set_;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    write.pBufferInfo = &buffers_.back();
    writes_.push_back(write);
    return *this;
}

DescriptorWriter& DescriptorWriter::storageBuffer(u32 binding, VkBuffer buffer, VkDeviceSize offset,
                                                  VkDeviceSize range) {
    buffers_.push_back({buffer, offset, range});
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set_;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &buffers_.back();
    writes_.push_back(write);
    return *this;
}

DescriptorWriter& DescriptorWriter::sampledImage(u32 binding, VkImageView view, VkImageLayout layout,
                                                 u32 arrayElement) {
    images_.push_back({VK_NULL_HANDLE, view, layout});
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set_;
    write.dstBinding = binding;
    write.dstArrayElement = arrayElement;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    write.pImageInfo = &images_.back();
    writes_.push_back(write);
    return *this;
}

DescriptorWriter& DescriptorWriter::storageImage(u32 binding, VkImageView view) {
    images_.push_back({VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_GENERAL});
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set_;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    write.pImageInfo = &images_.back();
    writes_.push_back(write);
    return *this;
}

DescriptorWriter& DescriptorWriter::sampler(u32 binding, VkSampler sampler) {
    images_.push_back({sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED});
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set_;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    write.pImageInfo = &images_.back();
    writes_.push_back(write);
    return *this;
}

DescriptorWriter& DescriptorWriter::inputAttachment(u32 binding, VkImageView view, VkImageLayout layout) {
    images_.push_back({VK_NULL_HANDLE, view, layout});
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set_;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
    write.pImageInfo = &images_.back();
    writes_.push_back(write);
    return *this;
}

VkDescriptorSet DescriptorWriter::resolve(DescriptorAllocator& pool, VkDescriptorSetLayout layout) {
    // Layout fixes the type, binding order, array lengths and immutable samplers.
    key_.clear();
    key_.push_back(u64(layout));
    for (const auto& b : buffers_) {
        key_.push_back(u64(b.buffer));
        key_.push_back(b.offset);
        key_.push_back(b.range);
    }
    for (const auto& image : images_) {
        key_.push_back(u64(image.sampler));
        key_.push_back(u64(image.imageView));
        key_.push_back(image.imageLayout);
    }
    auto& set = pool.sets_[key_];
    if (!set) {
        set = pool.allocate(layout);
        if (set) {
            for (auto& write : writes_) write.dstSet = set;
            update(*pool.context_);
        }
    }
    writes_.clear();
    buffers_.clear();
    images_.clear();
    return set;
}

void DescriptorWriter::update(Context& context) {
    if (writes_.empty()) return;
    context.functions.vkUpdateDescriptorSets(context.device, u32(writes_.size()), writes_.data(), 0, nullptr);
    writes_.clear();
}

}  // namespace Host::Render::Vulkan
