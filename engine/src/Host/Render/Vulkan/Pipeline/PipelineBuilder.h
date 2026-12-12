#pragma once

#include <string>
#include <vector>

#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/Descriptor/PipelineLayouts.h"
#include "Render/Vulkan/Shader/ShaderLibrary.h"

// PipelineBuilder: graphics and compute pipelines from the finished shaders, their reflected layouts and the pipeline cache.
//
// A graphics pipeline is made for dynamic rendering (no render pass): the attachments' formats are named here, and the state
// that changes per draw is not in the pipeline (Pipeline/DynamicState.h). A pixel stage that reads its own target (the shaft
// composite, the LDR bloom composite) names the colour attachment's input attachment index, which is dynamic rendering local
// read (VkRenderingInputAttachmentIndexInfo). A compute entry whose finishing report asks for a subgroup size (cs_cull_lights:
// 32) gets it as VkPipelineShaderStageRequiredSubgroupSizeCreateInfo, and the pipeline is refused when the device cannot give
// it, which is what the second kernel variant of vulkan-backend.md 3.6 is for.
//
// Specialisation constants (FIRe's six `[[vk::constant_id]]`s) come as map entries and data per stage.

namespace Host::Render::Vulkan {

struct SpecializationData {
    std::vector<VkSpecializationMapEntry> entries;
    std::vector<u8> data;

    // Appends a constant of `bytes` bytes at `constantId`
    void add(u32 constantId, const void* value, u32 bytes);
    bool empty() const { return entries.empty(); }
};

struct BlendState {
    bool enable = false;
    VkBlendFactor sourceColor = VK_BLEND_FACTOR_ONE;
    VkBlendFactor destinationColor = VK_BLEND_FACTOR_ZERO;
    VkBlendOp colorOp = VK_BLEND_OP_ADD;
    VkBlendFactor sourceAlpha = VK_BLEND_FACTOR_ONE;
    VkBlendFactor destinationAlpha = VK_BLEND_FACTOR_ZERO;
    VkBlendOp alphaOp = VK_BLEND_OP_ADD;
    VkColorComponentFlags writeMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
};

constexpr u32 kNoInputAttachment = VK_ATTACHMENT_UNUSED;

struct GraphicsPipelineDescription {
    const ShaderEntry* vertex = nullptr;
    const ShaderEntry* fragment = nullptr;  // null: a depth-only pipeline
    const PipelineLayout* layout = nullptr;
    std::vector<VkVertexInputBindingDescription> vertexBindings;
    std::vector<VkVertexInputAttributeDescription> vertexAttributes;
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    bool wireframe = false;
    std::vector<VkFormat> colorFormats;
    std::vector<BlendState> blends;  // one per colour attachment; fewer: the rest do not blend
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    VkFormat stencilFormat = VK_FORMAT_UNDEFINED;
    // Per colour attachment, the input attachment index it is read as, or kNoInputAttachment (empty: none are read)
    std::vector<u32> inputAttachmentIndices;
    SpecializationData vertexSpecialization;
    SpecializationData fragmentSpecialization;
};

struct ComputePipelineDescription {
    const ShaderEntry* compute = nullptr;
    const PipelineLayout* layout = nullptr;
    SpecializationData specialization;
};

// Null with `error` set when the driver refuses it or the device cannot give what the entry asks for
VkPipeline createGraphicsPipeline(Context& context, VkPipelineCache cache,
                                  const GraphicsPipelineDescription& description, std::string& error);
VkPipeline createComputePipeline(Context& context, VkPipelineCache cache, const ComputePipelineDescription& description,
                                 std::string& error);

}  // namespace Host::Render::Vulkan
