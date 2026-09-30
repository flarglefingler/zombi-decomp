// The parts of rabbids/basic.fx that the files drawn through its G-buffer vertex stage
// (GM_vs_Main) share: material/crackDirt.metal's decals and editor/picking_Rendering.metal. The
// game's basic.fxh is empty: each .fx has its own copy of these.
#pragma once

#include "include/CommonReg.h"

// GM_vs_Output
struct GBufferVertexOut {
    float4 position [[position, invariant]];  // ISOLATE (see CMakeLists.txt)
    float3 worldPos;
    float3 normal;
    float3 tangent;
    float3 binormal;
    float2 uv0;
    float2 uv1;
    float4 color;  // vertex colour 0, raw
    float fade;    // crackDirt.fx z fade, before saturate
};

// convertNormalMap (system.fxh) then GetWorldSpaceNormal (basic.fx).
static inline float3 mappedNormal(constant DrawUniforms& draw, GBufferVertexOut in, texture2d<float> normalMap, sampler samp) {
    float3 n = normalize(in.normal);
    if (draw.features.w == 0) return n;
    float4 texel = normalMap.sample(samp, in.uv0);
    float3 m;
    if (draw.features.w == 2) {  // USE_NORMALMAP_BC5
        m.xy = texel.xy * 2.0 - 1.0;
        m.z = sqrt(max(1.0 + dot(m.xy, -m.xy), 0.0));
    } else {
        m = texel.xyz * 2.0 - 1.0;
    }
    return normalize(m.x * normalize(in.tangent) + m.y * normalize(in.binormal) + m.z * n);
}
