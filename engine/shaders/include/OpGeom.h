// After include/OpGeom.fxh (whose header names it Skinning.fxh): a skinned vertex's position,
// normal and tangent through the blend of its bones' matrices (USE_GEOM1, the PC's texture path).
//
// The game reads the palette from a texture (Sampler_TexAnim, tfetchBoneVector: three float4 per
// bone at 3 x its index); here it's a buffer with the same layout: per skin bone, the rows of its
// (inverse bind x owner) matrix transposed (K3D/Visual/skin.h, 0x5199A0), so a position is
// (dot(p, r0), dot(p, r1), dot(p, r2)) (hlsl_mul(float4, float4[3])).
#pragma once

#include "include/CommonReg.h"

// The skinned vertices: VertexIn's attributes, then the blend data (k3d::BlendVertex, a second
// stream): f4_Geom0 (BLENDWEIGHT0) the weights, f4_Geom1 (BLENDWEIGHT1, int4) the skin bones.
struct SkinnedVertexIn {
    float3 position [[attribute(0)]];
    float3 normal   [[attribute(1)]];
    float2 uv0      [[attribute(2)]];
    float2 uv1      [[attribute(3)]];
    float4 tangent  [[attribute(4)]];  // xyz, w: binormal sign
    float4 color    [[attribute(5)]];
    float4 geom0    [[attribute(6)]];  // f4_Geom0: the four weights
    uchar4 geom1    [[attribute(7)]];  // f4_Geom1: the four skin bones
};

// The vertex buffer slots the skinned draws use besides VertexIn's: the blend stream and the palette.
constant uint kSkinBlendBuffer = 5;
constant uint kSkinPaletteBuffer = 6;

// fetchMatrix (the texture path): the three rows at 3 x index
static inline void fetchMatrix(constant float4* palette, uint index, thread float4 m[3]) {
    m[0] = palette[3 * index + 0];
    m[1] = palette[3 * index + 1];
    m[2] = palette[3 * index + 2];
}

// SkinningMat (the four-bone path; useSkinning2Bones is USE_GEOM2, which no skinned mesh uses):
// the weighted sum of the four bones' matrices, in that order.
static inline void skinningMat(constant float4* palette, float4 weights, uchar4 indices, thread float4 skin[3]) {
    float4 m[3];
    fetchMatrix(palette, indices.x, m);
    skin[0] = weights.x * m[0];
    skin[1] = weights.x * m[1];
    skin[2] = weights.x * m[2];
    fetchMatrix(palette, indices.y, m);
    skin[0] += weights.y * m[0];
    skin[1] += weights.y * m[1];
    skin[2] += weights.y * m[2];
    fetchMatrix(palette, indices.z, m);
    skin[0] += weights.z * m[0];
    skin[1] += weights.z * m[1];
    skin[2] += weights.z * m[2];
    fetchMatrix(palette, indices.w, m);
    skin[0] += weights.w * m[0];
    skin[1] += weights.w * m[1];
    skin[2] += weights.w * m[2];
}

// OpGeomPos: the position (ISOLATE in the game; the shaders here are built with
// -fpreserve-invariance).
static inline float3 opGeomPos(float3 position, thread const float4 skin[3]) {
    const float4 p = float4(position, 1.0);
    return float3(dot(p, skin[0]), dot(p, skin[1]), dot(p, skin[2]));
}

// OpGeomPosNrmTgt's normal and tangent: through the matrices' 3x3, normalised.
static inline float3 opGeomDirection(float3 v, thread const float4 skin[3]) {
    return normalize(float3(dot(v, skin[0].xyz), dot(v, skin[1].xyz), dot(v, skin[2].xyz)));
}
