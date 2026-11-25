// After material/crackDirt.fx: decals blended into the G-buffer after the opaque draws.

#include "include/CommonReg.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "rabbids/basic.hlsli"

Texture2D<float4> diffuseTex : SHADER_TEXTURE(0);
Texture2D<float4> specularTex : SHADER_TEXTURE(2);
Texture2D<float4> normalMapTex : SHADER_TEXTURE(4);
SamplerState samp : SHADER_SAMPLER(0);

// ps_CrackDirt_GBufferMonoPass: a decal blended into the G-buffer after the opaque draws
// (tech_CrackDirt_GM; its vs_GM_CrackDirt is rabbids/basic.hlsl's GM_vs_Main, which computes
// the decal's z fade). It leaves the precomputed lighting alone, so it takes the lighting of the
// surface under it. Which targets it writes and how it blends are pipeline state (see the
// renderer): alpha blend, additive, or multiply for UNBIAS_ALBEDO.
// PostGBuffer_ps_Output
struct DecalOut {
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 lightParams : SV_Target3;
};

// HLSL smoothstep, including equal edges (a step).
float hlslSmoothstep(float a, float b, float x) {
    float t = a != b ? saturate((x - a) / (b - a)) : (x > a ? 1.0 : 0.0);
    return t * t * (3.0 - 2.0 * t);
}

DecalOut ps_CrackDirt_GBufferMonoPass(GBufferVertexOut input) {
    if (input.worldPos.z > frame.debug.x) discard;
    float4 color = float4(1.0, 1.0, 1.0, 1.0);
    if (draw.features2.x & 1) color = input.color * (255.0 / 128.0);
    float blend = draw.decalAlpha.w * color.a * saturate(input.fade);
    float3 albedo = 0.0;
    if (draw.features2.y & 1) {
        float4 tex = diffuseTex.Sample(samp, input.uv0);
        if (draw.features2.w && tex.a > 0.0) tex.rgb /= tex.a;  // DXT1_DIFFUSE
        albedo = tex.rgb * draw.decalDiffuse.rgb * color.rgb;
        blend *= tex.a;
    }
    // USE_MASK and USE_NOISE: no shipped material has those textures.
    blend = hlslSmoothstep(draw.decalSpecular.y, draw.decalSpecular.z, blend);
    float3 lightParams = 0.0;
    if (draw.features2.y & 2) lightParams = blend * specularTex.Sample(samp, input.uv0).rgb;
    if (draw.features2.z) albedo *= kBiasAlbedoFactor;  // UNBIAS_ALBEDO

    DecalOut result;
    result.albedo = float4(albedo / kBiasAlbedoFactor, blend);
    result.normal = float4(mappedNormal(input, normalMapTex, samp), blend);
    result.lightParams = float4(lightParams, blend);
    return result;
}
