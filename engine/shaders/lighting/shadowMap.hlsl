// After lighting/shadowMap.fx: depth only, for the spot lights' shadow maps (tech_ShadowMapDB).

#include "include/CommonReg.hlsli"
#include "include/OpGeom.hlsli"

// VS_Shadow_DBConst / VS_Shadow_ElemConst, as the engine uses them
struct ShadowUniforms {
    float4x4 lightViewProj;
    float4 light;    // xyz: the light's position, w: how far casters move away from it, relative
    float4 ortho;    // the sun's cascades (ortho bias, c9.yz = 1, 0): xyz the light's direction
                     // (f4_ViewPosDirInObjSpace), w: 1 = ortho
    float4 cameraZ;  // f4_WorldUserView_TransformZ_Pos: the player's camera view-depth row (xyz, w offset)
    float4 bias;     // VS_Shadow_ElemConst.f4_Bias for the ortho bias: x the least push, w per metre of view depth
};

ConstantBuffer<ShadowUniforms> shadowConsts : SHADER_CBUFFER(1);  // the frame's slot: a shadow map pass has no FrameUniforms

// The mask caster's layer texture (the pixel stage reads its alpha) and its sampler
Texture2D<float4> diffuseTex : SHADER_TEXTURE(0);
SamplerState samp : SHADER_SAMPLER(0);

// vs_Main_ShadowMapDB's bias. A spot's (perspective, c9.yz = 0, 1): the caster moves away from the
// light by a fraction of its distance to it (VS_Shadow_ElemConst.x, the camera term left out; see
// renderShadowMaps). The sun's (ortho, c9.yz = 1, 0, sun.mm): it moves along the light's direction
// by max(c9.x, its view depth from the player's camera x c9.w).
float4 shadowPosition(float3 position) {
    float3 world = mul(draw.model, float4(position, 1.0)).xyz;
    if (shadowConsts.ortho.w != 0.0) {
        const float viewDist = abs(dot(world, shadowConsts.cameraZ.xyz) + shadowConsts.cameraZ.w);
        world += shadowConsts.ortho.xyz * max(shadowConsts.bias.x, viewDist * shadowConsts.bias.w);
    } else {
        world += (world - shadowConsts.light.xyz) * shadowConsts.light.w;
    }
    return mul(shadowConsts.lightViewProj, float4(world, 1.0));
}

// vs_Main_ShadowMapDB: depth only, for shadow maps (no pixel stage: ps_Main_ShadowMapDB writes no
// colour that matters).
float4 vs_Main_ShadowMapDB(VertexIn input) : SV_Position {
    return shadowPosition(input.position);
}

// vs_Main_ShadowMapDB with USE_GEOM1: a skinned caster (include/OpGeom.hlsli; the PC cache's skinned
// variants), its position through its bones first (OpGeomPos)
float4 vs_Main_ShadowMapDB_Skinning(SkinnedVertexIn input) : SV_Position {
    float4 skin[3];
    skinningMat(input.geom0, input.geom1, skin);
    return shadowPosition(opGeomPos(input.position, skin));
}

// USE_MASK (tech_ShadowMapDB, PC cache PS 0x4: texkill(mask.a - PS_Shadow_ElemConst.x)): an
// alpha-tested layer's diffuse alpha against its threshold (the layer's shadow mask, 0x4FF6A0 for
// BasicRabbids: flag 0x40 and a diffuse; 0x5AFAF0 binds it), without the diffuse multiplier.
// vs_Output_ShadowMapDB
struct ShadowMaskOut {
    float4 position : SV_Position;
    float2 uv0 : TEXCOORD0;
};

// vs_Main_ShadowMapDB with USE_MASK
ShadowMaskOut vs_Main_ShadowMapDB_Mask(VertexIn input) {
    ShadowMaskOut result;
    result.position = shadowPosition(input.position);
    result.uv0 = input.uv0;
    return result;
}

// vs_Main_ShadowMapDB with USE_MASK and USE_GEOM1
ShadowMaskOut vs_Main_ShadowMapDB_Mask_Skinning(SkinnedVertexIn input) {
    float4 skin[3];
    skinningMat(input.geom0, input.geom1, skin);
    ShadowMaskOut result;
    result.position = shadowPosition(opGeomPos(input.position, skin));
    result.uv0 = input.uv0;
    return result;
}

// ps_Main_ShadowMapDB with USE_MASK
void ps_Main_ShadowMapDB_Mask(ShadowMaskOut input) {
    if (diffuseTex.Sample(samp, input.uv0).a < draw.params.y) discard;
}

// A sun cascade's clear (0x4B4570 -> 0x5A0460: depth 1, in the cascade's viewport only, the
// D3D9 clear's rectangle): a triangle over the viewport at the far depth (ours).
float4 zd_vs_ClearDepth(uint vid : SV_VertexID) : SV_Position {
    const float2 p = float2((vid << 1) & 2, vid & 2);
    return float4(p * 2.0 - 1.0, 1.0, 1.0);
}
