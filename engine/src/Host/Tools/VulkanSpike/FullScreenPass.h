#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "Gear/Types.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/Memory.h"

// FullScreenPass: one of the game's full-screen passes made from the SPIR-V the build keeps, the spike's stand-in for a
// backend pass. The vertex stage is core/utils.hlsl's vs_Copy (the full-screen triangle) and the pixel stage a library's
// entry point; its resources are the three kinds the HLSL binding macros give (shaders/system/system.hlsli): a constant
// buffer in set 0, a texture in set 1 and a sampler in set 2, each at the register number the shader says.
//
// The sampler is the one the shader bakes with a `//zd:sampler` line (docs/engine.md, Shaders): Metal gets it as a constexpr
// sampler in the generated MSL; here it is a Vulkan sampler made from the same line's words (SamplerState below).

namespace Host::Render::Vulkan::Spike {

// The words of a `//zd:sampler` line: filter=linear|nearest mip=none|nearest|linear address=clamp_to_edge|repeat|...
struct SamplerState {
    bool linear = false;
    bool mipLinear = false;
    bool mipNone = true;
    VkSamplerAddressMode address = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
};

struct FullScreenPassDescription {
    std::filesystem::path vertexSpirv;  // build/shaders/hlsl/core/utils/vs_Copy.spv
    std::filesystem::path fragmentSpirv;
    i32 uniformBinding = -1;  // set 0, the register of the constant buffer; -1: none
    u32 uniformBytes = 0;
    i32 samplerBinding = -1;  // set 2, the register of the sampler; -1: none (the pass loads its texels)
    SamplerState sampler;
    bool samplerBaked =
        true;  // a `//zd:sampler` sampler (immutable in the layout), else the host's, written with the set
    // set 3, the register of a subpass input (framebuffer fetch: the target's own value); -1: none. The target is then
    // read through VK_KHR_dynamic_rendering_local_read (vulkan-backend.md 3.1)
    i32 attachmentBinding = -1;
    VkFormat targetFormat = VK_FORMAT_B8G8R8A8_UNORM;
};

// The sets and the constant buffer are made once per frame in flight: a set the GPU is still reading cannot be rewritten
// (vulkan-backend.md 3.3; the validation layer says so)
constexpr u32 kPassSlots = 2;

class FullScreenPass {
public:
    bool create(Context& context, const FullScreenPassDescription& description, std::string& error);
    void destroy(Context& context);

    // Records the pass into the open command buffer: `target` is in COLOR_ATTACHMENT_OPTIMAL (RENDERING_LOCAL_READ for a
    // pass that fetches it, and then its contents are kept), `source` in SHADER_READ_ONLY_OPTIMAL; `slot` is the frame in
    // flight (below kPassSlots). The viewport has a negative height: Metal's clip space has +y up and Vulkan's has +y down,
    // and the SPIR-V is the one the Metal chain compiles (vulkan-backend.md 3.8).
    void record(Context& context, VkCommandBuffer commands, VkImageView target, VkExtent2D extent, VkImageView source,
                const void* uniforms, u32 slot = 0);

private:
    VkShaderModule vertex_ = VK_NULL_HANDLE, fragment_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayouts_[4] = {};
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet sets_[kPassSlots][4] = {};
    VkSampler sampler_ = VK_NULL_HANDLE;
    Buffer uniformBuffers_[kPassSlots];
    FullScreenPassDescription description_;
};

}  // namespace Host::Render::Vulkan::Spike
