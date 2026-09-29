// Per-pass constants shared by the post chain's full-screen passes.
#pragma once

#include "include/common.h"

// Per-pass constants for the bloom passes.
struct BloomPass {
    float4 params;     // f4_LogBlurParams: xy offset (uv), zw weights (rgb, alpha); brightpass: xy texel size
    float4 threshold;  // f4_Threshold
    float4 texel;      // xy: the source's texel size
};
