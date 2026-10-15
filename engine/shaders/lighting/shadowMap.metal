// After lighting/shadowMap.fx: depth only, for the spot lights' shadow maps (tech_ShadowMapDB).

#include "include/CommonReg.h"
#include "include/OpGeom.h"

// VS_Shadow_DBConst / VS_Shadow_ElemConst, as the engine uses them
struct ShadowUniforms {
    float4x4 lightViewProj;
    float4 light;    // xyz: the light's position, w: how far casters move away from it, relative
    float4 ortho;    // the sun's cascades (ortho bias, c9.yz = 1, 0): xyz the light's direction
                     // (f4_ViewPosDirInObjSpace), w: 1 = ortho
    float4 cameraZ;  // f4_WorldUserView_TransformZ_Pos: the player's camera view-depth row (xyz, w offset)
    float4 bias;     // VS_Shadow_ElemConst.f4_Bias for the ortho bias: x the least push, w per metre of view depth
};

// vs_Main_ShadowMapDB's bias. A spot's (perspective, c9.yz = 0, 1): the caster moves away from the
// light by a fraction of its distance to it (VS_Shadow_ElemConst.x, the camera term left out; see
// renderShadowMaps). The sun's (ortho, c9.yz = 1, 0, sun.mm): it moves along the light's direction
// by max(c9.x, its view depth from the player's camera x c9.w).
static float4 shadowPosition(float3 position, constant ShadowUniforms& u, constant DrawUniforms& draw) {
    float3 world = (draw.model * float4(position, 1.0)).xyz;
    if (u.ortho.w != 0.0) {
        const float viewDist = abs(dot(world, u.cameraZ.xyz) + u.cameraZ.w);
        world += u.ortho.xyz * max(u.bias.x, viewDist * u.bias.w);
    } else {
        world += (world - u.light.xyz) * u.light.w;
    }
    return u.lightViewProj * float4(world, 1.0);
}

// vs_Main_ShadowMapDB: depth only, for shadow maps (no pixel stage: ps_Main_ShadowMapDB writes no
// colour that matters).
vertex float4 vs_Main_ShadowMapDB(VertexIn in [[stage_in]],
                                  constant ShadowUniforms& u [[buffer(1)]],
                                  constant DrawUniforms& draw [[buffer(2)]]) {
    return shadowPosition(in.position, u, draw);
}

// vs_Main_ShadowMapDB with USE_GEOM1: a skinned caster (include/OpGeom.h; the PC cache's skinned
// variants), its position through its bones first (OpGeomPos)
vertex float4 vs_Main_ShadowMapDB_Skinning(SkinnedVertexIn in [[stage_in]],
                                           constant ShadowUniforms& u [[buffer(1)]],
                                           constant DrawUniforms& draw [[buffer(2)]],
                                           constant float4* palette [[buffer(kSkinPaletteBuffer)]]) {
    float4 skin[3];
    skinningMat(palette, in.geom0, in.geom1, skin);
    return shadowPosition(opGeomPos(in.position, skin), u, draw);
}

// USE_MASK (tech_ShadowMapDB, PC cache PS 0x4: texkill(mask.a - PS_Shadow_ElemConst.x)): an
// alpha-tested layer's diffuse alpha against its threshold (the layer's shadow mask, 0x4FF6A0 for
// BasicRabbids: flag 0x40 and a diffuse; 0x5AFAF0 binds it), without the diffuse multiplier.
// vs_Output_ShadowMapDB
struct ShadowMaskOut {
    float4 position [[position]];
    float2 uv0;
};

// vs_Main_ShadowMapDB with USE_MASK
vertex ShadowMaskOut vs_Main_ShadowMapDB_Mask(VertexIn in [[stage_in]],
                                              constant ShadowUniforms& u [[buffer(1)]],
                                              constant DrawUniforms& draw [[buffer(2)]]) {
    ShadowMaskOut out;
    out.position = shadowPosition(in.position, u, draw);
    out.uv0 = in.uv0;
    return out;
}

// vs_Main_ShadowMapDB with USE_MASK and USE_GEOM1
vertex ShadowMaskOut vs_Main_ShadowMapDB_Mask_Skinning(SkinnedVertexIn in [[stage_in]],
                                                       constant ShadowUniforms& u [[buffer(1)]],
                                                       constant DrawUniforms& draw [[buffer(2)]],
                                                       constant float4* palette [[buffer(kSkinPaletteBuffer)]]) {
    float4 skin[3];
    skinningMat(palette, in.geom0, in.geom1, skin);
    ShadowMaskOut out;
    out.position = shadowPosition(opGeomPos(in.position, skin), u, draw);
    out.uv0 = in.uv0;
    return out;
}

// ps_Main_ShadowMapDB with USE_MASK
fragment void ps_Main_ShadowMapDB_Mask(ShadowMaskOut in [[stage_in]],
                                       constant DrawUniforms& draw [[buffer(2)]],
                                       texture2d<float> diffuse [[texture(0)]],
                                       sampler samp [[sampler(0)]]) {
    if (diffuse.sample(samp, in.uv0).a < draw.params.y) discard_fragment();
}

// A sun cascade's clear (0x4B4570 -> 0x5A0460: depth 1, in the cascade's viewport only, the
// D3D9 clear's rectangle): a triangle over the viewport at the far depth (ours).
vertex float4 zd_vs_ClearDepth(uint vid [[vertex_id]]) {
    const float2 p = float2((vid << 1) & 2, vid & 2);
    return float4(p * 2.0 - 1.0, 1.0, 1.0);
}
