// lighting/shadowMap.fx: depth only, for the spot lights' shadow maps.

#include "include/common.h"

struct ShadowUniforms {
    float4x4 lightViewProj;
    float4 light;  // xyz: the light's position, w: how far casters move away from it, relative
};

// vs_Main_ShadowMapDB's perspective bias: the caster moves away from the light by a fraction of its
// distance to it (VS_Shadow_ElemConst.x, the camera term left out; see renderShadowMaps).
static float4 shadowPosition(float3 position, constant ShadowUniforms& u, constant DrawUniforms& draw) {
    float3 world = (draw.model * float4(position, 1.0)).xyz;
    world += (world - u.light.xyz) * u.light.w;
    return u.lightViewProj * float4(world, 1.0);
}

// Depth only, for shadow maps.
vertex float4 vs_shadow(VertexIn in [[stage_in]],
                        constant ShadowUniforms& u [[buffer(1)]],
                        constant DrawUniforms& draw [[buffer(2)]]) {
    return shadowPosition(in.position, u, draw);
}

// USE_MASK: alpha-tested casters clip like their G-buffer draw (diffuse x f4_Diffuse1Multiplier
// against f4_AlphaThreshold).
struct ShadowMaskOut {
    float4 position [[position]];
    float2 uv0;
};

vertex ShadowMaskOut vs_shadow_mask(VertexIn in [[stage_in]],
                                    constant ShadowUniforms& u [[buffer(1)]],
                                    constant DrawUniforms& draw [[buffer(2)]]) {
    ShadowMaskOut out;
    out.position = shadowPosition(in.position, u, draw);
    out.uv0 = in.uv0;
    return out;
}

fragment void fs_shadow_mask(ShadowMaskOut in [[stage_in]],
                             constant DrawUniforms& draw [[buffer(2)]],
                             texture2d<float> diffuse [[texture(0)]],
                             sampler samp [[sampler(0)]]) {
    if (diffuse.sample(samp, in.uv0).a * draw.diffuseMultiplier.a < draw.params.y) discard_fragment();
}
