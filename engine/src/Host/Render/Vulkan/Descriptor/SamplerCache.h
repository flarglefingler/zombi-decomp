#pragma once

#include <vector>

#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/Shader/BakedSampler.h"

// SamplerCache: one VkSampler for every distinct sampler state. The baked samplers of the shaders (`//zd:sampler`: 9 lines in
// 4 files) become immutable samplers in the descriptor set layouts, and the host's own (the shadow compare, the point and
// clamp ones, the material samplers by filter and address) are a small global set bound once per pass; MoltenVK allows
// only 16 samplers a stage, so nothing makes a sampler per draw. vulkan-backend.md 3.3.

namespace Host::Render::Vulkan {

struct SamplerDescription {
    VkFilter minFilter = VK_FILTER_NEAREST;
    VkFilter magFilter = VK_FILTER_NEAREST;
    VkSamplerMipmapMode mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    VkSamplerAddressMode addressU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkSamplerAddressMode addressV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkSamplerAddressMode addressW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    f32 minLod = 0.0f;
    f32 maxLod = 0.0f;  // 0: the base level only (mip=none); VK_LOD_CLAMP_NONE: the whole chain
    f32 maxAnisotropy = 1.0f;  // above 1 switches anisotropic filtering on (25,053 of the game's textures ask for it)
    bool compare = false;  // a shadow sampler: the texel is compared with the reference
    VkCompareOp compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkBorderColor borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;

    bool operator==(const SamplerDescription& other) const = default;
};

// The sampler a `//zd:sampler` line asks for, as Metal's constexpr sampler of the same words is:
// mip=none samples the base level only, a clamp_to_zero address is a border of transparent black
SamplerDescription samplerFromBaked(const BakedSampler& baked);

class SamplerCache {
public:
    void create(Context& context);
    void destroy();

    // The sampler of this state, made on first use; null when the driver refuses it
    VkSampler get(const SamplerDescription& description);

    size_t count() const { return samplers_.size(); }

private:
    Context* context_ = nullptr;
    std::vector<std::pair<SamplerDescription, VkSampler>> samplers_;
};

}  // namespace Host::Render::Vulkan
