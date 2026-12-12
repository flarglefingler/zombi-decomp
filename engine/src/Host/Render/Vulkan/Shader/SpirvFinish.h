#pragma once

#include <string>
#include <vector>

#include "Gear/Types.h"
#include "Render/Vulkan/Shader/BakedSampler.h"

// SpirvFinish: what the Vulkan shader chain does to the SPIR-V glslang makes, between glslang and the backend
// (docs/after-finishing/vulkan-backend.md, 3.6). It is the Vulkan twin of what `zd_spirv_to_msl` does on the way to Metal:
//
//   1. Invariant. The clip-space position of a vertex stage is marked Invariant, except where the entry is flagged
//      `noinvariant` (the shadow maps', the shafts', the lens flares' and the overlay's stages: their Metal originals were
//      not). The game's ISOLATE: the layers of one object are drawn by different shaders against LESSEQUAL depth, so their
//      positions must agree to the bit (docs/engine.md, Transforms and depth).
//   2. Pow. GLSL.std.450's Pow is undefined for x = 0 with y <= 0 (SPIRV-Cross writes it as Metal's `powr`, which is the
//      same), where the game's `pow` gave 1 for y = 0 (a draw without a specular power went dark). Every Pow becomes
//      `y == 0 ? 1 : pow(x, y)`. 12 of the build's 116 entry points use Pow.
//   3. The baked samplers. Of the `//zd:sampler` lines of the library's HLSL, those whose register the entry declares in
//      descriptor set 2 are recorded; the backend makes immutable samplers of them.
//   4. The subgroup size. `cs_cull_lights` builds a 32-bit mask from a ballot of 32 lights, one per lane, so its pipeline
//      asks the device for a subgroup of exactly 32 (VkPipelineShaderStageRequiredSubgroupSizeCreateInfo): the build records
//      the request next to the SPIR-V, because it is the shader that knows.
//
// The result is a valid SPIR-V module (`spirv-val --target-env vulkan1.3` accepts all of the build's) and a `.finish` text
// file beside it saying what was done. Finishing a finished module changes nothing. No Vulkan type is named here.

namespace Host::Render::Vulkan {

struct FinishOptions {
    bool invariantPosition = true;  // false: the entry is flagged noinvariant
    bool guardPow = true;
    u32 requiredSubgroupSize = 0;  // 0: no request
    std::vector<BakedSampler> samplerLines;  // every `//zd:sampler` line of the library's HLSL (source and headers)
};

// What finishing did and what the backend must know of the entry; written to and read from the `.finish` file
struct FinishReport {
    i32 executionModel = -1;
    bool invariantMarked = false;  // the position was marked now or already was
    u32 powGuarded = 0;  // the Pow instructions replaced now
    u32 requiredSubgroupSize = 0;
    std::vector<BakedSampler> bakedSamplers;  // the lines whose register the entry declares in set 2

    std::string toText() const;
    static bool parse(const std::string& text, FinishReport& report);
};

// Finishes the module in place; false (with `error` set) when a Pow cannot be guarded (a type this code does not know)
bool finishSpirv(std::vector<u32>& words, const FinishOptions& options, FinishReport& report, std::string& error);

// Replaces every GLSL.std.450 Pow with the guarded form; returns how many it replaced (0 for a module without one).
// Part of finishSpirv; public for the headless check, which finishes small modules of its own.
u32 guardPow(std::vector<u32>& words, std::string& error);

}  // namespace Host::Render::Vulkan
