// After lighting/precompLighting.fxh: the precomputed lighting a BasicRabbids draw writes to the
// G-buffer (or lights itself with, forward): its lightmap, or SH and the ambient.
//
// HLSL has no inline sampler: the line above a sampler's declaration is its state (`//zd:sampler`), which the build bakes
// into the shader (zd_spirv_to_msl, Host/Tools/SpirvToMsl) and a later backend makes a static sampler of.
#ifndef ZD_PRECOMP_LIGHTING_HLSLI
#define ZD_PRECOMP_LIGHTING_HLSLI

#include "include/CommonReg.hlsli"
#include "postprocess/hdr.hlsli"

// The lightmap's sampler (stage 9): every instance binds its lightmap with the manager's sampler
// state at +0x141C (`0x5297C0`: `0x5ADFC0(9, lightmap, mgr+0x141C)`, built by `0x4823C0`), whose
// addressing is clamp on U, V and W (state key {filter 4, 0, 0, 0}; address code 0 is D3D clamp,
// `0x5BDA90`), not the wrap its `.tex` carries (every `_LM.tex` says wrap). A lookup outside the
// lightmap's 0..1 (a SplashRabbids layer reads it at its diffuse UVs, known-bugs.md #10) takes the
// edge texel. The filter is the state key's own, code 4: bilinear with the nearest mip and no anisotropy (`0x5BDA90`:
// mag and min linear, mip point).
//zd:sampler s14 filter=linear mip=nearest address=clamp_to_edge
SamplerState kLightmapSampler : SHADER_SAMPLER(14);

// The RNM lightmaps' sampler (stages 9 to 11, state `mgr+0x1438`, `0x4823C0`): the state key {filter 4, address 4, 4, 4,
// border colour 0}, i.e. bilinear with the nearest mip like the plain one's, but D3D's border addressing
// (`0x5BDA90`: address code 4 is D3DTADDRESS_BORDER) with the colour 0: a lookup outside 0..1 reads transparent black
// instead of the edge texel. The filter is the same code 4, as above.
//zd:sampler s15 filter=linear mip=nearest address=clamp_to_zero
SamplerState kRnmLightmapSampler : SHADER_SAMPLER(15);

// precompLighting.fxh, USE_RNM: the three lightmaps hold the light that arrives along three tangent-space directions
// (the radiosity normal mapping basis), which the pixel's tangent-space normal (convertNormalMap's, (0, 0, 1) without
// a normal map) weighs. The PC cache's ps_3_0 blobs for the ten USE_RNM variants of basic.fx do exactly this
// (`dp3` with (0.8165, 0, 0.577), (-0.408, -0.707, 0.577), (-0.408, 0.707, 0.577), no clamp), then multiply by
// PS_LMScale and add PS_LMOffset like the plain lightmap. In real units, before the self-illumination.
static const float3 kRnmBasis1 = float3(0.8165, 0.0, 0.577);
static const float3 kRnmBasis2 = float3(-0.408, -0.707, 0.577);
static const float3 kRnmBasis3 = float3(-0.408, 0.707, 0.577);

float3 rnmLightmap(float2 uv2, float3 normalMap, Texture2D<float4> rnm1, Texture2D<float4> rnm2, Texture2D<float4> rnm3) {
    // The weights and the sum in the order the compiled blobs run them (dp2add, dp3, dp3, then mul, mad, mad), which
    // tools/check_rnm_lightmap.py reproduces on the CPU bit for bit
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
