// The descriptor set and pipeline layouts, from the shaders' reflection (PipelineLayouts.h).
#include "Render/Vulkan/Descriptor/PipelineLayouts.h"

#include <algorithm>

namespace Host::Render::Vulkan {

namespace {

VkDescriptorType descriptorType(DescriptorKind kind) {
    switch (kind) {
        case DescriptorKind::UniformBuffer:
            return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;  // the constants' ring (Memory/ConstantRing.h)
        case DescriptorKind::StorageBuffer:
            return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        case DescriptorKind::SampledImage:
            return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        case DescriptorKind::StorageImage:
            return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        case DescriptorKind::Sampler:
            return VK_DESCRIPTOR_TYPE_SAMPLER;
        case DescriptorKind::CombinedImageSampler:
            return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        case DescriptorKind::InputAttachment:
            return VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
    }
    return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
}

// The signature of one set: what two layouts must have in common to be the same layout
std::string signatureOf(const std::vector<LayoutBinding>& bindings, const std::vector<BakedSampler>& baked) {
    std::string key;
    for (size_t i = 0; i < bindings.size(); i++) {
        const LayoutBinding& binding = bindings[i];
        key += std::to_string(binding.binding) + ":" + std::to_string(int(binding.type)) + ":" +
               std::to_string(binding.blockSize) + ":" + std::to_string(binding.count) + ":" +
               std::to_string(binding.stages);
        if (binding.readOnly) key += ":ro";
        if (binding.bakedSampler) key += ":" + baked[i].toText();
        key += ";";
    }
    return key;
}

}  // namespace

const LayoutBinding* SetLayout::find(u32 binding) const {
    for (const LayoutBinding& candidate : bindings) {
        if (candidate.binding == binding) return &candidate;
    }
    return nullptr;
}

const LayoutBinding* PipelineLayout::first(u32 set, DescriptorKind kind) const {
    for (const LayoutBinding& binding : sets[set].bindings) {
        if (binding.kind == kind) return &binding;
    }
    return nullptr;
}

void PipelineLayouts::create(Context& context, SamplerCache& samplers) {
    context_ = &context;
    samplers_ = &samplers;
}

void PipelineLayouts::destroy() {
    if (context_) {
        for (auto& [key, layout] : pipelineLayouts_)
            context_->functions.vkDestroyPipelineLayout(context_->device, layout->layout, nullptr);
        for (auto& [key, layout] : setLayouts_)
            context_->functions.vkDestroyDescriptorSetLayout(context_->device, layout, nullptr);
    }
    pipelineLayouts_.clear();
    setLayouts_.clear();
    context_ = nullptr;
    samplers_ = nullptr;
}

VkDescriptorSetLayout PipelineLayouts::makeSetLayout(const std::vector<LayoutBinding>& bindings,
                                                     const std::vector<BakedSampler>& baked) {
    const std::string key = signatureOf(bindings, baked);
    if (const auto found = setLayouts_.find(key); found != setLayouts_.end()) return found->second;
    std::vector<VkDescriptorSetLayoutBinding> vkBindings(bindings.size());
    std::vector<VkSampler> immutable(bindings.size(),
                                     VK_NULL_HANDLE);  // one per binding (a baked sampler is never an array)
    for (size_t i = 0; i < bindings.size(); i++) {
        vkBindings[i].binding = bindings[i].binding;
        vkBindings[i].descriptorType = bindings[i].type;
        vkBindings[i].descriptorCount = bindings[i].count;
        vkBindings[i].stageFlags = bindings[i].stages;
        if (bindings[i].bakedSampler) {
            immutable[i] = samplers_->get(samplerFromBaked(baked[i]));
            vkBindings[i].pImmutableSamplers = &immutable[i];
        }
    }
    VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    info.bindingCount = u32(vkBindings.size());
    info.pBindings = vkBindings.data();
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    if (context_->functions.vkCreateDescriptorSetLayout(context_->device, &info, nullptr, &layout) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    setLayouts_[key] = layout;
    return layout;
}

const PipelineLayout* PipelineLayouts::get(const std::vector<const ShaderEntry*>& stages, std::string& error) {
    // The reflection of every stage, merged by (set, binding)
    std::map<std::pair<u32, u32>, LayoutBinding> merged;
    std::map<std::pair<u32, u32>, BakedSampler> bakedOf;
    VkShaderStageFlags allStages = 0;
    for (const ShaderEntry* stage : stages) {
        allStages |= stage->stage;
        for (const ReflectedBinding& reflected : stage->reflection.bindings) {
            LayoutBinding binding;
            binding.binding = reflected.binding;
            binding.kind = reflected.kind;
            binding.type = descriptorType(reflected.kind);
            binding.count = reflected.count;
            binding.stages = stage->stage;
            binding.blockSize = reflected.blockSize;
            binding.readOnly = reflected.readOnly;
            binding.inputAttachmentIndex = reflected.inputAttachmentIndex;
            const std::pair<u32, u32> at{reflected.set, reflected.binding};
            const BakedSampler* baked = reflected.kind == DescriptorKind::Sampler && reflected.set == kSamplerSet
                                            ? stage->bakedSampler(reflected.binding)
                                            : nullptr;
            const auto known = merged.find(at);
            if (known == merged.end()) {
                binding.bakedSampler = baked != nullptr;
                if (baked) bakedOf[at] = *baked;
                merged[at] = binding;
                continue;
            }
            LayoutBinding& into = known->second;
            if (into.kind != binding.kind || into.count != binding.count) {
                error = stage->library + "/" + stage->name + " declares set " + std::to_string(reflected.set) +
                        " binding " + std::to_string(reflected.binding) + " as a " + describe(binding.kind) +
                        " where another stage of the pipeline has a " + describe(into.kind);
                return nullptr;
            }
            if (baked && into.bakedSampler && !(bakedOf[at] == *baked)) {
                error = stage->library + "/" + stage->name + " bakes a different sampler at s" +
                        std::to_string(reflected.binding) + " than another stage of the pipeline";
                return nullptr;
            }
            if (baked && !into.bakedSampler) {
                into.bakedSampler = true;
                bakedOf[at] = *baked;
            }
            into.stages |= stage->stage;
            into.readOnly &= binding.readOnly;
            into.blockSize = std::max(into.blockSize, binding.blockSize);
        }
    }
    auto layout = std::make_unique<PipelineLayout>();
    layout->stages = allStages;
    std::string pipelineKey;
    for (u32 set = 0; set < kDescriptorSetCount; set++) {
        std::vector<BakedSampler> baked;
        for (const auto& [at, binding] : merged) {
            if (at.first != set) continue;
            layout->sets[set].bindings.push_back(binding);
            baked.push_back(binding.bakedSampler ? bakedOf[at] : BakedSampler());
        }
        if (layout->sets[set].used()) {
            layout->usedMask |= 1u << set;
            layout->setCount = set + 1;
        }
        if (layout->sets[set].used() || set < layout->setCount) {
            layout->sets[set].layout = makeSetLayout(layout->sets[set].bindings, baked);
            if (!layout->sets[set].layout) {
                error = "vkCreateDescriptorSetLayout failed";
                return nullptr;
            }
        }
        pipelineKey += signatureOf(layout->sets[set].bindings, baked) + "|";
    }
    // A set below the highest used one that no stage uses is an empty layout
    std::vector<VkDescriptorSetLayout> vkLayouts(layout->setCount);
    for (u32 set = 0; set < layout->setCount; set++) {
        if (!layout->sets[set].layout) layout->sets[set].layout = makeSetLayout({}, {});
        vkLayouts[set] = layout->sets[set].layout;
    }
    if (const auto known = pipelineLayouts_.find(pipelineKey); known != pipelineLayouts_.end())
        return known->second.get();
    VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    info.setLayoutCount = layout->setCount;
    info.pSetLayouts = vkLayouts.data();
    if (context_->functions.vkCreatePipelineLayout(context_->device, &info, nullptr, &layout->layout) != VK_SUCCESS) {
        error = "vkCreatePipelineLayout failed";
        return nullptr;
    }
    return (pipelineLayouts_[pipelineKey] = std::move(layout)).get();
}

}  // namespace Host::Render::Vulkan
