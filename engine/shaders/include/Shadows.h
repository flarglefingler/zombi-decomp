// After include/Shadows.fxh: the spot lights' shadows in the lighting pass.
#pragma once

#include "include/CommonReg.h"
#include "include/ShadowsHelper.h"

constant uint kMaxSpotMasks = 8;  // projected textures of shadowed spots a frame (USE_SHADOW_MASK, samp_ShadowMask)

// The in-shader spot shadow (USE_SHADOW_FORWARD, f4_ComputeLightAmount with
// f_ShadowFilteringMediumDB, as in the PC cache's spot variants): four hardware-compared bilinear
// taps (shadowTap, include/ShadowsHelper.h) on a 2x2 texel grid shifted by the pixel's parity
// (f_ComputeJitteringLow), f4_ShadowFetchConst = (2/S, 0, -1/S, 0) with S the map's size
// (0x4B39B0), averaged.
//
// SHADOW_USE_DIST_ATTENUATION (flag 0x10) also widens the grid with the distance to the light:
// jitter += jitter x f4_LightPos.w (the spot shadow blur, +0x9C) x the lookup's w.
// USE_SHADOW_MASK (flag 0x400 with a first texture, 0x4B5060): the light's projected texture,
// sampled at the lookup's own UV with a bilinear clamp sampler (state 1, stage 9), multiplies the
// shadow by mask.r x 2 (neutral 0.5; PC cache blob 126650: avg x 0.5 x mask x 4 - 1, then the
// lerp by the fade). Only shadowed spots have it: it's part of the shadow term.
static float spotShadow(constant GpuLight& light, float3 worldPos, float2 pixel, depth2d_array<float> shadowMaps,
                        sampler shadowSampler, array<texture2d<float>, kMaxSpotMasks> spotMasks, sampler maskSampler) {
    const float resolution = light.normalAtt.y;
    if (resolution <= 0.0) return 1.0;  // no map this frame (its fade is 0)
    float4 p = light.shadowViewProj * float4(worldPos, 1.0);
    if (p.w <= 0.0) return 1.0;  // behind the light, outside the cone anyway
    const float3 ndc = p.xyz / p.w;
    const float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    const float2 texel = uv * resolution;
    const uint slice = light.misc.z - 1;
    // frac(VPOS * 0.5): D3D9's VPOS is the pixel's integer position
    const float2 f = fract(floor(pixel) * 0.5) * 2.0;
    float4 j = float4(f, f - 1.0);  // f_ComputeJitteringLow, in texels
    if (light.misc.y & kLightShadowDistAtt) j += j * p.w * light.position.w;
    float lit = shadowTap(shadowMaps, shadowSampler, slice, texel + j.zw, resolution, ndc.z);
    lit += shadowTap(shadowMaps, shadowSampler, slice, texel + j.zy, resolution, ndc.z);
    lit += shadowTap(shadowMaps, shadowSampler, slice, texel + j.xw, resolution, ndc.z);
    lit += shadowTap(shadowMaps, shadowSampler, slice, texel + j.xy, resolution, ndc.z);
    lit *= 0.25;
    const uint mask = uint(light.normalAtt.z);
    if (mask != 0) lit *= spotMasks[mask - 1].sample(maskSampler, uv).r * 2.0;
    return lit;
}
