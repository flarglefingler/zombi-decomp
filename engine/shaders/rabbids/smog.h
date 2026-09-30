// After rabbids/smog.fxh: the fog and smog amounts, and reading the smog buffer that the smog
// volumes drew (rabbids/smog.metal), for the fullscreen pass and for forward draws (USE_SMOG).
#pragma once

#include "include/CommonReg.h"

// ComputeInvFogAmount: the fog's transmission at a view depth in metres,
// saturate(max(exp2(z * log2(1 - k/10000)), 1 - max fog)).
static inline float fogTransmission(constant FrameUniforms& frame, float viewZ) {
    return saturate(max(exp2(viewZ * frame.worldFog.w), frame.worldFogRange.x));
}

// ComputeInvSmogAmount: how much of the scene shows through a thickness of smog.
static inline float invSmogAmount(constant FrameUniforms& frame, float thickness) {
    return saturate(1.0 / (1.0 + pow(max(thickness, 0.0) * frame.smog.x, frame.smog.y)));
}

// applySmog: a forward draw at view depth z behind (or inside) the smog. The buffer holds, per
// pixel, the farthest depth inside a volume (r), minus the nearest (g), and the summed thickness
// (a); the thickness in front of z is scaled like the span in front of it.
static inline float3 applySmog(constant FrameUniforms& frame, float3 color, float3 smogColor, float z, uint2 px,
                               texture2d<float> smogBuffer) {
    if (frame.smog.z == 0.0) return color;
    const float4 smog = smogBuffer.read(px);
    const float zMax = smog.r, zMin = -smog.g, zDist = smog.a, zMinMax = zMax - zMin;
    if (zMinMax == 0.0) return color;
    const float thickness = (min(zMax, z) - min(zMin, z)) * (zDist / zMinMax);
    return mix(smogColor, color, invSmogAmount(frame, thickness));
}
