// One full-screen pass from the build's SPIR-V (FullScreenPass.h).
#include "Tools/VulkanSpike/FullScreenPass.h"

#include <algorithm>
#include <cstring>

#include "Render/Vulkan/SpirvModule.h"

namespace Host::Render::Vulkan::Spike {

namespace {

VkShaderModule makeModule(Context& context, std::vector<u32>& words) {
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = words.size() * sizeof(u32);
    info.pCode = words.data();
    VkShaderModule module = VK_NULL_HANDLE;
    context.functions.vkCreateShaderModule(context.device, &info, nullptr, &module);
    return module;
}

}  // namespace

bool FullScreenPass::create(Context& context, const FullScreenPassDescription& description, std::string& error) {
    const FunctionTable& calls = context.functions;
    description_ = description;
    std::vector<u32> vertexWords = readSpirv(description.vertexSpirv);
    std::vector<u32> fragmentWords = readSpirv(description.fragmentSpirv);
    if (vertexWords.empty() || fragmentWords.empty()) {
        error = "cannot read " + description.vertexSpirv.string() + " or " + description.fragmentSpirv.string();
        return false;
    }
    markPositionInvariant(vertexWords);  // the game's ISOLATE (SpirvModule.h)
    vertex_ = makeModule(context, vertexWords);
    fragment_ = makeModule(context, fragmentWords);

    // The sampler of a `//zd:sampler` line: baked into the set layout, so the pass binds nothing for it
    if (description.samplerBinding >= 0) {
        VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        const SamplerState& state = description.sampler;
        samplerInfo.magFilter = samplerInfo.minFilter = state.linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        samplerInfo.mipmapMode = state.mipLinear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        samplerInfo.addressModeU = samplerInfo.addressModeV = samplerInfo.addressModeW = state.address;
        samplerInfo.maxLod = state.mipNone ? 0.0f : VK_LOD_CLAMP_NONE;
        samplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        calls.vkCreateSampler(context.device, &samplerInfo, nullptr, &sampler_);
    }

    // Set 0: the constant buffer; set 1: the texture at register 0; set 2: the baked sampler
    VkDescriptorSetLayoutBinding uniformBinding{};
    uniformBinding.binding = u32(std::max(description.uniformBinding, 0));
    uniformBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    uniformBinding.descriptorCount = 1;
    uniformBinding.stageFlags = VK_SHADER_STAGE_ALL_GRAPHICS;
    VkDescriptorSetLayoutBinding imageBinding{};
    imageBinding.binding = 0;
    imageBinding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    imageBinding.descriptorCount = 1;
    imageBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutBinding samplerBinding{};
    samplerBinding.binding = u32(std::max(description.samplerBinding, 0));
    samplerBinding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    samplerBinding.descriptorCount = 1;
    samplerBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    if (description.samplerBaked) samplerBinding.pImmutableSamplers = &sampler_;
    VkDescriptorSetLayoutBinding attachmentBinding{};
    attachmentBinding.binding = u32(std::max(description.attachmentBinding, 0));
    attachmentBinding.descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
    attachmentBinding.descriptorCount = 1;
    attachmentBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorSetLayoutBinding* bindings[4] = {&uniformBinding, &imageBinding, &samplerBinding,
                                                       &attachmentBinding};
    const bool used[4] = {description.uniformBinding >= 0, true, description.samplerBinding >= 0,
                          description.attachmentBinding >= 0};
    for (int set = 0; set < 4; set++) {
        VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        layoutInfo.bindingCount = used[set] ? 1 : 0;
        layoutInfo.pBindings = used[set] ? bindings[set] : nullptr;
        calls.vkCreateDescriptorSetLayout(context.device, &layoutInfo, nullptr, &setLayouts_[set]);
    }
    VkPipelineLayoutCreateInfo pipelineLayoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pipelineLayoutInfo.setLayoutCount = 4;
    pipelineLayoutInfo.pSetLayouts = setLayouts_;
    calls.vkCreatePipelineLayout(context.device, &pipelineLayoutInfo, nullptr, &layout_);

    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_;
    stages[0].pName = "vs_Copy";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_;
    // The entry point's name is the one the library's .spv was made for: the file name without its extension
    const std::string fragmentName = description.fragmentSpirv.stem().string();
    stages[1].pName = fragmentName.c_str();
    VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState attachment{};
    attachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;
    const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &description.targetFormat;
    // The target's colour attachment 0 is also subpass input 0 (the shader's [[vk::input_attachment_index(0)]])
    const u32 inputIndex = 0;
    VkRenderingInputAttachmentIndexInfo inputIndices{VK_STRUCTURE_TYPE_RENDERING_INPUT_ATTACHMENT_INDEX_INFO};
    inputIndices.colorAttachmentCount = 1;
    inputIndices.pColorAttachmentInputIndices = &inputIndex;
    if (description.attachmentBinding >= 0) rendering.pNext = &inputIndices;
    VkGraphicsPipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pipelineInfo.pNext = &rendering;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &assembly;
    pipelineInfo.pViewportState = &viewport;
    pipelineInfo.pRasterizationState = &raster;
    pipelineInfo.pMultisampleState = &multisample;
    pipelineInfo.pColorBlendState = &blend;
    pipelineInfo.pDynamicState = &dynamic;
    pipelineInfo.layout = layout_;
    if (calls.vkCreateGraphicsPipelines(context.device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline_) !=
        VK_SUCCESS) {
        error = "vkCreateGraphicsPipelines failed for " + description.fragmentSpirv.string();
        return false;
    }

    // The descriptors: one set of each kind, for the one draw
    const VkDescriptorPoolSize poolSizes[4] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kPassSlots},
                                               {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kPassSlots},
                                               {VK_DESCRIPTOR_TYPE_SAMPLER, kPassSlots},
                                               {VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, kPassSlots}};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = 4 * kPassSlots;
    poolInfo.poolSizeCount = 4;
    poolInfo.pPoolSizes = poolSizes;
    calls.vkCreateDescriptorPool(context.device, &poolInfo, nullptr, &pool_);
    for (u32 slot = 0; slot < kPassSlots; slot++) {
        VkDescriptorSetAllocateInfo allocateInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocateInfo.descriptorPool = pool_;
        allocateInfo.descriptorSetCount = 4;
        allocateInfo.pSetLayouts = setLayouts_;
        calls.vkAllocateDescriptorSets(context.device, &allocateInfo, sets_[slot]);
        if (description.uniformBinding >= 0)
            createBuffer(context, 256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true, uniformBuffers_[slot]);
    }
    return true;
}

