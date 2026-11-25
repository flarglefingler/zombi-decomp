// After include/OpGeom.fxh (whose header names it Skinning.fxh): a skinned vertex's position, normal and tangent through
// the blend of its bones' matrices (USE_GEOM1, the PC's texture path).
//
// The game reads the palette from a texture (Sampler_TexAnim, tfetchBoneVector: three float4 per
// bone at 3 x its index); here it's a buffer with the same layout: per skin bone, the rows of its
// (inverse bind x owner) matrix transposed (K3D/Visual/Skin.h, 0x5199A0), so a position is
// (dot(p, r0), dot(p, r1), dot(p, r2)) (hlsl_mul(float4, float4[3])).
#ifndef ZD_OPGEOM_HLSLI
#define ZD_OPGEOM_HLSLI

#include "include/CommonReg.hlsli"

// The skinned vertices: VertexIn's attributes, then the blend data (k3d::BlendVertex, a second stream): f4_Geom0
// (BLENDWEIGHT0) the weights, f4_Geom1 (BLENDWEIGHT1, int4) the skin bones (four bytes in the vertex buffer, read as integers)
struct SkinnedVertexIn {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv0 : TEXCOORD0;
    [[vk::location(3)]] float2 uv1 : TEXCOORD1;
    [[vk::location(4)]] float4 tangent : TANGENT;  // xyz, w: binormal sign
    [[vk::location(5)]] float4 color : COLOR0;
    [[vk::location(6)]] float4 geom0 : BLENDWEIGHT0;   // f4_Geom0: the four weights
    [[vk::location(7)]] uint4 geom1 : BLENDINDICES0;   // f4_Geom1: the four skin bones
};

// The vertex buffer slots the skinned draws use besides VertexIn's: the blend stream and the palette.
static const uint kSkinBlendBuffer = 5;
static const uint kSkinPaletteBuffer = 6;
StructuredBuffer<float4> palette : SHADER_BUFFER(6);  // kSkinPaletteBuffer

// fetchMatrix (the texture path): the three rows at 3 x index
void fetchMatrix(uint index, out float4 m[3]) {
    m[0] = palette[3 * index + 0];
    m[1] = palette[3 * index + 1];
    m[2] = palette[3 * index + 2];
}

// SkinningMat (the four-bone path; useSkinning2Bones is USE_GEOM2, which no skinned mesh uses): the weighted sum of the
// four bones' matrices, in that order. `mad` is the fused
// multiply-add: the Metal source writes `skin += weight * m` in one expression, which Metal fuses, and the cross-compiled
// code splits a sum of products over several statements, which it does not fuse; the last bit of the skinned position
// then differs from the Metal shaders' and a decal drawn through another shader no longer passes its depth test against it
// (docs/after-finishing/shader-rewrite.md, 2.3).
void skinningMat(float4 weights, uint4 indices, out float4 skin[3]) {
    float4 m[3];
    fetchMatrix(indices.x, m);
    skin[0] = weights.x * m[0];
    skin[1] = weights.x * m[1];
    skin[2] = weights.x * m[2];
    fetchMatrix(indices.y, m);
    skin[0] = mad(m[0], weights.y, skin[0]);
    skin[1] = mad(m[1], weights.y, skin[1]);
    skin[2] = mad(m[2], weights.y, skin[2]);
    fetchMatrix(indices.z, m);
    skin[0] = mad(m[0], weights.z, skin[0]);
    skin[1] = mad(m[1], weights.z, skin[1]);
    skin[2] = mad(m[2], weights.z, skin[2]);
    fetchMatrix(indices.w, m);
    skin[0] = mad(m[0], weights.w, skin[0]);
    skin[1] = mad(m[1], weights.w, skin[1]);
    skin[2] = mad(m[2], weights.w, skin[2]);
}

// OpGeomPos: the position (ISOLATE in the game; the vertex stages are invariant, zd_spirv_to_msl, and built with
// -fpreserve-invariance).
float3 opGeomPos(float3 position, float4 skin[3]) {
    const float4 p = float4(position, 1.0);
    return float3(dot(p, skin[0]), dot(p, skin[1]), dot(p, skin[2]));
}

// OpGeomPosNrmTgt's normal and tangent: through the matrices' 3x3, normalised.
float3 opGeomDirection(float3 v, float4 skin[3]) {
    return normalize(float3(dot(v, skin[0].xyz), dot(v, skin[1].xyz), dot(v, skin[2].xyz)));
}

#endif
