#pragma once

#include <string>

#include "Gear/Types.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/Descriptor/PipelineLayouts.h"
#include "Render/Vulkan/Descriptor/SamplerCache.h"
#include "Render/Vulkan/Frame/Frames.h"
#include "Render/Vulkan/Memory/Allocator.h"
#include "Render/Vulkan/Pipeline/PipelineBuilder.h"
#include "Render/Vulkan/Pipeline/PipelineCache.h"
#include "Render/Vulkan/Shader/ShaderLibrary.h"
#include "Render/Vulkan/Sync/StateTracker.h"

// FullScreenPass: one of the game's full-screen passes drawn through the backend's own pieces, the spike's stand-in for a
// renderer pass. The vertex stage is core/utils.hlsl's vs_Copy (the full-screen triangle) and the pixel stage a library's
// entry point, both loaded finished by the ShaderLibrary (the build's `.spv` and `.finish`); the descriptor set layouts and
// the pipeline layout come from the SPIR-V's reflection (PipelineLayouts), the pipeline from the PipelineBuilder with the
// persisted PipelineCache, the shader's constants from the frame's ConstantRing (a dynamic offset), the sets from the frame's
// DescriptorAllocator, and every barrier from the StateTracker. A baked sampler (`//zd:sampler`) is an immutable sampler in the
// layout; a sampler the shader does not bake is the host's, written with the set.

namespace Host::Render::Vulkan::Spike {

// What a pass needs of the backend: one per run
struct Services {
    Context& context;
    Allocator& allocator;
    Frames& frames;
    StateTracker& tracker;
    ShaderLibrary& shaders;
    SamplerCache& samplers;
    PipelineLayouts& layouts;
    PipelineCache& cache;
};

struct FullScreenPassDescription {
    std::string vertexLibrary = "core/utils";
    std::string vertexEntry = "vs_Copy";
    std::string library;  // "zd/core/gamma"
    std::string entry;  // "ps_DisplayGamma"
    VkFormat targetFormat = VK_FORMAT_B8G8R8A8_UNORM;
    bool fetchesTarget = false;  // the pass reads its own target as input attachment 0 (framebuffer fetch)
    u32 uniformBytes = 0;  // what the caller gives of the constant block (the descriptor's range is the shader's own)
    SamplerDescription hostSampler;  // for a sampler the shader does not bake
};

class FullScreenPass {
public:
    bool create(Services& services, const FullScreenPassDescription& description, std::string& error);
    void destroy(Services& services);

    // Records the pass into the frame's command buffer. `source` is sampled at set 1 binding 0; the target is a colour
    // attachment (cleared, or loaded and read through dynamic rendering's local read for a pass that fetches it).
    bool record(Services& services, Frame& frame, VkImage targetImage, VkImageView target, VkExtent2D extent,
                const Image& source, const void* uniforms, std::string& error);

    const PipelineLayout* layout() const { return layout_; }
    const ShaderEntry* fragment() const { return fragment_; }

private:
    const ShaderEntry* vertex_ = nullptr;
    const ShaderEntry* fragment_ = nullptr;
    const PipelineLayout* layout_ = nullptr;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    FullScreenPassDescription description_;
};

}  // namespace Host::Render::Vulkan::Spike
