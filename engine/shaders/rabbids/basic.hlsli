// After rabbids/basic.h: the parts of rabbids/basic.fx that the files drawn through its G-buffer vertex stage
// (GM_vs_Main) share: material/crackDirt.hlsl's decals and editor/picking_Rendering.hlsl, besides rabbids/basic.hlsl itself.
// The game's basic.fxh is empty: each .fx has its own copy of these. The vertex stage and these pixel stages are in
// different libraries, so they agree on the interface by the one struct below (its members' order gives the locations).
#ifndef ZD_BASIC_HLSLI
#define ZD_BASIC_HLSLI

#include "include/CommonReg.hlsli"

// GM_vs_Output
struct GBufferVertexOut {
    float4 position : SV_Position;  // ISOLATE (every vertex stage's position is invariant: zd_spirv_to_msl)
    float3 worldPos : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float3 tangent : TEXCOORD2;
    float3 binormal : TEXCOORD3;
    float2 uv0 : TEXCOORD4;
    float2 uv1 : TEXCOORD5;
    float4 color : TEXCOORD6;  // vertex colour 0, raw
    float fade : TEXCOORD7;    // crackDirt.fx z fade, before saturate
};

// convertNormalMap (system.fxh): the tangent-space normal a map texel holds (mode 1 RGB, 2 BC5: USE_NORMALMAP_BC5).
float3 convertNormalMap(float4 texel, uint mode) {
    float3 m;
    if (mode == 2) {  // USE_NORMALMAP_BC5
        m.xy = texel.xy * 2.0 - 1.0;
        m.z = sqrt(max(1.0 + dot(m.xy, -m.xy), 0.0));
    } else {
        m = texel.xyz * 2.0 - 1.0;
    }
    return m;
}

// convertNormalMap then GetWorldSpaceNormal (basic.fx).
float3 mappedNormal(GBufferVertexOut input, Texture2D<float4> normalMap, SamplerState normalSampler) {
    float3 n = normalize(input.normal);
    if (draw.features.w == 0) return n;
    const float3 m = convertNormalMap(normalMap.Sample(normalSampler, input.uv0), draw.features.w);
    return normalize(m.x * normalize(input.tangent) + m.y * normalize(input.binormal) + m.z * n);
}

#endif
