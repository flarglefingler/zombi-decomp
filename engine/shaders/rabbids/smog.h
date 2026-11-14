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

// applySmog (ComputeForwardFogAndSmog's USE_SMOG half, read after the fog): a forward draw at view
// depth z behind (or inside) the smog volumes. The buffer holds, per pixel, the farthest depth inside
// a volume (r), minus the nearest (g) and the summed thickness (a) (smog.metal ps_3D); the draw reads it
// at its own pixel (samp_SmogBuffer, sampler 12: point filter, the texel of the pixel's own uv), clamps
// both ends of the span to its own depth and takes the thickness in front of it in proportion
// (ZDist / ZMinMax): the PC cache's compiled shaders (basic.fx tech_Forward key 0x8AD, SfxMat.fx key
// 0x8AE, USE_SMOG variants) run
//     rcp r0.x, v.w ; mul r0.xy, r0.x, v ; texld r0, r0, s12
//     min r1.x, Z, r0.x ; min r1.y, Z, -r0.y ; add r0.z, -r1.y, r1.x ; add r0.x, r0.y, r0.x
//     rcp r0.x, r0.x ; mul r0.x, r0.x, r0.w ; mul r0.x, r0.x, r0.z
//     mul r0.y, r0.x, c210.x ; cmp r0.x, r0.x, r0.y, 0 ; pow r1.x, r0.x, c210.y
//     add r0.x, r1.x, 1 ; rcp r0.x, r0.x
//     (colour) mad r0.yzw, colour, 1, -c211 ; mad colour, r0.x, r0.yzw, c211
// that is the same as ComputeInvSmogAmount below (c210 = f4_SmogCurve, c211 = f4_FogColor, the smog
// colour: the draw's own fog colour, black for the additive blend states). Only the colour changes,
// not the alpha. frame.smog.z is the pass's condition for keeping USE_SMOG in the draws' masks
// (0x4C96C0: the smog buffer exists, the settings' smog bit is on, the debug bit off).
// A span of zero width (ZMinMax = 0: a volume wholly behind the scene, both faces clamped to its depth,
// its sum 0) has nothing in front of the draw: the colour stays.
static inline float3 applySmog(constant FrameUniforms& frame, float3 color, float3 smogColor, float z, uint2 px,
                               texture2d<float> smogBuffer) {
    if (frame.smog.z == 0.0) return color;
    const float4 smog = smogBuffer.read(px);
    const float zMax = smog.r, zMin = -smog.g, zDist = smog.a, zMinMax = zMax - zMin;
    if (zMinMax == 0.0) return color;
    const float thickness = (min(zMax, z) - min(zMin, z)) * (zDist / zMinMax);
    return mix(smogColor, color, invSmogAmount(frame, thickness));
}
