#pragma once

// The post chain's constant blocks, used by PostProcessing.mm: the bloom pass's (it must match BloomPass in
// shaders/postprocess/postprocess.hlsli) and the post-process mask's (it must match PostProcessMaskUniforms in
// shaders/postprocess/LDRBloom_3DPass.hlsl). The HDR constants of the chain (kMiddleGray, kLumWhite, the target
// formats) are in GpuTypes.h.

#include "Gear/Types.h"

namespace Host::Render {
namespace detail {

// shaders/postprocess/postprocess.hlsli BloomPass
struct BloomPassUniforms {
    f32 params[4];     // f4_LogBlurParams
    f32 threshold[4];  // f4_Threshold
    f32 texel[4];
};

// shaders/postprocess/LDRBloom_3DPass.hlsl PostProcessMaskUniforms
struct PostProcessMaskUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 params[4];  // f4_PostProcessMaskParams (c6)
};

}  // namespace detail
}  // namespace Host::Render
