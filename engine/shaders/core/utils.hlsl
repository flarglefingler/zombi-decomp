// After core/utils.fx: the full-screen triangle every full-screen pass draws, tech_MulConst as
// the shaft composite draws it, and the stencil techniques tech_QuadStencil and tech_GeomStencil
// as the texture projectors' stencil volume draws them (Render/Metal/Projectors.mm).
#include "system/system.hlsli"
#include "postprocess/hdr.hlsli"

// vs_Copy: every full-screen pass's vertex stage. The game gives most .fx files their own quad
// vertex shader (vs_Main_Quad, VS_Main, vs_Fog_Quad, vs_2D, ...); where those pass extra texture
// coordinates, the pixel stages here compute them. The uv is the one varying, at location 0: the pixel stages of the
// full-screen passes (other libraries) read it as their TEXCOORD0, and a stage and the stage it feeds meet by location.
void vs_Copy(uint vid : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD0) {
    const float2 p = float2((vid << 1) & 2, vid & 2);
    position = float4(p * 2.0 - 1.0, 0.0, 1.0);
    uv = float2(p.x, 1.0 - p.y);
}

// ps_MulConst (tech_MulConst) as the shaft composite draws it (0x4C7FA0), the last transparent
// draw: the shaft buffer (lighting/lightShaft.hlsl) x 0.25 (ps_MulConstColor) screen-blended onto
// the packed scene (blend 0x10: INVDESTCOLOR / ONE), i.e. in real units scene + shaft x (1 - scene
// / 4). The blend is done here, reading the target. The target is read as a subpass input: Metal
// framebuffer fetch, Vulkan's input attachment; D3D12 has nothing like it.
[[vk::input_attachment_index(0)]] SubpassInput<float4> scene : SHADER_ATTACHMENT(0);
#ifdef ZD_VULKAN
Texture2D<float4> sceneCopy : SHADER_TEXTURE(15);
#endif
Texture2D<float4> shaft : SHADER_TEXTURE(0);
SamplerState linearSampler : SHADER_SAMPLER(0);

float4 ps_MulConst_Shaft(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
#ifdef ZD_VULKAN
    const float4 sceneColor = sceneCopy.Load(int3(position.xy, 0));
#else
    const float4 sceneColor = scene.SubpassLoad();
#endif
    const float3 add = shaft.Sample(linearSampler, uv).rgb;
    return float4(sceneColor.rgb + add * (1.0 - sceneColor.rgb / kMaxRgb10a2Range), sceneColor.a);
}

// tech_QuadStencil's vertex stage (vs_Main_QuadStencil, ComputePos2D): 0x4C30F0's quad over a
// screen rectangle (left, top, right, bottom in 0..1, the top left the origin), given here
// instead of its vertices. Without TEST_ENVLIGHT_INTENSITY and EXCLUDE_LIGHTMAPPED_OBJECTS (as
// 0x518D30 draws it), so no texture coordinates.
cbuffer QuadRect : SHADER_CBUFFER(3) {
    float4 rect;
};

float4 vs_Main_QuadStencil(uint vid : SV_VertexID) : SV_Position {
    const float2 c = float2(vid & 1, vid >> 1);
    const float2 uv = lerp(rect.xy, rect.zw, c);
    return float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
}

// tech_GeomStencil's vertex stage (vs_Main_GeomStencil): a mesh's positions through
// VS_GeomStencilConst.mat_WVP (c4). The positions are the mesh's vertices, indexed, three packed floats each (a byte buffer: a structured buffer of
// float3 would be 16 bytes a vertex in some layouts).
ByteAddressBuffer stencilPositions : SHADER_BUFFER(0);
cbuffer StencilTransform : SHADER_CBUFFER(3) {
    float4x4 stencilWvp;
};

float4 vs_Main_GeomStencil(uint vid : SV_VertexID) : SV_Position {
    return mul(stencilWvp, float4(asfloat(stencilPositions.Load3(vid * 12)), 1.0));
}

// ps_Main_Null (Fill_PS_OUT): 0 into both targets; the draws keep colour writes off (blend state 0x14), so only the
// stencil changes
struct NullOut {
    float4 c0 : SV_Target0;
    float4 c1 : SV_Target1;
};

NullOut ps_Main_Null() {
    NullOut result;
    result.c0 = 0.0;
    result.c1 = 0.0;
    return result;
}
