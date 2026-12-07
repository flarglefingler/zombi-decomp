// Setting the dynamic state of a draw (DynamicState.h).
#include "Render/Vulkan/Pipeline/DynamicState.h"

namespace Host::Render::Vulkan {

VkViewport metalViewport(u32 width, u32 height) { return {0.0f, f32(height), f32(width), -f32(height), 0.0f, 1.0f}; }

DynamicState fullScreenState(u32 width, u32 height) {
    DynamicState state;
    state.viewport = metalViewport(width, height);
    state.scissor = {{0, 0}, {width, height}};
    return state;
}

void applyDynamicState(const FunctionTable& calls, VkCommandBuffer commands, const DynamicState& state) {
    calls.vkCmdSetViewport(commands, 0, 1, &state.viewport);
    calls.vkCmdSetScissor(commands, 0, 1, &state.scissor);
    calls.vkCmdSetCullMode(commands, state.cullMode);
    calls.vkCmdSetFrontFace(commands, state.frontFace);
    calls.vkCmdSetDepthTestEnable(commands, state.depthTest);
    calls.vkCmdSetDepthWriteEnable(commands, state.depthWrite);
    calls.vkCmdSetDepthCompareOp(commands, state.depthCompare);
    calls.vkCmdSetStencilTestEnable(commands, state.stencilTest);
    calls.vkCmdSetStencilOp(commands, VK_STENCIL_FACE_FRONT_BIT, state.front.failOp, state.front.passOp,
                            state.front.depthFailOp, state.front.compareOp);
    calls.vkCmdSetStencilOp(commands, VK_STENCIL_FACE_BACK_BIT, state.back.failOp, state.back.passOp,
                            state.back.depthFailOp, state.back.compareOp);
    calls.vkCmdSetStencilCompareMask(commands, VK_STENCIL_FACE_FRONT_BIT, state.front.compareMask);
    calls.vkCmdSetStencilCompareMask(commands, VK_STENCIL_FACE_BACK_BIT, state.back.compareMask);
    calls.vkCmdSetStencilWriteMask(commands, VK_STENCIL_FACE_FRONT_BIT, state.front.writeMask);
    calls.vkCmdSetStencilWriteMask(commands, VK_STENCIL_FACE_BACK_BIT, state.back.writeMask);
    calls.vkCmdSetStencilReference(commands, VK_STENCIL_FACE_FRONT_BIT, state.front.reference);
    calls.vkCmdSetStencilReference(commands, VK_STENCIL_FACE_BACK_BIT, state.back.reference);
    calls.vkCmdSetDepthBiasEnable(commands, state.depthBias);
    calls.vkCmdSetDepthBias(commands, state.depthBiasConstant, state.depthBiasClamp, state.depthBiasSlope);
    calls.vkCmdSetBlendConstants(commands, state.blendConstants);
}

}  // namespace Host::Render::Vulkan
