// Setting the dynamic state of a draw (DynamicState.h).
#include "Render/Vulkan/Pipeline/DynamicState.h"

#include <cstring>

namespace Host::Render::Vulkan {

VkViewport metalViewport(u32 width, u32 height) { return {0.0f, f32(height), f32(width), -f32(height), 0.0f, 1.0f}; }

DynamicState fullScreenState(u32 width, u32 height) {
    DynamicState state;
    state.viewport = metalViewport(width, height);
    state.scissor = {{0, 0}, {width, height}};
    return state;
}

void applyDynamicState(const FunctionTable& calls, VkCommandBuffer commands, const DynamicState& state,
                       const DynamicState* previous) {
    if (!previous || std::memcmp(&state.viewport, &previous->viewport, sizeof(state.viewport)))
        calls.vkCmdSetViewport(commands, 0, 1, &state.viewport);
    if (!previous || std::memcmp(&state.scissor, &previous->scissor, sizeof(state.scissor)))
        calls.vkCmdSetScissor(commands, 0, 1, &state.scissor);
    if (!previous || state.cullMode != previous->cullMode) calls.vkCmdSetCullMode(commands, state.cullMode);
    if (!previous || state.frontFace != previous->frontFace) calls.vkCmdSetFrontFace(commands, state.frontFace);
    if (!previous || state.depthTest != previous->depthTest) calls.vkCmdSetDepthTestEnable(commands, state.depthTest);
    if (!previous || state.depthWrite != previous->depthWrite)
        calls.vkCmdSetDepthWriteEnable(commands, state.depthWrite);
    if (!previous || state.depthCompare != previous->depthCompare)
        calls.vkCmdSetDepthCompareOp(commands, state.depthCompare);
    if (!previous || state.stencilTest != previous->stencilTest)
        calls.vkCmdSetStencilTestEnable(commands, state.stencilTest);
    if (!previous || state.front.failOp != previous->front.failOp || state.front.passOp != previous->front.passOp ||
        state.front.depthFailOp != previous->front.depthFailOp || state.front.compareOp != previous->front.compareOp)
        calls.vkCmdSetStencilOp(commands, VK_STENCIL_FACE_FRONT_BIT, state.front.failOp, state.front.passOp,
                                state.front.depthFailOp, state.front.compareOp);
    if (!previous || state.back.failOp != previous->back.failOp || state.back.passOp != previous->back.passOp ||
        state.back.depthFailOp != previous->back.depthFailOp || state.back.compareOp != previous->back.compareOp)
        calls.vkCmdSetStencilOp(commands, VK_STENCIL_FACE_BACK_BIT, state.back.failOp, state.back.passOp,
                                state.back.depthFailOp, state.back.compareOp);
    if (!previous || state.front.compareMask != previous->front.compareMask)
        calls.vkCmdSetStencilCompareMask(commands, VK_STENCIL_FACE_FRONT_BIT, state.front.compareMask);
    if (!previous || state.back.compareMask != previous->back.compareMask)
        calls.vkCmdSetStencilCompareMask(commands, VK_STENCIL_FACE_BACK_BIT, state.back.compareMask);
    if (!previous || state.front.writeMask != previous->front.writeMask)
        calls.vkCmdSetStencilWriteMask(commands, VK_STENCIL_FACE_FRONT_BIT, state.front.writeMask);
    if (!previous || state.back.writeMask != previous->back.writeMask)
        calls.vkCmdSetStencilWriteMask(commands, VK_STENCIL_FACE_BACK_BIT, state.back.writeMask);
    if (!previous || state.front.reference != previous->front.reference)
        calls.vkCmdSetStencilReference(commands, VK_STENCIL_FACE_FRONT_BIT, state.front.reference);
    if (!previous || state.back.reference != previous->back.reference)
        calls.vkCmdSetStencilReference(commands, VK_STENCIL_FACE_BACK_BIT, state.back.reference);
    if (!previous || state.depthBias != previous->depthBias) calls.vkCmdSetDepthBiasEnable(commands, state.depthBias);
    if (!previous || state.depthBiasConstant != previous->depthBiasConstant ||
        state.depthBiasClamp != previous->depthBiasClamp || state.depthBiasSlope != previous->depthBiasSlope)
        calls.vkCmdSetDepthBias(commands, state.depthBiasConstant, state.depthBiasClamp, state.depthBiasSlope);
    if (!previous || std::memcmp(&state.blendConstants, &previous->blendConstants, sizeof(state.blendConstants)))
        calls.vkCmdSetBlendConstants(commands, state.blendConstants);
}

}  // namespace Host::Render::Vulkan
