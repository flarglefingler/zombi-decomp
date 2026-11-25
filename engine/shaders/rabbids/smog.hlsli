// After rabbids/smog.h (smog.fxh): the fog and smog amounts, and reading the smog buffer that the smog volumes drew, for
// forward draws (USE_SMOG). The Metal header has the trace of the compiled shader this follows.
#ifndef ZD_SMOG_HLSLI
#define ZD_SMOG_HLSLI

#include "include/CommonReg.hlsli"

// ComputeInvFogAmount: the fog's transmission at a view depth in metres
float fogTransmission(float viewZ) {
    return saturate(max(exp2(viewZ * frame.worldFog.w), frame.worldFogRange.x));
}

// ComputeInvSmogAmount: how much of the scene shows through a thickness of smog.
float invSmogAmount(float thickness) {
    return saturate(1.0 / (1.0 + pow(max(thickness, 0.0) * frame.smog.x, frame.smog.y)));
}

// applySmog (ComputeForwardFogAndSmog's USE_SMOG half, read after the fog)
float3 applySmog(float3 color, float3 smogColor, float z, uint2 px, Texture2D<float4> smogBuffer) {
    if (frame.smog.z == 0.0) return color;
    const float4 smog = smogBuffer.Load(int3(px, 0));
    const float zMax = smog.r, zMin = -smog.g, zDist = smog.a, zMinMax = zMax - zMin;
    if (zMinMax == 0.0) return color;
    const float thickness = (min(zMax, z) - min(zMin, z)) * (zDist / zMinMax);
    return lerp(smogColor, color, invSmogAmount(thickness));
}

#endif
