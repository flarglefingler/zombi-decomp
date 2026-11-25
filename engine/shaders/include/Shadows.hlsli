// After include/Shadows.fxh: the spot lights' shadows in the lighting pass, and the sun's cascades in the sun's
// shadow mask pass (lighting/shadowFiltering.hlsl).
#ifndef ZD_SHADOWS_HLSLI
#define ZD_SHADOWS_HLSLI

#include "include/CommonReg.hlsli"
#include "include/ShadowsHelper.hlsli"
#include "zd/core/select.hlsli"

static const uint kMaxSpotMasks = 8;  // projected textures of shadowed spots a frame (USE_SHADOW_MASK, samp_ShadowMask)

Texture2D<float4> spotMasks[kMaxSpotMasks] : SHADER_TEXTURE(18);

// The in-shader spot shadow (USE_SHADOW_FORWARD, f4_ComputeLightAmount with
// f_ShadowFilteringMediumDB, as in the PC cache's spot variants): four hardware-compared bilinear
// taps (shadowTap, include/ShadowsHelper.hlsli) on a 2x2 texel grid shifted by f_ComputeJitteringLow
// (the PS's `frc(0.5 * v2.xy) * f4_ShadowFetchConst.x + f4_ShadowFetchConst.yyzz`, with
// f4_ShadowFetchConst = (2/S, 0, -1/S, 0), S the map's size, 0x4B39B0), averaged.
//
// What the jitter reads is TEXCOORD2 of the shadowed variants' vertex shader (PC cache file 10,
// technique 1, VS mask 0x400000000000: `mad oT3.xy, ndc, (0.5, -0.5), 0.5`), which is the pixel's
// SCREEN UV, 0 to 1: its half never reaches the frc's wrap, so the grid's shift is the UV in texels,
// (u, v) and (u - 1, v - 1), a ramp across the screen and not a per-pixel parity (the name and the frc say VPOS
// was meant; the vertex shader delivers a UV: known-bugs.md 259, reproduced). `screenUv` is that value.
//
// SHADOW_USE_DIST_ATTENUATION (flag 0x10) also widens the grid with the distance to the light:
// jitter += jitter x f4_LightPos.w (the spot shadow blur, +0x9C) x the lookup's w.
// USE_SHADOW_MASK (flag 0x400 with a first texture, 0x4B5060): the light's projected texture,
// sampled at the lookup's own UV with a bilinear clamp sampler (state 1, stage 9), multiplies the
// shadow by mask.r x 2 (neutral 0.5; PC cache blob 126650: avg x 0.5 x mask x 4 - 1, then the
// lerp by the fade). Only shadowed spots have it: it's part of the shadow term.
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

// PS_SunShadowConsts (c152, filled by 0x4B3BF0 from the sun's shadow buffer, 0x49DA40): the
// light-space rows, each cascade's scale and offset into the 512 x 2048 atlas (four 512² viewports
// stacked down it), the viewports' valid-area test and the jitter. f44_ToLightSpace takes the
// original's view-space position; these rows take the world position the lighting reconstructs
// (the same product, viewInv x the light's view, done on the CPU).
struct SunShadowConsts {
    float4 toLightSpace[3];  // x, y: the light's X and Z axes; z: its Y axis, 0..1 over the depth range
    float4 projScale[2];     // f4_ProjScale: (sx, sy) of viewports 1, 2 | 3, 4
    float4 vpOffset[2];      // f4_VPOffset
    float4 vpValidMad;       // f4_VPValidMad: xy scale, z offset of |uv - centre|; w the value past the last one
    float4 vpOffset12;       // f4_VPOffset12: -(viewport centre) of 1, 2
    float4 vpOffset34;
    float4 jittering1;       // f4_JitteringConst1
    float4 jittering2;       // f4_JitteringConst2
    uint4 viewports;         // x: getSunShadowNumViewports() (SUN_SHADOW_2 / 3_VIEWPORTS, else 4)
};

// ComputeSunLightPos2 / 3 / 4: the first viewport whose valid area holds the point (their test's
// value > 0), its atlas position (A), and the fade towards the last one's edge (FadeFar).
// ENABLE_CASCADED_VIEWPORT_FADE isn't in the cached variants, so B and FadeVP aren't used.
float2 sunLightPos(SunShadowConsts s, float3 lightPos, out float fadeFar) {
    const float4 p12 = lightPos.xyxy * s.projScale[0] + s.vpOffset[0];
    const float4 p34 = lightPos.xyxy * s.projScale[1] + s.vpOffset[1];
    float4 v12 = saturate(abs(p12 + s.vpOffset12) * s.vpValidMad.xyxy + s.vpValidMad.z);
    float4 v34 = saturate(abs(p34 + s.vpOffset34) * s.vpValidMad.xyxy + s.vpValidMad.z);
    v12.xy = v12.xz * v12.yw;
    v34.xy = v34.xz * v34.yw;
    fadeFar = 1.0;
    const uint n = s.viewports.x;
    if (n == 2) {
        // ComputeSunLightPos2: the second viewport whatever its test
        return scalarSelect(v12.x > 0.0, p12.xy, p12.zw);
    }
    if (n == 3) {
        // ComputeSunLightPos3: lightPos3 = (x, y) x f4_ProjScale[1].xy + f4_VPOffset[1].xy
        if (v12.x > 0.0) return p12.xy;
        if (v12.y > 0.0) return p12.zw;
        return p34.xy;
    }
    // ComputeSunLightPos4
    if (v12.x > 0.0) return p12.xy;
    if (v12.y > 0.0) return p12.zw;
    if (v34.x > 0.0) return p34.xy;
    fadeFar = v34.y;
    return p34.zw;
}

// f4_ComputeSunLightAmount with filtering medium (ps_Main_SunShadow_FilteringMediumDB, the only
// sun filter in the PC cache, without SUN_SHADOW_NEW_CASCADES or USE_VSM): f_ShadowFilteringMediumDB's
// four compared bilinear taps around the point, offset by f_ComputeJitteringLowSun, averaged, then
// lerp(f4_VPValidMad.w, shadow, FadeFar). The taps sample the whole atlas with the clamp sampler,
// as the original's sampler state 13 does.
float sunShadow(SunShadowConsts s, float3 worldPos, float2 pixel, Texture2D<float> map, SamplerComparisonState shadowSampler) {
    const float4 p = float4(worldPos, 1.0);
    const float3 lightPos = float3(dot(p, s.toLightSpace[0]), dot(p, s.toLightSpace[1]), dot(p, s.toLightSpace[2]));
    float fadeFar;
    const float2 uv = sunLightPos(s, lightPos, fadeFar);
    const float4 j = frac(pixel.xyxy * 0.5) * s.jittering1.xyxy + s.jittering2;  // f_ComputeJitteringLowSun
    float lit = map.SampleCmp(shadowSampler, uv + j.zw, lightPos.z);
    lit += map.SampleCmp(shadowSampler, uv + j.zy, lightPos.z);
    lit += map.SampleCmp(shadowSampler, uv + j.xw, lightPos.z);
    lit += map.SampleCmp(shadowSampler, uv + j.xy, lightPos.z);
    return lerp(s.vpValidMad.w, lit * 0.25, fadeFar);
}

#endif
