// material/selfIllumOpaque.fx, tech_RenderSelfIllum (file 29, technique 0).
// The guard-room screen uses its plain UV variant and no mask; the mask and
// opacity branches are retained for the other shipped SelfIllum layers.
#include "include/CommonReg.hlsli"

Texture2D<float4> diffuseTex : SHADER_TEXTURE(0);
Texture2D<float4> maskTex : SHADER_TEXTURE(1);
SamplerState samp : SHADER_SAMPLER(0);

struct SelfIllumOut {
    float4 position : SV_Position;  // ISOLATE (every vertex stage's position is invariant: zd_spirv_to_msl)
    float2 uv : TEXCOORD0;
};

SelfIllumOut VS_RenderSelfIllum(VertexIn input) {
    SelfIllumOut result;
    result.position = mul(draw.modelViewProj, float4(input.position, 1.0));
    result.uv = input.uv0 * draw.uvScale.xy;
    return result;
}

float4 PS_RenderSelfIllum(SelfIllumOut input) : SV_Target0 {
    float4 color = diffuseTex.Sample(samp, input.uv);
    if (draw.features.w && color.a < draw.params.y) discard;
    color *= draw.diffuseMultiplier;
    if (draw.features.z) color *= maskTex.Sample(samp, input.uv) * draw.decalDiffuse;
    // The HDR target holds scene colour before PackColor, as in the other forward passes.
    return color;
}
