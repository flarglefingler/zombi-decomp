// After include/forwardLighting.fxh: per-vertex lighting for forward draws, up to 3 omni and 6
// spot lights (include/forwardLightingCount.h), and the box environment lights' attenuation. The
// renderer picks the lights per draw (Renderer pickForwardLights) and passes their indices into
// the deferred light buffer.
#pragma once

#include "include/CommonReg.h"

// ComputeEnvLighting: 0x4CEA10 supplies the box's transform and near/far attenuation.
// Forward shaders don't multiply by the view's deferred environment intensity. PC cache
// SfxMat VS 0x6184021007C860AE (0xE626E, instructions +0x8DC..0xA14) and BasicRabbids VS
// 0x61840000000930AD (0x53976, +0x67C..0x874) multiply this attenuation only by 4.
static inline float envAttenuation(constant GpuLight& light, float3 p) {
    float3 d = (light.shadowViewProj * float4(p - light.position.xyz, 0.0)).xyz;
    float3 a = saturate((light.direction.xyz - abs(d)) / (light.direction.xyz - light.info.xyz));
    return min(min(a.x, a.y), a.z);
}

// The forward light constants: the renderer's light colour (as the deferred pass uses it).
static inline float3 forwardLightColor(constant FrameUniforms& frame, constant GpuLight& l) {
    float3 c = l.color.rgb;
    if (l.misc.y & kLightScaleByWorldFactor) c *= frame.lighting.x;
    return l.misc.w ? -c : c;
}

// ComputeAccumulateLighting: half-Lambert omni and spot lights (GetOmniDiffuseNrmBiased), the
// summed colour and the attenuation-weighted direction towards them. Without a normal
// (ComputeAccumulateLightingWithoutNrm, sprites) the half-Lambert term is left out.
static inline void accumulateLighting(constant FrameUniforms& frame, constant GpuLight* lights, constant uint4* indices,
                                      uint omniCount, uint spotCount, float3 pos, float3 n, bool withNormal,
                                      thread float3& color, thread float3& dir) {
    color = 0.0;
    dir = withNormal ? n * 0.0001 : float3(0, 0, 0.0001);
    for (uint i = 0; i < omniCount + spotCount; i++) {
        constant GpuLight& l = lights[indices[i / 4][i % 4]];
        float3 d = l.position.xyz - pos;
        float dist = length(d);
        d /= max(dist, 1e-5);
        float att = withNormal ? dot(n, d) * 0.5 + 0.5 : 1.0;
        if (i >= omniCount) att *= saturate(dot(d, -l.direction.xyz) * l.info.z + l.info.w);  // spot cone
        att *= saturate(dist * l.info.x + l.info.y);
        color += forwardLightColor(frame, l) * att;
        dir += d * att;
    }
}
