// The sampler states of the backend (SamplerCache.h).
#include "Render/Vulkan/Descriptor/SamplerCache.h"

namespace Host::Render::Vulkan {

SamplerDescription samplerFromBaked(const BakedSampler& baked) {
    SamplerDescription description;
    description.minFilter = description.magFilter =
        baked.filter == SamplerFilter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    description.mipmapMode =
        baked.mip == SamplerMip::Linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    description.maxLod = baked.mip == SamplerMip::None ? 0.0f : VK_LOD_CLAMP_NONE;
    VkSamplerAddressMode address = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    switch (baked.address) {
        case SamplerAddress::ClampToEdge:
            address = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            break;
        case SamplerAddress::ClampToZero:
            address = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;  // with the border below: zero
            break;
        case SamplerAddress::Repeat:
            address = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            break;
        case SamplerAddress::MirroredRepeat:
            address = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
            break;
    }
    description.addressU = description.addressV = description.addressW = address;
    description.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    return description;
}

void SamplerCache::create(Context& context) { context_ = &context; }

void SamplerCache::destroy() {
    if (context_) {
        for (const auto& [description, sampler] : samplers_)
            context_->functions.vkDestroySampler(context_->device, sampler, nullptr);
    }
    samplers_.clear();
    context_ = nullptr;
}

VkSampler SamplerCache::get(const SamplerDescription& description) {
    for (const auto& [known, sampler] : samplers_) {
        if (known == description) return sampler;
    }
    VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    info.magFilter = description.magFilter;
    info.minFilter = description.minFilter;
    info.mipmapMode = description.mipmapMode;
    info.addressModeU = description.addressU;
    info.addressModeV = description.addressV;
    info.addressModeW = description.addressW;
    info.minLod = description.minLod;
    info.maxLod = description.maxLod;
    info.anisotropyEnable = description.maxAnisotropy > 1.0f && context_->report.samplerAnisotropy;
    info.maxAnisotropy = info.anisotropyEnable ? description.maxAnisotropy : 1.0f;
    info.compareEnable = description.compare;
    info.compareOp = description.compareOp;
    info.borderColor = description.borderColor;
    VkSampler sampler = VK_NULL_HANDLE;
    if (context_->functions.vkCreateSampler(context_->device, &info, nullptr, &sampler) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    samplers_.push_back({description, sampler});
    return sampler;
}

}  // namespace Host::Render::Vulkan
