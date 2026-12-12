#pragma once

#include "Gear/Types.h"
#include "Render/Vulkan/FunctionTable.h"

// DynamicState: the state of a draw that is not in the pipeline. Vulkan 1.3 makes the cull mode, the front face, the depth
// test, the depth write and compare, the stencil ops and the depth bias dynamic, and the renderer sets a depth-stencil
// state and a cull mode before nearly every one of its 1,176 draws a frame in the Safe House, so the pipelines do not
// multiply by them (docs/after-finishing/vulkan-backend.md, 3.1; docs/performance_report.md F4).
//
// The primitive topology is not on the list: the renderer draws 46 of its 50 draw sites as triangle lists and four as strips,
// so a pipeline per topology is a handful, and a dynamic topology is restricted to one topology class unless the device has
// dynamicPrimitiveTopologyUnrestricted (and MoltenVK, which cannot switch off Metal's strip restart for a topology it does
// not know, reports a warning for every pipeline that leaves it dynamic). It is GraphicsPipelineDescription::topology.
//
// Every graphics pipeline the backend makes declares exactly the list in kDynamicStates, and a command buffer that draws with
// one must have set all of them: applyDynamicState() does, from one value, so a pass cannot forget one (the validation layer
// reports a draw with a dynamic state that was never set).

namespace Host::Render::Vulkan {

struct StencilFaceState {
    VkStencilOp failOp = VK_STENCIL_OP_KEEP;
    VkStencilOp passOp = VK_STENCIL_OP_KEEP;
    VkStencilOp depthFailOp = VK_STENCIL_OP_KEEP;
    VkCompareOp compareOp = VK_COMPARE_OP_ALWAYS;
    u32 compareMask = 0xFF;
    u32 writeMask = 0xFF;
    u32 reference = 0;
};

struct DynamicState {
    VkViewport viewport{};
    VkRect2D scissor{};
    VkCullModeFlags cullMode = VK_CULL_MODE_NONE;
    // Metal's default winding, clockwise, read in the framebuffer: with the viewport below the same SPIR-V and the same
    // vertices come out as Metal's (3.8; the first culled draw confirms it, which the full-screen passes do not exercise)
    VkFrontFace frontFace = VK_FRONT_FACE_CLOCKWISE;
    bool depthTest = false;
    bool depthWrite = false;
    VkCompareOp depthCompare = VK_COMPARE_OP_ALWAYS;
    bool stencilTest = false;
    StencilFaceState front, back;
    bool depthBias = false;
    f32 depthBiasConstant = 0.0f, depthBiasClamp = 0.0f, depthBiasSlope = 0.0f;
    f32 blendConstants[4] = {0.0f, 0.0f, 0.0f, 0.0f};
};

// The dynamic states of every graphics pipeline, in the order applyDynamicState sets them
inline constexpr VkDynamicState kDynamicStates[] = {
    VK_DYNAMIC_STATE_VIEWPORT,           VK_DYNAMIC_STATE_SCISSOR,
    VK_DYNAMIC_STATE_CULL_MODE,          VK_DYNAMIC_STATE_FRONT_FACE,
    VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,  VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,
    VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,   VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,
    VK_DYNAMIC_STATE_STENCIL_OP,         VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
    VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_REFERENCE,
    VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE,  VK_DYNAMIC_STATE_DEPTH_BIAS,
    VK_DYNAMIC_STATE_BLEND_CONSTANTS,
};

// The viewport of Metal's convention over a target of `width` by `height`: a negative height, because Metal's clip space has
// +y up and Vulkan's has +y down (core since 1.1). The vertex stage, the uv, the pixel position and the winding then come out
// as Metal's (vulkan-backend.md 3.8).
VkViewport metalViewport(u32 width, u32 height);

// Sets everything in kDynamicStates on the command buffer
void applyDynamicState(const FunctionTable& calls, VkCommandBuffer commands, const DynamicState& state,
                       const DynamicState* previous = nullptr);

// The state of a pass that draws full-screen triangles over a target: the Metal viewport and a scissor over all of it, no
// culling, no depth, no stencil
DynamicState fullScreenState(u32 width, u32 height);

}  // namespace Host::Render::Vulkan
