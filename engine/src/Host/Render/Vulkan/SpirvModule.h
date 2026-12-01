#pragma once

#include <filesystem>
#include <vector>

#include "Gear/Types.h"

// SpirvModule: a shader entry point's SPIR-V as the build leaves it (build/shaders/hlsl/<library>/<entry>.spv, made by
// glslang from the HLSL and the same file the Metal chain turns into MSL), read and made ready for a Vulkan device.
//
// What is done to the words here is what the Metal chain's `zd_spirv_to_msl` does to a vertex stage before it writes MSL:
// the clip-space position is marked Invariant (the game's ISOLATE: the layers of one object are drawn by different
// shaders against the depth the first wrote, so the position must come out the same to the bit;
// docs/engine.md, Transforms and depth). docs/after-finishing/vulkan-backend.md, 3.6.

namespace Host::Render::Vulkan {

// The words of a .spv file; empty when it cannot be read or is not SPIR-V
std::vector<u32> readSpirv(const std::filesystem::path& file);

// Marks the BuiltIn Position output of a vertex stage Invariant (OpDecorate ... Invariant after its BuiltIn). Returns
// whether it added the decoration (false: not a vertex stage, no position, or already invariant).
bool markPositionInvariant(std::vector<u32>& words);

// The stage's execution model (spv::ExecutionModel: 0 vertex, 4 fragment, 5 GLCompute) of the first entry point, or -1
i32 executionModel(const std::vector<u32>& words);

}  // namespace Host::Render::Vulkan
