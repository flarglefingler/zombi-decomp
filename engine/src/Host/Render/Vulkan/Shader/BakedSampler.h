#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "Gear/Types.h"

// BakedSampler: a sampler whose state is written in the HLSL, on the line above its declaration:
//
//   //zd:sampler s20 filter=linear mip=none address=mirrored_repeat
//
// HLSL has no inline sampler, so the build bakes it: the Metal chain (`zd_spirv_to_msl`) writes a `constexpr sampler` into
// the generated MSL, and the Vulkan chain (`zd_spirv_finish`) records the same words next to the SPIR-V, where the backend
// makes an immutable sampler of them in the descriptor set layout (docs/after-finishing/vulkan-backend.md, 3.3). The line
// is parsed here as `zd_spirv_to_msl` does: it must start the line, a missing word keeps its default (nearest, no mip
// filter, clamp to edge), and the sampler is bound at register sN of descriptor set 2 (shaders/system/system.hlsli).
//
// No Vulkan type is named here, so the build tool and the headless check read it without a driver.

namespace Host::Render::Vulkan {

enum class SamplerFilter : u8 { Nearest, Linear };
enum class SamplerMip : u8 { None, Nearest, Linear };
enum class SamplerAddress : u8 { ClampToEdge, ClampToZero, Repeat, MirroredRepeat };

constexpr u32 kSamplerSet = 2;  // the descriptor set the HLSL puts its samplers in (register(sN, space2))

struct BakedSampler {
    u32 binding = 0;  // the register number sN
    SamplerFilter filter = SamplerFilter::Nearest;
    SamplerMip mip = SamplerMip::None;
    SamplerAddress address = SamplerAddress::ClampToEdge;

    // The line as written in a `.finish` file: `sampler s20 filter=linear mip=none address=mirrored_repeat`
    std::string toText() const;
    bool operator==(const BakedSampler& other) const;
};

// One `//zd:sampler` line (or the `sampler` line of a `.finish` file); false when the line is none of them
bool parseSamplerLine(const std::string& line, BakedSampler& sampler);

// Every `//zd:sampler` line of an HLSL file, in file order
std::vector<BakedSampler> readSamplerLines(const std::filesystem::path& hlsl);

}  // namespace Host::Render::Vulkan
