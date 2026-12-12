// Graphics and compute pipelines (PipelineBuilder.h).
#include "Render/Vulkan/Pipeline/PipelineBuilder.h"

#include <cstring>

#include "Render/Vulkan/Pipeline/DynamicState.h"

namespace Host::Render::Vulkan {

void SpecializationData::add(u32 constantId, const void* value, u32 bytes) {
    VkSpecializationMapEntry entry{};
    entry.constantID = constantId;
    entry.offset = u32(data.size());
    entry.size = bytes;
    entries.push_back(entry);
    const u8* source = static_cast<const u8*>(value);
    data.insert(data.end(), source, source + bytes);
}

namespace {

VkSpecializationInfo specializationInfo(const SpecializationData& specialization) {
    VkSpecializationInfo info{};
    info.mapEntryCount = u32(specialization.entries.size());
    info.pMapEntries = specialization.entries.data();
    info.dataSize = specialization.data.size();
    info.pData = specialization.data.data();
    return info;
}

}  // namespace

VkPipeline createGraphicsPipeline(Context& context, VkPipelineCache cache,
                                  const GraphicsPipelineDescription& description, std::string& error) {
    if (!description.vertex || !description.layout) {
        error = "a graphics pipeline needs a vertex stage and a layout";
        return VK_NULL_HANDLE;
    }
    VkSpecializationInfo vertexSpecialization = specializationInfo(description.vertexSpecialization);
    VkSpecializationInfo fragmentSpecialization = specializationInfo(description.fragmentSpecialization);
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    u32 stageCount = 0;
    stages[stageCount].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[stageCount].module = description.vertex->module;
    stages[stageCount].pName = description.vertex->reflection.entryPoint.c_str();
    if (!description.vertexSpecialization.empty()) stages[stageCount].pSpecializationInfo = &vertexSpecialization;
    stageCount++;
    if (description.fragment) {
        stages[stageCount].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[stageCount].module = description.fragment->module;
        stages[stageCount].pName = description.fragment->reflection.entryPoint.c_str();
        if (!description.fragmentSpecialization.empty())
            stages[stageCount].pSpecializationInfo = &fragmentSpecialization;
        stageCount++;
    }

    VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertexInput.vertexBindingDescriptionCount = u32(description.vertexBindings.size());
    vertexInput.pVertexBindingDescriptions = description.vertexBindings.data();
    vertexInput.vertexAttributeDescriptionCount = u32(description.vertexAttributes.size());
    vertexInput.pVertexAttributeDescriptions = description.vertexAttributes.data();
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = description.topology;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = description.wireframe ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    raster.lineWidth = 1.0f;  // the cull mode, front face and depth bias are dynamic
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthStencil{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    std::vector<VkPipelineColorBlendAttachmentState> attachments(description.colorFormats.size());
    for (size_t i = 0; i < attachments.size(); i++) {
        const BlendState blend = i < description.blends.size() ? description.blends[i] : BlendState();
        attachments[i].blendEnable = blend.enable;
        attachments[i].srcColorBlendFactor = blend.sourceColor;
        attachments[i].dstColorBlendFactor = blend.destinationColor;
        attachments[i].colorBlendOp = blend.colorOp;
        attachments[i].srcAlphaBlendFactor = blend.sourceAlpha;
        attachments[i].dstAlphaBlendFactor = blend.destinationAlpha;
        attachments[i].alphaBlendOp = blend.alphaOp;
        attachments[i].colorWriteMask = blend.writeMask;
    }
    VkPipelineColorBlendStateCreateInfo blendState{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blendState.attachmentCount = u32(attachments.size());
    blendState.pAttachments = attachments.data();
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = u32(sizeof kDynamicStates / sizeof kDynamicStates[0]);
    dynamic.pDynamicStates = kDynamicStates;

    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = u32(description.colorFormats.size());
    rendering.pColorAttachmentFormats = description.colorFormats.data();
    rendering.depthAttachmentFormat = description.depthFormat;
    rendering.stencilAttachmentFormat = description.stencilFormat;
    // The input attachment indices of dynamic rendering local read: the colour attachment that the pixel stage also reads
    VkRenderingInputAttachmentIndexInfo inputIndices{VK_STRUCTURE_TYPE_RENDERING_INPUT_ATTACHMENT_INDEX_INFO};
    if (!description.inputAttachmentIndices.empty()) {
        inputIndices.colorAttachmentCount = u32(description.inputAttachmentIndices.size());
        inputIndices.pColorAttachmentInputIndices = description.inputAttachmentIndices.data();
        rendering.pNext = &inputIndices;
    }

    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = &rendering;
    info.stageCount = stageCount;
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthStencil;
    info.pColorBlendState = &blendState;
    info.pDynamicState = &dynamic;
    info.layout = description.layout->layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult result =
        context.functions.vkCreateGraphicsPipelines(context.device, cache, 1, &info, nullptr, &pipeline);
    if (result != VK_SUCCESS) {
        error = "vkCreateGraphicsPipelines failed (" + std::to_string(int(result)) + ") for " +
                description.vertex->library + "/" + description.vertex->name +
                (description.fragment ? " + " + description.fragment->library + "/" + description.fragment->name : "");
        return VK_NULL_HANDLE;
    }
    return pipeline;
}

VkPipeline createComputePipeline(Context& context, VkPipelineCache cache, const ComputePipelineDescription& description,
                                 std::string& error) {
    if (!description.compute || !description.layout) {
        error = "a compute pipeline needs a compute stage and a layout";
        return VK_NULL_HANDLE;
    }
    const ShaderEntry& entry = *description.compute;
    VkSpecializationInfo specialization = specializationInfo(description.specialization);
    VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    stage.module = entry.module;
    stage.pName = entry.reflection.entryPoint.c_str();
    if (!description.specialization.empty()) stage.pSpecializationInfo = &specialization;

    // The subgroup size the build recorded for the entry (cs_cull_lights builds its 32-bit mask from a ballot of 32 lights,
    // one per lane): asked for exactly where the device allows it, taken from the device's own subgroup size where that is
    // the size and the device cannot be asked (MoltenVK), or the pipeline is refused rather than made wrong
    VkPipelineShaderStageRequiredSubgroupSizeCreateInfo subgroup{
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO};
    if (const u32 size = entry.finish.requiredSubgroupSize) {
        switch (context.report.subgroupAccess(size)) {
            case DeviceReport::SubgroupAccess::Unavailable:
                error = entry.library + "/" + entry.name + " needs a subgroup of exactly " + std::to_string(size) +
                        " lanes and this device cannot give it (subgroup " +
                        std::to_string(context.report.subgroupSize) + ", range " +
                        std::to_string(context.report.minSubgroupSize) + ".." +
                        std::to_string(context.report.maxSubgroupSize) +
                        "): use the shared-memory variant of the kernel (vulkan-backend.md 3.6)";
                return VK_NULL_HANDLE;
            case DeviceReport::SubgroupAccess::Default:
                break;
            case DeviceReport::SubgroupAccess::Required:
                subgroup.requiredSubgroupSize = size;
                stage.pNext = &subgroup;
                // Every subgroup of the workgroup is full only when its x size is a multiple of the subgroup: the flag asks
                // the driver to guarantee it, and is valid only then (cs_cull_lights is 16 by 16: 256 invocations, the flag
                // does not apply)
                if (context.report.computeFullSubgroups && entry.reflection.localSize[0] % size == 0)
                    stage.flags |= VK_PIPELINE_SHADER_STAGE_CREATE_REQUIRE_FULL_SUBGROUPS_BIT;
                break;
        }
    }
    VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    info.stage = stage;
    info.layout = description.layout->layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult result =
        context.functions.vkCreateComputePipelines(context.device, cache, 1, &info, nullptr, &pipeline);
    if (result != VK_SUCCESS) {
        error = "vkCreateComputePipelines failed (" + std::to_string(int(result)) + ") for " + entry.library + "/" +
                entry.name;
        return VK_NULL_HANDLE;
    }
    return pipeline;
}

}  // namespace Host::Render::Vulkan
