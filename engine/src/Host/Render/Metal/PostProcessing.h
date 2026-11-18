#pragma once

// The post chain's types (PostProcessing.mm): the bloom pass's and the mask's constant blocks, and the HDR constants.

#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"
#include "Render/Metal/GpuTypes.h"
#include "K3D/Textures.h"
#include "K3D/Scene.h"
#include "Particles/ParticleSystem.h"

namespace Host::Render {
namespace detail {

// shaders/postprocess/postprocess.h BloomPass
struct BloomPassUniforms {
    f32 params[4];  // f4_LogBlurParams
    f32 threshold[4];  // f4_Threshold
    f32 texel[4];
};

// shaders/postprocess/LDRBloom_3DPass.metal PostProcessMaskUniforms
struct PostProcessMaskUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 params[4];  // f4_PostProcessMaskParams (c6)
};

}  // namespace detail
}  // namespace Host::Render
