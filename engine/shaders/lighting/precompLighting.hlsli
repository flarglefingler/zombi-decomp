// After lighting/precompLighting.h (precompLighting.fxh): the precomputed lighting a BasicRabbids draw writes to the
// G-buffer. The lightmap's sampler (stage 9) is clamp on U and V, bilinear with the nearest mip (state key code 4,
// 0x5BDA90; the Metal header has the trace). HLSL has no inline sampler: the line above the declaration is the
// sampler's state, which the build bakes into the shader (zd_spirv_to_msl, Host/Tools/SpirvToMsl) and a later
// backend makes a static sampler of.
#ifndef ZD_PRECOMP_LIGHTING_HLSLI
#define ZD_PRECOMP_LIGHTING_HLSLI

#include "include/CommonReg.hlsli"
#include "postprocess/hdr.hlsli"

//zd:sampler s14 filter=linear mip=nearest address=clamp_to_edge
SamplerState kLightmapSampler : SHADER_SAMPLER(14);

// The RNM lightmaps' sampler (stages 9 to 11, state mgr+0x1438): the same bilinear filter, but D3D's border addressing
// (address code 4) with the colour 0: a lookup outside 0..1 reads transparent black instead of the edge texel.
//zd:sampler s15 filter=linear mip=nearest address=clamp_to_zero
SamplerState kRnmLightmapSampler : SHADER_SAMPLER(15);

// precompLighting.fxh, USE_RNM: the three lightmaps hold the light that arrives along three tangent-space directions
// (the radiosity normal mapping basis), which the pixel's tangent-space normal weighs. In real units, before the
// self-illumination. The weights and the sum are in the order the compiled blobs run them (the Metal header has the trace).
static const float3 kRnmBasis1 = float3(0.8165, 0.0, 0.577);
static const float3 kRnmBasis2 = float3(-0.408, -0.707, 0.577);
static const float3 kRnmBasis3 = float3(-0.408, 0.707, 0.577);

float3 rnmLightmap(float2 uv2, float3 normalMap, Texture2D<float4> rnm1, Texture2D<float4> rnm2, Texture2D<float4> rnm3) {
    const float3 n = normalMap;
    const float w1 = n.x * kRnmBasis1.x + n.z * kRnmBasis1.z;
    const float w2 = (n.x * kRnmBasis2.x + n.y * kRnmBasis2.y) + n.z * kRnmBasis2.z;
    const float w3 = (n.x * kRnmBasis3.x + n.z * kRnmBasis3.z) + n.y * kRnmBasis3.y;
    float3 sum = w2 * rnm2.Sample(kRnmLightmapSampler, uv2).rgb;
    sum = w1 * rnm1.Sample(kRnmLightmapSampler, uv2).rgb + sum;
    sum = w3 * rnm3.Sample(kRnmLightmapSampler, uv2).rgb + sum;
    return sum * draw.lmScale.rgb + draw.lmOffset.rgb;
}

// GetPrecompLightingAndShadow, in real units.
float3 precompLighting(float2 uv1, float3 n, float ao, float3 selfIllum, Texture2D<float4> lightmap) {
    float3 precomp = 0.0;
    if (draw.lmScale.w > 0.0) {
        float4 lm = lightmap.Sample(kLightmapSampler, uv1);
        precomp = lm.rgb * draw.lmScale.rgb + draw.lmOffset.rgb;  // lightmaps include the ambient term
    } else {
        if (draw.params.x > 0.0) {
            precomp = draw.sh[0].rgb + n.x * draw.sh[1].rgb + n.y * draw.sh[2].rgb + n.z * draw.sh[3].rgb;
            precomp = saturate(precomp);
        }
        precomp += frame.ambient.rgb / kMaxRgb10a2Range;
        precomp *= ao;
    }
    precomp += selfIllum;
    return precomp * kMaxRgb10a2Range;
}

#endif
