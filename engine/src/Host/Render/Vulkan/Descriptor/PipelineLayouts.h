#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Render/Vulkan/Descriptor/SamplerCache.h"
#include "Render/Vulkan/Shader/ShaderLibrary.h"

// PipelineLayouts: the descriptor set layouts and pipeline layouts, built from the shaders' own SPIR-V instead of by hand
// (docs/after-finishing/vulkan-backend.md, 3.3 and 3.4).
//
// The HLSL binding macros give four sets (buffers, textures, samplers, input attachments) and the registers are the
// bindings, so the layout of a pipeline is the reflection of its stages merged: the bindings of the vertex and the fragment
// stage of one pipeline are one set layout where they meet (a constant buffer both read is one binding with both stage
// flags). The policy the backend adds:
//
//   - A uniform buffer is UNIFORM_BUFFER_DYNAMIC: the constants live in a per-frame ring and each block is bound with a
//     dynamic offset (Memory/ConstantRing.h).
//   - A baked sampler (`//zd:sampler`, recorded by the build in the entry's .finish file) is an immutable sampler in the
//     layout, made from the same words as Metal's constexpr sampler; the pass writes nothing for it.
//   - One VkDescriptorSetLayout per distinct signature and one VkPipelineLayout per distinct set of four, cached, so two
//     pipelines of the same shape share them and two sets of the same shape are compatible.
//   - Sets are numbered as the shaders number them; a set no stage uses is an empty layout, and a pass binds only the sets
//     in `usedMask`.

namespace Host::Render::Vulkan {

// One binding of a merged layout
struct LayoutBinding {
    u32 binding = 0;
    DescriptorKind kind = DescriptorKind::UniformBuffer;
    VkDescriptorType type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    u32 count = 1;
    VkShaderStageFlags stages = 0;
    u32 blockSize = 0;  // a buffer's declared size (the range of its descriptor)
    bool readOnly = false;
    bool bakedSampler = false;  // immutable: nothing to write
    u32 inputAttachmentIndex = 0;
};

struct SetLayout {
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    std::vector<LayoutBinding> bindings;  // by binding number
    bool used() const { return !bindings.empty(); }
    const LayoutBinding* find(u32 binding) const;
};

struct PipelineLayout {
    VkPipelineLayout layout = VK_NULL_HANDLE;
    SetLayout sets[kDescriptorSetCount];
    u32 setCount = 0;  // one past the highest set any stage uses
    u32 usedMask = 0;  // bit n: set n has bindings
    VkShaderStageFlags stages = 0;

    // The first binding of a kind in a set, or null (the one sampled image of a full-screen pass, say)
    const LayoutBinding* first(u32 set, DescriptorKind kind) const;
};

class PipelineLayouts {
public:
    void create(Context& context, SamplerCache& samplers);
    void destroy();

    // The layout of a pipeline made of these stages (a vertex and a fragment entry, or a compute entry), cached; null with
    // `error` set when two stages declare one binding as different things
    const PipelineLayout* get(const std::vector<const ShaderEntry*>& stages, std::string& error);

    size_t setLayoutCount() const { return setLayouts_.size(); }
    size_t pipelineLayoutCount() const { return pipelineLayouts_.size(); }

private:
    VkDescriptorSetLayout makeSetLayout(const std::vector<LayoutBinding>& bindings,
                                        const std::vector<BakedSampler>& baked);

    Context* context_ = nullptr;
    SamplerCache* samplers_ = nullptr;
    std::map<std::string, VkDescriptorSetLayout> setLayouts_;  // by signature
    std::map<std::string, std::unique_ptr<PipelineLayout>> pipelineLayouts_;  // by the four signatures
};

}  // namespace Host::Render::Vulkan
