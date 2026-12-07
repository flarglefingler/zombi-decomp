// One full-screen pass through the backend's pieces (FullScreenPass.h).
#include "Tools/VulkanSpike/FullScreenPass.h"

#include <algorithm>
#include <cstring>

#include "Render/Vulkan/Descriptor/DescriptorAllocator.h"
#include "Render/Vulkan/Pipeline/DynamicState.h"

namespace Host::Render::Vulkan::Spike {

bool FullScreenPass::create(Services& services, const FullScreenPassDescription& description, std::string& error) {
    description_ = description;
    vertex_ = services.shaders.load(description.vertexLibrary, description.vertexEntry, error);
    if (!vertex_) return false;
    fragment_ = services.shaders.load(description.library, description.entry, error);
    if (!fragment_) return false;
    layout_ = services.layouts.get({vertex_, fragment_}, error);
    if (!layout_) return false;

    GraphicsPipelineDescription pipeline;
    pipeline.vertex = vertex_;
    pipeline.fragment = fragment_;
    pipeline.layout = layout_;
    pipeline.colorFormats = {description.targetFormat};
    // The target's colour attachment 0 is also input attachment 0 (the shader's [[vk::input_attachment_index(0)]])
    if (description.fetchesTarget) pipeline.inputAttachmentIndices = {0};
    pipeline_ = createGraphicsPipeline(services.context, services.cache.handle(), pipeline, error);
    return pipeline_ != VK_NULL_HANDLE;
}

void FullScreenPass::destroy(Services& services) {
    if (pipeline_) services.context.functions.vkDestroyPipeline(services.context.device, pipeline_, nullptr);
    *this = FullScreenPass();
}

bool FullScreenPass::record(Services& services, Frame& frame, VkImage targetImage, VkImageView target,
                            VkExtent2D extent, const Image& source, const void* uniforms, std::string& error) {
    const FunctionTable& calls = services.context.functions;
    const bool fetch = description_.fetchesTarget;

    // The barriers first: the source is sampled by the pixel stage, the target is written (and read back by the shader)
    services.tracker.use(source.image, ImageUse::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
    services.tracker.use(targetImage, fetch ? ImageUse::ColorAttachmentLocalRead : ImageUse::ColorAttachment);
    services.tracker.flush(calls, frame.commands);

    // The sets of this draw, from the layout's reflected bindings
    VkDescriptorSet sets[kDescriptorSetCount] = {};
    u32 dynamicOffsets[kDescriptorSetCount][8] = {};
    u32 dynamicCounts[kDescriptorSetCount] = {};
    for (u32 set = 0; set < layout_->setCount; set++) {
        const SetLayout& setLayout = layout_->sets[set];
        if (!setLayout.used()) continue;
        sets[set] = frame.descriptors.allocate(setLayout.layout);
        if (!sets[set]) {
            error = "the frame's descriptor allocator is out of sets";
            return false;
        }
        DescriptorWriter writer(sets[set]);
        for (const LayoutBinding& binding : setLayout.bindings) {
            switch (binding.kind) {
                case DescriptorKind::UniformBuffer: {
                    ConstantBlock block;
                    const u32 size = std::min(description_.uniformBytes, binding.blockSize);
                    if (!frame.constants.write(uniforms, size, block, binding.blockSize)) {
                        error = "the frame's constant ring is full";
                        return false;
                    }
                    writer.uniformBufferDynamic(binding.binding, frame.constants.buffer(), binding.blockSize);
                    dynamicOffsets[set][dynamicCounts[set]++] = block.dynamicOffset;
                    break;
                }
                case DescriptorKind::SampledImage:
                    writer.sampledImage(binding.binding, source.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    break;
                case DescriptorKind::Sampler:
                    if (!binding.bakedSampler)
                        writer.sampler(binding.binding, services.samplers.get(description_.hostSampler));
                    break;
                case DescriptorKind::InputAttachment:
                    writer.inputAttachment(binding.binding, target, VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ);
                    break;
                default:
                    error = std::string("the pass has no resource for a ") + describe(binding.kind) + " at set " +
                            std::to_string(set) + " binding " + std::to_string(binding.binding);
                    return false;
            }
        }
        writer.update(services.context);
    }

    VkRenderingAttachmentInfo colour{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    colour.imageView = target;
    colour.imageLayout = fetch ? VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = fetch ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colour.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea = {{0, 0}, extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    calls.vkCmdBeginRendering(frame.commands, &rendering);
    // What the draw reads of the target is what an earlier draw of this rendering wrote; between two draws that overlap
    // this barrier goes again (StateTracker.h)
    if (fetch) StateTracker::recordLocalReadBarrier(calls, frame.commands);
    calls.vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    for (u32 set = 0; set < layout_->setCount; set++) {
        if (!sets[set]) continue;
        calls.vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_->layout, set, 1,
                                      &sets[set], dynamicCounts[set], dynamicOffsets[set]);
    }
    // Every dynamic state of a pipeline is set before a draw (DynamicState.h); the viewport has a negative height
    applyDynamicState(calls, frame.commands, fullScreenState(extent.width, extent.height));
    calls.vkCmdDraw(frame.commands, 3, 1, 0, 0);
    calls.vkCmdEndRendering(frame.commands);
    return true;
}

}  // namespace Host::Render::Vulkan::Spike
