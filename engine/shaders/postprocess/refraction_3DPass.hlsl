// postprocess/refraction_3DPass.fx tech_Refraction: the layers of class K3D_material_Refraction,
// drawn into the refraction post effect's perturbation texture (RefractionPerturbationTex,
// A8R8G8B8, cleared to (127, 127, 0, 0)/255 by 0x51EEB0). Each pixel gets the distortion map's
// xy, the mask times the vertex alpha, and the layer's intensity; postprocess_main.fx's PS_Main
// then shifts the frame's UV by (xy * 2 - 1) * z * w * 255/128 (postprocess_main.hlsl,
// docs/formats/postprocess.md, Refraction).
//
// Checked against the PC shader cache (refraction_3dpass.fx is file 43): vertex shaders 0 and
// USE_UV_TRANSFORM (with and without USE_RLI1 / USE_COMPRESSED_POS), and the one pixel shader
// (mask 0). USE_ANIMATED_TEXTURE, USE_ANIMATED_BLEND and USE_DISTO_ALPHA_CHANNEL_MASK have no
// compiled variant; they follow the shipped HLSL.

#include "include/CommonReg.hlsli"

// VS_UVConst, VS_RefElement, PS_RefElement and the defines
struct RefractionUniforms {
    float4x4 model;
    float4x4 modelViewProj;  // VS_Object_param.m_matWorldViewProj (see DrawUniforms)
    float4 uvMat[4];    // VS_UVConst: mat_UV1 (c47, c48) the distortion map's UVs, mat_UV2 (c49, c50) the mask's
    float4 atlas;       // VS_RefElement.f4_AtlasParams: columns, 1 / columns, unused, speed x the global time
    float4 bumpParams;  // PS_RefElement.f4_BumpParams: x the intensity (+0x114)
    uint4 features;     // x: kRefraction* bits; y: 1 = USE_RLI1 (vertex colours)
};

ConstantBuffer<RefractionUniforms> u : SHADER_CBUFFER(2);

static const uint kRefractionUvTransform = 1;      // USE_UV_TRANSFORM
static const uint kRefractionAnimatedTexture = 2;  // USE_ANIMATED_TEXTURE
static const uint kRefractionAnimatedBlend = 4;    // USE_ANIMATED_BLEND
static const uint kRefractionAlphaMask = 8;        // USE_DISTO_ALPHA_CHANNEL_MASK

// VSOUT_REFRACTION
struct RefractionOut {
    float4 position : SV_Position;  // ISOLATE (every vertex stage's position is invariant: zd_spirv_to_msl)
    float4 texcoords : TEXCOORD0;   // xy the distortion map, zw the mask (with USE_ANIMATED_BLEND: the next frame's u, the blend)
    float alphaMul : TEXCOORD1;     // the vertex alpha, 1 without vertex colours
};

// vs_Refraction
RefractionOut refractionVertex(float3 position, float2 uv, float4 color) {
    RefractionOut result;
    result.position = mul(u.modelViewProj, float4(position, 1.0));
    const uint f = u.features.x;
    if (f & kRefractionUvTransform) {  // ComputeSourceUV1 / 2: each row's x, y and w against (u, v, 1)
        const float3 src = float3(uv, 1.0);
        result.texcoords = float4(dot(src, u.uvMat[0].xyw), dot(src, u.uvMat[1].xyw), dot(src, u.uvMat[2].xyw),
                                  dot(src, u.uvMat[3].xyw));
    } else {
        result.texcoords = uv.xyxy;
    }
    result.alphaMul = u.features.y != 0 ? color.a : 1.0;
    if (f & kRefractionAnimatedTexture) {  // the sheet's frame from the time; the blend replaces the mask's UVs
        const float t = u.atlas.w;
        result.texcoords.x = (result.texcoords.x + floor(t * u.atlas.x)) * u.atlas.y;
        if (f & kRefractionAnimatedBlend) {
            result.texcoords.z = result.texcoords.x + u.atlas.y;
            result.texcoords.w = frac(t * u.atlas.x);
        }
    }
    return result;
}

RefractionOut vs_Refraction(VertexIn input) {
    return refractionVertex(input.position, input.uv0, input.color);
}

// vs_Refraction for particle quads (rabbids/SfxMat.metal's ParticleVertexIn layout): already in the
// world, with vertex colours.
struct RefractionParticleIn {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float2 uv : TEXCOORD0;
    [[vk::location(4)]] float4 color : COLOR0;  // bytes, normalised
};

RefractionOut vs_Refraction_Particle(RefractionParticleIn input) {
    return refractionVertex(input.position, input.uv, input.color);
}

Texture2D<float4> bump : SHADER_TEXTURE(0);  // samp_Bump
Texture2D<float4> mask : SHADER_TEXTURE(1);  // samp_Mask (Internal/White when off)
SamplerState samp : SHADER_SAMPLER(0);

// ps_Refraction: the mask's alpha (pixels under 0.001 are dropped), the distortion map's xy.
float4 ps_Refraction(RefractionOut input) : SV_Target0 {
    const uint f = u.features.x;
    float4 n;
    float m;
    if (f & kRefractionAlphaMask) {
        n = bump.Sample(samp, input.texcoords.xy);
        m = n.a;
    } else {
        m = mask.Sample(samp, input.texcoords.zw).a;
        if (m - 0.001 < 0.0) discard;
        n = bump.Sample(samp, input.texcoords.xy);
    }
    if (f & kRefractionAnimatedBlend) n = lerp(n, bump.Sample(samp, input.texcoords.zy), input.texcoords.w);
    return float4(n.xy, m * input.alphaMul, u.bumpParams.x);
}
