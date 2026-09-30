// postprocess/refraction_3DPass.fx tech_Refraction: the layers of class K3D_material_Refraction,
// drawn into the refraction post effect's perturbation texture (RefractionPerturbationTex,
// A8R8G8B8, cleared to (127, 127, 0, 0)/255 by 0x51EEB0). Each pixel gets the distortion map's
// xy, the mask times the vertex alpha, and the layer's intensity; postprocess_main.fx's PS_Main
// then shifts the frame's UV by (xy * 2 - 1) * z * w * 255/128 (postprocess_main.metal,
// docs/formats/postprocess.md, Refraction).
//
// Checked against the PC shader cache (refraction_3dpass.fx is file 43): vertex shaders 0 and
// USE_UV_TRANSFORM (with and without USE_RLI1 / USE_COMPRESSED_POS), and the one pixel shader
// (mask 0). USE_ANIMATED_TEXTURE, USE_ANIMATED_BLEND and USE_DISTO_ALPHA_CHANNEL_MASK have no
// compiled variant; they follow the shipped HLSL.

#include "include/CommonReg.h"

// VS_UVConst, VS_RefElement, PS_RefElement and the defines
struct RefractionUniforms {
    float4x4 model;
    float4x4 modelViewProj;  // VS_Object_param.m_matWorldViewProj (see DrawUniforms)
    float4 uvMat[4];    // VS_UVConst: mat_UV1 (c47, c48) the distortion map's UVs, mat_UV2 (c49, c50) the mask's
    float4 atlas;       // VS_RefElement.f4_AtlasParams: columns, 1 / columns, unused, speed x the global time
    float4 bumpParams;  // PS_RefElement.f4_BumpParams: x the intensity (+0x114)
    uint4 features;     // x: kRefraction* bits; y: 1 = USE_RLI1 (vertex colours)
};

constant uint kRefractionUvTransform = 1;      // USE_UV_TRANSFORM
constant uint kRefractionAnimatedTexture = 2;  // USE_ANIMATED_TEXTURE
constant uint kRefractionAnimatedBlend = 4;    // USE_ANIMATED_BLEND
constant uint kRefractionAlphaMask = 8;        // USE_DISTO_ALPHA_CHANNEL_MASK

// VSOUT_REFRACTION
struct RefractionOut {
    float4 position [[position, invariant]];  // ISOLATE (see CMakeLists.txt)
    float4 texcoords;  // xy the distortion map, zw the mask (with USE_ANIMATED_BLEND: the next frame's u, the blend)
    float alphaMul;    // the vertex alpha, 1 without vertex colours
};

// vs_Refraction
static RefractionOut refractionVertex(float3 position, float2 uv, float4 color, constant FrameUniforms& frame,
                                      constant RefractionUniforms& u) {
    RefractionOut out;
    out.position = u.modelViewProj * float4(position, 1.0);
    const uint f = u.features.x;
    if (f & kRefractionUvTransform) {  // ComputeSourceUV1 / 2: each row's x, y and w against (u, v, 1)
        const float3 src = float3(uv, 1.0);
        out.texcoords = float4(dot(src, u.uvMat[0].xyw), dot(src, u.uvMat[1].xyw), dot(src, u.uvMat[2].xyw),
                               dot(src, u.uvMat[3].xyw));
    } else {
        out.texcoords = uv.xyxy;
    }
    out.alphaMul = u.features.y ? color.a : 1.0;
    if (f & kRefractionAnimatedTexture) {  // the sheet's frame from the time; the blend replaces the mask's UVs
        const float t = u.atlas.w;
        out.texcoords.x = (out.texcoords.x + floor(t * u.atlas.x)) * u.atlas.y;
        if (f & kRefractionAnimatedBlend) {
            out.texcoords.z = out.texcoords.x + u.atlas.y;
            out.texcoords.w = fract(t * u.atlas.x);
        }
    }
    return out;
}

vertex RefractionOut vs_Refraction(VertexIn in [[stage_in]],
                                   constant FrameUniforms& frame [[buffer(1)]],
                                   constant RefractionUniforms& u [[buffer(2)]]) {
    return refractionVertex(in.position, in.uv0, in.color, frame, u);
}

// vs_Refraction for particle quads (rabbids/SfxMat.metal's ParticleVertexIn layout): already in the
// world, with vertex colours.
struct RefractionParticleIn {
    float3 position [[attribute(0)]];
    float2 uv       [[attribute(1)]];
    float4 color    [[attribute(4)]];  // bytes, normalised
};

vertex RefractionOut vs_Refraction_Particle(RefractionParticleIn in [[stage_in]],
                                            constant FrameUniforms& frame [[buffer(1)]],
                                            constant RefractionUniforms& u [[buffer(2)]]) {
    return refractionVertex(in.position, in.uv, in.color, frame, u);
}

// ps_Refraction: the mask's alpha (pixels under 0.001 are dropped), the distortion map's xy.
fragment float4 ps_Refraction(RefractionOut in [[stage_in]],
                              constant RefractionUniforms& u [[buffer(2)]],
                              texture2d<float> bump [[texture(0)]],  // samp_Bump
                              texture2d<float> mask [[texture(1)]],  // samp_Mask (Internal/White when off)
                              sampler s [[sampler(0)]]) {
    const uint f = u.features.x;
    float4 n;
    float m;
    if (f & kRefractionAlphaMask) {
        n = bump.sample(s, in.texcoords.xy);
        m = n.a;
    } else {
        m = mask.sample(s, in.texcoords.zw).a;
        if (m - 0.001 < 0.0) discard_fragment();
        n = bump.sample(s, in.texcoords.xy);
    }
    if (f & kRefractionAnimatedBlend) n = mix(n, bump.sample(s, in.texcoords.zy), in.texcoords.w);
    return float4(n.xy, m * in.alphaMul, u.bumpParams.x);
}
