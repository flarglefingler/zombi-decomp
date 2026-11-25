// After postprocess/postprocess.h (postprocess.fxh): the constants the post chain's full-screen passes share.
#ifndef ZD_POSTPROCESS_HLSLI
#define ZD_POSTPROCESS_HLSLI

#include "system/system.hlsli"

// Per-pass constants for the bloom, downscale and DOF passes.
struct BloomPass {
    float4 params;     // f4_LogBlurParams: xy offset (uv), zw weights (rgb, alpha); brightpass: xy texel size
    float4 threshold;  // f4_Threshold
    float4 texel;      // xy: the source's texel size
};

ConstantBuffer<BloomPass> pass : SHADER_CBUFFER(2);

#endif
