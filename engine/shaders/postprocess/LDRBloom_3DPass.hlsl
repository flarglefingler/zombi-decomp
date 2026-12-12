// postprocess/LDRBloom_3DPass.fx tech_RenderBloom3D: the layers of class K3D_material_LDRBloom ("LDR Bloom
// Effect"), drawn by the bloom pass (0x4BAC30) into its batch buffer (po_TempBloomTex, cleared to 0, over
// the scene's depth, blend state 5 = One / One) before the brightpass; the buffer is then added to the
// brightpass result (ps_LdrBloomComposite below: 0x4BAC30's tech_Copy with blend state 5). Every pixel is
// the layer's texture (samp_Bloom, +0xD8, the white default when it is unused) times the layer's colour and
// intensity (PS_BloomColor, c7) times VS_Global.f4_bloomMul (c6, the pass's begin 0x4CB1E0).
// docs/formats/material.md, LDRBloom class data and draw; docs/formats/postprocess.md, Bloom. The .fx's
// second technique, tech_RenderMask, is the PostProcessMask class's (below).

#include "include/CommonReg.hlsli"
#include "include/OpGeom.hlsli"
#include "system/system.hlsli"

// VS_Global (c6) and PS_BloomColor (c7), with the object's matrices (see DrawUniforms)
struct LdrBloomUniforms {
    float4x4 model;
    float4x4 modelViewProj;
    float4 color;     // f4_BloomColor: the colour times the intensity
    float4 bloomMul;  // VS_Global.f4_bloomMul
};

ConstantBuffer<LdrBloomUniforms> bloomUniforms : SHADER_CBUFFER(2);

struct LdrBloomOut {
    float4 position : SV_Position;  // ISOLATE (every vertex stage's position is invariant: zd_spirv_to_msl)
    float2 uv : TEXCOORD0;
    float4 color : TEXCOORD1;
};

// VS_RenderBloom3D: GET_INSTANCE_POS, the mesh's first UVs, f4_Color = f4_bloomMul * f4_BloomColor
LdrBloomOut vs_RenderBloom3D(VertexIn input) {
    LdrBloomOut result;
    result.position = mul(bloomUniforms.modelViewProj, float4(input.position, 1.0));
    result.uv = input.uv0;
    result.color = bloomUniforms.bloomMul * bloomUniforms.color;
    return result;
}

// The target's own value, read as a subpass input (Metal framebuffer fetch): the blend is done here
[[vk::input_attachment_index(0)]] SubpassInput<float4> batch : SHADER_ATTACHMENT(0);
Texture2D<float4> bloom : SHADER_TEXTURE(0);
SamplerState samp : SHADER_SAMPLER(0);

// PS_RenderBloom3D: tex2D(samp_Bloom, uv) * color, added to the batch buffer (blend state 5, One / One,
// done here by reading the target)
float4 ps_RenderBloom3D(LdrBloomOut input) : SV_Target0 {
    return
#ifndef ZD_VULKAN
        batch.SubpassLoad() +
#endif
        bloom.Sample(samp, input.uv) * input.color;
}

// The batch buffer added to the brightpass result (tech_Copy of postprocess_utils.fx, blend state 5): the
// view-sized buffer read bilinearly at the quarter-size target's pixels
[[vk::input_attachment_index(0)]] SubpassInput<float4> bright : SHADER_ATTACHMENT(0);
Texture2D<float4> batchTex : SHADER_TEXTURE(0);

float4 ps_LdrBloomComposite(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    return
#ifndef ZD_VULKAN
        bright.SubpassLoad() +
#endif
        batchTex.Sample(samp, uv);
}

// ---- tech_RenderMask: the K3D_material_PostProcessMask class's draw (post_process_mask.mm, 0x4B8950) ----

// VS_Object_param and f4_PostProcessMaskParams (c6): the object's matrices and the layer's channel constants
struct PostProcessMaskUniforms {
    float4x4 model;
    float4x4 modelViewProj;
    float4 params;
};

ConstantBuffer<PostProcessMaskUniforms> maskUniforms : SHADER_CBUFFER(2);

struct PostProcessMaskOut {
    float4 position : SV_Position;  // ISOLATE (see above)
    float2 uv : TEXCOORD0;
    float4 color : TEXCOORD1;
};

// VS_RenderMask: GET_INSTANCE_POS, the mesh's first UVs, f4_Color = f4_PostProcessMaskParams
PostProcessMaskOut vs_RenderMask(VertexIn input) {
    PostProcessMaskOut result;
    result.position = mul(maskUniforms.modelViewProj, float4(input.position, 1.0));
    result.uv = input.uv0;
    result.color = maskUniforms.params;
    return result;
}

// VS_RenderMask with USE_GEOM1: a skinned object (a run-time item's), its position through its bones first
PostProcessMaskOut vs_RenderMask_Skinning(SkinnedVertexIn input) {
    float4 skin[3];
    skinningMat(input.geom0, input.geom1, skin);
    PostProcessMaskOut result;
    result.position = mul(maskUniforms.modelViewProj, float4(opGeomPos(input.position, skin), 1.0));
    result.uv = input.uv0;
    result.color = maskUniforms.params;
    return result;
}

Texture2D<float4> maskTexture : SHADER_TEXTURE(0);

// PS_RenderMask: clip(tex2D(samp_PostProcessMaskTex, uv).a - 0.5), then the constants. Which channels land in the
// target is the pipeline's colour-write mask (the layer's blend state, 0x4F3E90), or for +0x17C = 4 its blend
// (DestColor / InvDestColor over B only)
float4 ps_RenderMask(PostProcessMaskOut input) : SV_Target0 {
    if (maskTexture.Sample(samp, input.uv).a - 0.5 < 0.0) discard;
    return input.color;
}
