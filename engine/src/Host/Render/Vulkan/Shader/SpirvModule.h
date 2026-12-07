#pragma once

#include <filesystem>
#include <vector>

#include "Gear/Types.h"

// SpirvModule: a shader entry point's SPIR-V words, read from a .spv file and walked instruction by instruction.
//
// The words come from glslang (build/shaders/hlsl/<library>/<entry>.spv, the file the Metal chain turns into MSL) and
// are finished for a Vulkan device by SpirvFinish.h. The first thing finishing does is what the Metal chain's
// `zd_spirv_to_msl` does to a vertex stage: the clip-space position is marked Invariant (the game's ISOLATE: the layers
// of one object are drawn by different shaders against the depth the first wrote, so the position must come out the same
// to the bit; docs/engine.md, Transforms and depth). docs/after-finishing/vulkan-backend.md, 3.6.

namespace Host::Render::Vulkan {

// One instruction of a module: its opcode, its length in words and where it starts
struct SpirvInstruction {
    u32 opcode = 0;
    u32 wordCount = 0;
    size_t offset = 0;
    const u32* words = nullptr;  // words[0] is the opcode word; the operands follow
};

// The instruction at `offset` (from kSpirvHeaderWords on); false at the end of the module or at a broken length
bool instructionAt(const std::vector<u32>& words, size_t offset, SpirvInstruction& instruction);

constexpr size_t kSpirvHeaderWords = 5;

// The words of a .spv file; empty when it cannot be read or is not SPIR-V
std::vector<u32> readSpirv(const std::filesystem::path& file);

// Writes the words to a file; false when it cannot be written
bool writeSpirv(const std::filesystem::path& file, const std::vector<u32>& words);

// Marks the BuiltIn Position output of a vertex stage Invariant (OpDecorate ... Invariant after its BuiltIn). Returns
// whether it added the decoration (false: not a vertex stage, no position, or already invariant).
bool markPositionInvariant(std::vector<u32>& words);

// Whether the vertex stage's BuiltIn Position output is decorated Invariant (false for another stage)
bool positionIsInvariant(const std::vector<u32>& words);

// The stage's execution model (spv::ExecutionModel: 0 vertex, 4 fragment, 5 GLCompute) of the first entry point, or -1
i32 executionModel(const std::vector<u32>& words);

}  // namespace Host::Render::Vulkan
