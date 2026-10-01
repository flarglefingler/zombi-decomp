// After core/textureProjection.fx: tech_TextureProjection_Deferred, a texture projector (the K3D
// projectors, k3d/texture_projector.h) painted into the G-buffer's albedo and light parameters
// after the CrackDirt decals (the pass 0x4BD490, render/metal/texture_projection.mm;
// docs/gameplay/gore.md 6.3). PS_TextureProjection_Deferred as the PC shader cache holds it, with
// USE_NORMAL_ATTENUATION (always) and without USE_LIGHT_ATTENUATION (no projector of the game has
// a spot light):
//     the pixel's position from the G-buffer's depth, (u, v, w) in the projector's box
//     a = tex(u, v).a × (saturate(|w| × −k + k) × saturate(1.5 N·dir) × alpha)
//     albedo       = lerp(albedo, tex.rgb / BIAS_ALBEDO, a)    (the blend: SrcAlpha / InvSrcAlpha, RGB)
//     light params = lerp(params, f4_LightParam, a)
// The game works in view space (mat_viewToTexture = the inverse view × the projector's world to
// texture, f4_ProjDirection = −Z in view space); here in world space, the same values.

#include "include/CommonReg.h"
#include "include/ReadGBuffer.h"

struct TextureProjectionUniforms {
    float4x4 worldToTexture;  // the projector's +0x9C (0x522920), a column vector times it
    float4 rect;              // the box's screen rectangle (0x522D80): left, top, right, bottom in 0..1
    float4 alphaParams;       // f4_AlphaParams: alpha, −k, k (k = 1 / clamp(fade fraction, 0.01, 1))
    float4 projDirection;     // f4_ProjDirection: −Z, in world space here
    float4 lightParam;        // f4_LightParam: (+0x100, +0x104 × 0.01, +0x108) = (0, 0.4, 0)
    float4 volumeCentre;      // the stencil volume (0x5230C0): its centre,
    float4 volumeAxes[3];     // its axes (xyz) and half extents × 1.05 (w)
};

// VS_TextureProjection: the quad over the box's screen rectangle (0x4C30F0's, ComputePosUV2D); the
// pixel stage reads the position from the depth instead of its f3_PosFactor
vertex QuadOut VS_TextureProjection(uint vid [[vertex_id]], constant TextureProjectionUniforms& p [[buffer(2)]]) {
    const float2 c = float2(vid & 1, vid >> 1);
    const float2 uv = mix(p.rect.xy, p.rect.zw, c);
    QuadOut out;
    out.position = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    out.uv = uv;
    return out;
}

// textureProj_ps_Output
struct TextureProjectionOut {
    float4 albedo      [[color(0)]];  // the G-buffer's albedo (RT0 here, the game's RT2: 0x4BD580)
    float4 lightParams [[color(1)]];  // its light parameters
};

fragment TextureProjectionOut PS_TextureProjection_Deferred(QuadOut in [[stage_in]],
                                                            constant FrameUniforms& frame [[buffer(1)]],
                                                            constant TextureProjectionUniforms& p [[buffer(2)]],
                                                            depth2d<float> depthTex [[texture(0)]],
                                                            texture2d<float> normalTex [[texture(1)]],
                                                            texture2d<float> projected [[texture(2)]],
                                                            sampler samp [[sampler(0)]]) {
    const uint2 px = uint2(in.position.xy);
    const float depth = depthTex.read(px);
    const float2 ndcXY = float2(in.uv.x * 2.0 - 1.0, 1.0 - in.uv.y * 2.0);
    const float4 wp = frame.invViewProj * float4(ndcXY, depth, 1.0);
    const float3 worldPos = wp.xyz / wp.w;
    // [I] The stencil volume (the box × 1.05 drawn into the stencil as the lights' volumes are,
    // then depth-stencil state 5, read mask 0x82): the pixels whose surface lies inside it
    const float3 d = worldPos - p.volumeCentre.xyz;
    for (uint i = 0; i < 3; i++)
        if (abs(dot(d, p.volumeAxes[i].xyz)) > p.volumeAxes[i].w) discard_fragment();
    const float4 t = p.worldToTexture * float4(worldPos, 1.0);
    const float4 tex = projected.sample(samp, t.xy);
    const float3 n = normalTex.read(px).xyz;  // GBufferNormalAndZRead's, as it's held (not normalised)
    const float angularFade = saturate(dot(n, p.projDirection.xyz) * 1.5);  // USE_NORMAL_ATTENUATION
    const float distFade = saturate(abs(t.z) * p.alphaParams.y + p.alphaParams.z);
    const float a = tex.a * (distFade * angularFade * p.alphaParams.x);
    TextureProjectionOut out;
    out.albedo = float4(tex.rgb / kBiasAlbedoFactor, a);
    out.lightParams = float4(p.lightParam.xyz, a);
    return out;
}
