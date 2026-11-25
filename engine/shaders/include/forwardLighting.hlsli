// After include/forwardLighting.fxh: per-vertex lighting for forward draws, up to 3 omni and 6 spot lights
// (kMaxOmniLightCount, kMaxSpotLightCount: include/CommonReg.hlsli, after forwardLightingCount.fxh), and the box environment
// lights' attenuation. The renderer picks the lights per draw (Renderer pickForwardLights) and passes their indices into
// the deferred light buffer (DrawUniforms.forwardLights).
#ifndef ZD_FORWARD_LIGHTING_HLSLI
#define ZD_FORWARD_LIGHTING_HLSLI

#include "include/CommonReg.hlsli"
#include "zd/core/select.hlsli"

// ComputeEnvLighting: 0x4CEA10 supplies the box's transform and near/far attenuation.
// Forward shaders don't multiply by the view's deferred environment intensity. PC cache
// SfxMat VS 0x6184021007C860AE (0xE626E, instructions +0x8DC..0xA14) and BasicRabbids VS
// 0x61840000000930AD (0x53976, +0x67C..0x874) multiply this attenuation only by 4.
float envAttenuation(GpuLight light, float3 p) {
    float3 d = mul(light.shadowViewProj, float4(p - light.position.xyz, 0.0)).xyz;
    float3 a = saturate((light.direction.xyz - abs(d)) / (light.direction.xyz - light.info.xyz));
    return min(min(a.x, a.y), a.z);
}

// The forward light constants: the renderer's light colour (as the deferred pass uses it).
float3 forwardLightColor(GpuLight l) {
    float3 c = l.color.rgb;
    if (l.misc.y & kLightScaleByWorldFactor) c *= frame.lighting.x;
    if (l.misc.w) c = -c;
    return c;
}

// One light's share of ComputeAccumulateLighting: half-Lambert, the spot cone for the spot lights, the attenuation. The
// caller gives the light's index in the light buffer: a draw whose constants are DrawUniforms reads it from
// draw.forwardLights (accumulateLighting below); a draw with constants of its own (material/ProjectorMaterial.hlsl) reads its
// own list.
void addForwardLight(uint lightIndex, bool spot, float3 pos, float3 n, bool withNormal, inout float3 color,
                     inout float3 dir) {
    GpuLight l = lights[lightIndex];
    float3 d = l.position.xyz - pos;
    float dist = length(d);
    d /= max(dist, 1e-5);
    float att = withNormal ? dot(n, d) * 0.5 + 0.5 : 1.0;
    if (spot) att *= saturate(dot(d, -l.direction.xyz) * l.info.z + l.info.w);  // spot cone
    att *= saturate(dist * l.info.x + l.info.y);
    color += forwardLightColor(l) * att;
    dir += d * att;
}

// ComputeAccumulateLighting: half-Lambert omni and spot lights, the summed colour and the attenuation-weighted direction
// towards them. Without a normal (ComputeAccumulateLightingWithoutNrm, sprites) the half-Lambert term is left out.
void accumulateLighting(uint omniCount, uint spotCount, float3 pos, float3 n, bool withNormal, out float3 color,
                        out float3 dir) {
    color = 0.0;
    dir = scalarSelect(withNormal, n * 0.0001, float3(0, 0, 0.0001));
    for (uint i = 0; i < omniCount + spotCount; i++)
        addForwardLight(draw.forwardLights[i / 4][i % 4], i >= omniCount, pos, n, withNormal, color, dir);
}

// The same with the light indices given: a layer's own constants hold them (SfxMat, ProjectorMaterial), not the draw's
// DrawUniforms.forwardLights.
void accumulateLighting(uint4 indices[(kMaxOmniLightCount + kMaxSpotLightCount + 3) / 4], uint omniCount, uint spotCount,
                        float3 pos, float3 n, bool withNormal, out float3 color, out float3 dir) {
    color = 0.0;
    dir = scalarSelect(withNormal, n * 0.0001, float3(0, 0, 0.0001));
    for (uint i = 0; i < omniCount + spotCount; i++) {
        GpuLight l = lights[indices[i / 4][i % 4]];
        float3 d = l.position.xyz - pos;
        float dist = length(d);
        d /= max(dist, 1e-5);
        float att = withNormal ? dot(n, d) * 0.5 + 0.5 : 1.0;
        if (i >= omniCount) att *= saturate(dot(d, -l.direction.xyz) * l.info.z + l.info.w);  // spot cone
        att *= saturate(dist * l.info.x + l.info.y);
        color += forwardLightColor(l) * att;
        dir += d * att;
    }
}

#endif
