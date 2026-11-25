// After core/textureProjection.fx: tech_TextureProjection_Deferred, a texture projector (the K3D
// projectors, K3D/texture_projector.h) painted into the G-buffer's albedo and light parameters
// after the CrackDirt decals (the pass 0x4BD490, Render/Metal/texture_projection.mm;
// docs/gameplay/gore.md 6.3). PS_TextureProjection_Deferred as the PC shader cache holds it, with
// USE_NORMAL_ATTENUATION (always) and without USE_LIGHT_ATTENUATION (no projector of the game has
// a spot light):
//     the pixel's position from the G-buffer's depth, (u, v, w) in the projector's box
//     a = tex(u, v).a × (saturate(|w| × −k + k) × saturate(1.5 N·dir) × alpha)
//     albedo       = lerp(albedo, tex.rgb / BIAS_ALBEDO, a)    (the blend: SrcAlpha / InvSrcAlpha, RGB)
//     light params = lerp(params, f4_LightParam, a)
// The game works in view space (mat_viewToTexture = the inverse view × the projector's world to
// texture, f4_ProjDirection = −Z in view space); here in world space, the same values.

#include "include/CommonReg.hlsli"
#include "include/ReadGBuffer.hlsli"

cbuffer TextureProjectionUniforms : SHADER_CBUFFER(2) {
    float4x4 worldToTexture;  // the projector's +0x9C (0x522920), a column vector times it
    float4 rect;              // the box's screen rectangle (0x522D80): left, top, right, bottom in 0..1
    float4 alphaParams;       // f4_AlphaParams: alpha, −k, k (k = 1 / clamp(fade fraction, 0.01, 1))
    float4 projDirection;     // f4_ProjDirection: −Z, in world space here
    float4 lightParam;        // f4_LightParam: (+0x100, +0x104 × 0.01, +0x108) = (0, 0.4, 0)
};

Texture2D<float> depthTex : SHADER_TEXTURE(0);
Texture2D<float4> normalTex : SHADER_TEXTURE(1);
Texture2D<float4> projected : SHADER_TEXTURE(2);
SamplerState samp : SHADER_SAMPLER(0);

// VS_TextureProjection: the quad over the box's screen rectangle (0x4C30F0's, ComputePosUV2D); the
// pixel stage reads the position from the depth instead of its f3_PosFactor
void VS_TextureProjection(uint vid : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD0) {
    const float2 c = float2(vid & 1, vid >> 1);
    uv = lerp(rect.xy, rect.zw, c);
    position = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
}

// textureProj_ps_Output
struct TextureProjectionOut {
    float4 albedo : SV_Target0;       // the G-buffer's albedo (RT0 here, the game's RT2: 0x4BD580)
    float4 lightParams : SV_Target1;  // its light parameters
};

TextureProjectionOut PS_TextureProjection_Deferred(float4 position : SV_Position, float2 uv : TEXCOORD0) {
    const uint2 px = uint2(position.xy);
    const float depth = depthTex.Load(int3(px, 0));
    const float2 ndcXY = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float4 wp = mul(frame.invViewProj, float4(ndcXY, depth, 1.0));
    const float3 worldPos = wp.xyz / wp.w;
    // Only the pixels the stencil passes (depth-stencil state 5: bits 0x80, the G-buffer's mark,
    // and 0x02, inside the volume) get here
    const float4 t = mul(worldToTexture, float4(worldPos, 1.0));
    const float4 tex = projected.Sample(samp, t.xy);
    const float3 n = normalTex.Load(int3(px, 0)).xyz;  // GBufferNormalAndZRead's, as it's held (not normalised)
    const float angularFade = saturate(dot(n, projDirection.xyz) * 1.5);  // USE_NORMAL_ATTENUATION
    const float distFade = saturate(abs(t.z) * alphaParams.y + alphaParams.z);
    const float a = tex.a * (distFade * angularFade * alphaParams.x);
    TextureProjectionOut result;
    result.albedo = float4(tex.rgb / kBiasAlbedoFactor, a);
    result.lightParams = float4(lightParam.xyz, a);
    return result;
}
