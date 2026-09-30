// lighting/shadowMap.fx: depth only, for the spot lights' shadow maps.

#include "include/common.h"

// Depth only, for shadow maps.
vertex float4 vs_shadow(VertexIn in [[stage_in]],
                        constant float4x4& lightViewProj [[buffer(1)]],
                        constant DrawUniforms& draw [[buffer(2)]]) {
    return lightViewProj * (draw.model * float4(in.position, 1.0));
}

// USE_MASK: alpha-tested casters clip like their G-buffer draw (diffuse x f4_Diffuse1Multiplier
// against f4_AlphaThreshold).
struct ShadowMaskOut {
    float4 position [[position]];
    float2 uv0;
};

vertex ShadowMaskOut vs_shadow_mask(VertexIn in [[stage_in]],
                                    constant float4x4& lightViewProj [[buffer(1)]],
                                    constant DrawUniforms& draw [[buffer(2)]]) {
    ShadowMaskOut out;
    out.position = lightViewProj * (draw.model * float4(in.position, 1.0));
    out.uv0 = in.uv0;
    return out;
}

fragment void fs_shadow_mask(ShadowMaskOut in [[stage_in]],
                             constant DrawUniforms& draw [[buffer(2)]],
                             texture2d<float> diffuse [[texture(0)]],
                             sampler samp [[sampler(0)]]) {
    if (diffuse.sample(samp, in.uv0).a * draw.diffuseMultiplier.a < draw.params.y) discard_fragment();
}
