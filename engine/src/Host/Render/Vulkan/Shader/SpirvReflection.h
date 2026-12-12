#pragma once

#include <string>
#include <vector>

#include "Gear/Types.h"

// SpirvReflection: what a shader entry point's SPIR-V says about the resources it binds, read straight from the words (no
// SPIRV-Tools, no SPIRV-Cross), so the backend builds its descriptor set layouts from the shaders instead of by hand
// (docs/after-finishing/vulkan-backend.md, 3.3).
//
// The HLSL binding macros (shaders/system/system.hlsli) give every resource a register space by kind: buffers in set 0,
// textures in set 1, samplers in set 2, input attachments in set 3, and the register number is the binding, so bindings
// are sparse (PS_Downscale2x2 has its constant buffer at binding 2 and its sampler at 20). A buffer binding is a uniform
// buffer in one shader and a storage buffer in another, which is why the kind is read from the SPIR-V and not assumed.
//
// No Vulkan type is named here: the build tool (`zd_spirv_finish --reflect`) and the headless check read it without a driver.

namespace Host::Render::Vulkan {

// The HLSL binding macros give four descriptor sets: buffers (0), textures (1), samplers (2), input attachments (3)
constexpr u32 kDescriptorSetCount = 4;

enum class DescriptorKind : u8 {
    UniformBuffer,
    StorageBuffer,
    SampledImage,
    StorageImage,
    Sampler,
    CombinedImageSampler,
    InputAttachment,
};

const char* describe(DescriptorKind kind);

struct ReflectedBinding {
    u32 set = 0;
    u32 binding = 0;
    DescriptorKind kind = DescriptorKind::UniformBuffer;
    u32 count = 1;  // the length of an array of descriptors (the lighting pass's cube maps are one)
    u32 blockSize = 0;  // a buffer's declared size in bytes (its fixed part, when it ends in a runtime array)
    bool runtimeArray = false;  // a storage buffer that ends in an array of unknown length
    bool readOnly = false;
    u32 inputAttachmentIndex = 0;  // an input attachment's [[vk::input_attachment_index(n)]]
};

struct ReflectedSpecialization {
    u32 specId = 0;  // the [[vk::constant_id(n)]]
    u32 bytes = 4;
    bool isBool = false;
};

struct ShaderReflection {
    i32 executionModel = -1;  // spv::ExecutionModel: 0 vertex, 4 fragment, 5 GLCompute
    std::string entryPoint;
    u32 localSize[3] = {0, 0, 0};  // a compute stage's workgroup
    std::vector<ReflectedBinding> bindings;  // sorted by set, then binding
    std::vector<ReflectedSpecialization> specializations;
    bool usesFloat16 = false;  // the Float16 capability: the device must have shaderFloat16
    bool usesSubgroupOperations = false;  // any GroupNonUniform capability
    bool usesPushConstants = false;  // none of the game's shaders do; a layout built for one would need a range
    u32 highestSet = 0;
};

// Reads the first entry point of the module; false (with `error` set) when the words are not a module this reader understands
bool reflectSpirv(const std::vector<u32>& words, ShaderReflection& reflection, std::string& error);

}  // namespace Host::Render::Vulkan
