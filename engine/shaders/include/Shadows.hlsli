// After include/Shadows.h (Shadows.fxh): the spot lights' shadows in the lighting pass. This file carries the spot half
// only; the sun's cascades (SunShadowConsts, sunShadow) stay in include/Shadows.h until lighting/shadowFiltering moves.
#ifndef ZD_SHADOWS_HLSLI
#define ZD_SHADOWS_HLSLI

#include "include/CommonReg.hlsli"
#include "include/ShadowsHelper.hlsli"

static const uint kMaxSpotMasks = 8;  // projected textures of shadowed spots a frame (USE_SHADOW_MASK, samp_ShadowMask)

Texture2D<float4> spotMasks[kMaxSpotMasks] : SHADER_TEXTURE(18);

// The in-shader spot shadow (USE_SHADOW_FORWARD, f4_ComputeLightAmount with f_ShadowFilteringMediumDB): four
// hardware-compared bilinear taps on a 2x2 texel grid shifted by f_ComputeJitteringLow, averaged. The Metal header
// has the trace of every constant (the jitter is the pixel's screen UV, known-bugs.md 259, reproduced).
float spotShadow(GpuLight light, float3 worldPos, float2 screenUv, Texture2DArray<float> shadowMaps,
                 SamplerComparisonState shadowSampler, SamplerState maskSampler) {
    const float resolution = light.normalAtt.y;
    if (resolution <= 0.0) return 1.0;  // no map this frame (its fade is 0)
    float4 p = mul(light.shadowViewProj, float4(worldPos, 1.0));
    if (p.w <= 0.0) return 1.0;  // behind the light, outside the cone anyway
    const float3 ndc = p.xyz / p.w;
    const float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    const float2 texel = uv * resolution;
    const uint slice = light.misc.z - 1;
    const float2 f = frac(screenUv * 0.5) * 2.0;  // (u, v) in texels: 0.5 x 2 / S x S
    float4 j = float4(f, f - 1.0);                // f_ComputeJitteringLow, in texels
    if (light.misc.y & kLightShadowDistAtt) j += j * p.w * light.position.w;
    float lit = shadowTap(shadowMaps, shadowSampler, slice, texel + j.zw, resolution, ndc.z);
    lit += shadowTap(shadowMaps, shadowSampler, slice, texel + j.zy, resolution, ndc.z);
    lit += shadowTap(shadowMaps, shadowSampler, slice, texel + j.xw, resolution, ndc.z);
    lit += shadowTap(shadowMaps, shadowSampler, slice, texel + j.xy, resolution, ndc.z);
    lit *= 0.25;
    const uint mask = uint(light.normalAtt.z);
    if (mask != 0) lit *= spotMasks[mask - 1].Sample(maskSampler, uv).r * 2.0;
    return lit;
}

#endif