void FullScreenPass::destroy(Context& context) {
    const FunctionTable& calls = context.functions;
    for (Buffer& buffer : uniformBuffers_) destroyBuffer(context, buffer);
    if (pool_) calls.vkDestroyDescriptorPool(context.device, pool_, nullptr);
    if (pipeline_) calls.vkDestroyPipeline(context.device, pipeline_, nullptr);
    if (layout_) calls.vkDestroyPipelineLayout(context.device, layout_, nullptr);
    for (VkDescriptorSetLayout layout : setLayouts_) {
        if (layout) calls.vkDestroyDescriptorSetLayout(context.device, layout, nullptr);
    }
    if (sampler_) calls.vkDestroySampler(context.device, sampler_, nullptr);
    if (vertex_) calls.vkDestroyShaderModule(context.device, vertex_, nullptr);
    if (fragment_) calls.vkDestroyShaderModule(context.device, fragment_, nullptr);
    *this = FullScreenPass();
}

void FullScreenPass::record(Context& context, VkCommandBuffer commands, VkImageView target, VkExtent2D extent,
                            VkImageView source, const void* uniforms, u32 slot) {
    const FunctionTable& calls = context.functions;
    VkWriteDescriptorSet writes[4] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET},
                                      {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET},
                                      {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET},
                                      {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
    VkDescriptorBufferInfo bufferInfo{uniformBuffers_[slot].buffer, 0, description_.uniformBytes};
    VkDescriptorImageInfo imageInfo{VK_NULL_HANDLE, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    u32 writeCount = 0;
    if (description_.uniformBinding >= 0) {
        std::memcpy(uniformBuffers_[slot].mapped, uniforms, description_.uniformBytes);
        writes[writeCount].dstSet = sets_[slot][0];
        writes[writeCount].dstBinding = u32(description_.uniformBinding);
        writes[writeCount].descriptorCount = 1;
        writes[writeCount].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[writeCount].pBufferInfo = &bufferInfo;
        writeCount++;
    }
    writes[writeCount].dstSet = sets_[slot][1];
    writes[writeCount].dstBinding = 0;
    writes[writeCount].descriptorCount = 1;
    writes[writeCount].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    writes[writeCount].pImageInfo = &imageInfo;
    writeCount++;
    VkDescriptorImageInfo samplerInfo{sampler_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    if (description_.samplerBinding >= 0 && !description_.samplerBaked) {
        writes[writeCount].dstSet = sets_[slot][2];
        writes[writeCount].dstBinding = u32(description_.samplerBinding);
        writes[writeCount].descriptorCount = 1;
        writes[writeCount].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[writeCount].pImageInfo = &samplerInfo;
        writeCount++;
    }
    const bool fetch = description_.attachmentBinding >= 0;
    VkDescriptorImageInfo attachmentInfo{VK_NULL_HANDLE, target, VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ};
    if (fetch) {
        writes[writeCount].dstSet = sets_[slot][3];
        writes[writeCount].dstBinding = u32(description_.attachmentBinding);
        writes[writeCount].descriptorCount = 1;
        writes[writeCount].descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
        writes[writeCount].pImageInfo = &attachmentInfo;
        writeCount++;
    }
    calls.vkUpdateDescriptorSets(context.device, writeCount, writes, 0, nullptr);

    VkRenderingAttachmentInfo colour{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    colour.imageView = target;
    colour.imageLayout = fetch ? VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = fetch ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colour.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    VkRenderingInfo renderingInfo{VK_STRUCTURE_TYPE_RENDERING_INFO};
    renderingInfo.renderArea = {{0, 0}, extent};
    renderingInfo.layerCount = 1;
    renderingInfo.colorAttachmentCount = 1;
    renderingInfo.pColorAttachments = &colour;
    calls.vkCmdBeginRendering(commands, &renderingInfo);
    if (fetch) {
        // What the draw reads of the target is what an earlier draw of this rendering wrote: the colour output, then
        // the fragment shader's input read, pixel by pixel. Between two draws that overlap this barrier goes again.
        VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        memory.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        memory.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        memory.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        memory.dstAccessMask = VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &memory;
        calls.vkCmdPipelineBarrier2(commands, &dependency);
    }
    calls.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    calls.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 4, sets_[slot], 0, nullptr);
    const VkViewport viewport{0.0f, f32(extent.height), f32(extent.width), -f32(extent.height), 0.0f, 1.0f};
    const VkRect2D scissor{{0, 0}, extent};
    calls.vkCmdSetViewport(commands, 0, 1, &viewport);
    calls.vkCmdSetScissor(commands, 0, 1, &scissor);
    calls.vkCmdDraw(commands, 3, 1, 0, 0);
    calls.vkCmdEndRendering(commands);
}

}  // namespace Host::Render::Vulkan::Spike
