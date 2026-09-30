// After material/crackDirt.fx: decals blended into the G-buffer after the opaque draws.

#include "include/CommonReg.h"
#include "include/ReadGBuffer.h"
#include "rabbids/basic.h"

// ps_CrackDirt_GBufferMonoPass: a decal blended into the G-buffer after the opaque draws
// (tech_CrackDirt_GM; its vs_GM_CrackDirt is rabbids/basic.metal's GM_vs_Main, which computes
// the decal's z fade). It leaves the precomputed lighting alone, so it takes the lighting of the
// surface under it. Which targets it writes and how it blends are pipeline state (see the
// renderer): alpha blend, additive, or multiply for UNBIAS_ALBEDO.
// PostGBuffer_ps_Output
struct DecalOut {
    float4 albedo      [[color(0)]];
    float4 normal      [[color(1)]];
    float4 lightParams [[color(3)]];
};

// HLSL smoothstep, including equal edges (a step).
static float hlslSmoothstep(float a, float b, float x) {
    float t = a != b ? saturate((x - a) / (b - a)) : (x > a ? 1.0 : 0.0);
    return t * t * (3.0 - 2.0 * t);
}

fragment DecalOut ps_CrackDirt_GBufferMonoPass(GBufferVertexOut in [[stage_in]],
                                               constant FrameUniforms& frame [[buffer(1)]],
                                               constant DrawUniforms& draw [[buffer(2)]],
                                               texture2d<float> diffuse [[texture(0)]],
                                               texture2d<float> specular [[texture(2)]],
                                               texture2d<float> normalMap [[texture(4)]],
                                               sampler samp [[sampler(0)]]) {
    if (in.worldPos.z > frame.debug.x) discard_fragment();
    float4 color = (draw.features2.x & 1) ? in.color * (255.0 / 128.0) : float4(1.0);
    float blend = draw.decalAlpha.w * color.a * saturate(in.fade);
    float3 albedo = 0.0;
    if (draw.features2.y & 1) {
        float4 tex = diffuse.sample(samp, in.uv0);
        if (draw.features2.w && tex.a > 0.0) tex.rgb /= tex.a;  // DXT1_DIFFUSE
        albedo = tex.rgb * draw.decalDiffuse.rgb * color.rgb;
        blend *= tex.a;
    }
    // USE_MASK and USE_NOISE: no shipped material has those textures.
    blend = hlslSmoothstep(draw.decalSpecular.y, draw.decalSpecular.z, blend);
    float3 lightParams = (draw.features2.y & 2) ? blend * specular.sample(samp, in.uv0).rgb : 0.0;
    if (draw.features2.z) albedo *= kBiasAlbedoFactor;  // UNBIAS_ALBEDO

    DecalOut out;
    out.albedo = float4(albedo / kBiasAlbedoFactor, blend);
    out.normal = float4(mappedNormal(draw, in, normalMap, samp), blend);
    out.lightParams = float4(lightParams, blend);
    return out;
}
