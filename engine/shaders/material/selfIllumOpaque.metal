// material/selfIllumOpaque.fx, tech_RenderSelfIllum (file 29, technique 0).
// The guard-room screen uses its plain UV variant and no mask; the mask and
// opacity branches are retained for the other shipped SelfIllum layers.
#include "include/CommonReg.h"

struct SelfIllumOut {
    float4 position [[position, invariant]];
    float2 uv;
};

vertex SelfIllumOut VS_RenderSelfIllum(VertexIn in [[stage_in]],
                                      constant DrawUniforms& draw [[buffer(2)]]) {
    SelfIllumOut out;
    out.position = draw.modelViewProj * float4(in.position, 1.0);
    out.uv = in.uv0 * draw.uvScale.xy;
    return out;
}

fragment float4 PS_RenderSelfIllum(SelfIllumOut in [[stage_in]],
                                   constant DrawUniforms& draw [[buffer(2)]],
                                   texture2d<float> diffuse [[texture(0)]],
                                   texture2d<float> mask [[texture(1)]],
                                   sampler samp [[sampler(0)]]) {
    float4 color = diffuse.sample(samp, in.uv);
    if (draw.features.w && color.a < draw.params.y) discard_fragment();
    color *= draw.diffuseMultiplier;
    if (draw.features.z) color *= mask.sample(samp, in.uv) * draw.decalDiffuse;
    // The HDR target holds scene colour before PackColor, as in the other forward passes.
    return color;
}
