// After core/utils.fx: the full-screen triangle every full-screen pass draws, tech_MulConst as
// the shaft composite draws it, and the stencil techniques tech_QuadStencil and tech_GeomStencil
// as the texture projectors' stencil volume draws them (render/metal/texture_projection.mm).

#include "system/system.h"
#include "postprocess/hdr.h"

// vs_Copy: every full-screen pass's vertex stage. The game gives most .fx files their own quad
// vertex shader (vs_Main_Quad, VS_Main, vs_Fog_Quad, vs_2D, ...); where those pass extra texture
// coordinates, the pixel stages here compute them.
vertex QuadOut vs_Copy(uint vid [[vertex_id]]) {
    float2 p = float2((vid << 1) & 2, vid & 2);
    QuadOut out;
    out.position = float4(p * 2.0 - 1.0, 0.0, 1.0);
    out.uv = float2(p.x, 1.0 - p.y);
    return out;
}

// ps_MulConst (tech_MulConst) as the shaft composite draws it (0x4C7FA0), the last transparent
// draw: the shaft buffer (lighting/lightShaft.metal) x 0.25 (ps_MulConstColor) screen-blended onto
// the packed scene (blend 0x10: INVDESTCOLOR / ONE), i.e. in real units scene + shaft x (1 - scene
// / 4). The blend is done here, reading the target.
fragment float4 ps_MulConst_Shaft(QuadOut in [[stage_in]],
                                  float4 scene [[color(0)]],
                                  texture2d<float> shaft [[texture(0)]],
                                  sampler s [[sampler(0)]]) {
    const float3 add = shaft.sample(s, in.uv).rgb;
    return float4(scene.rgb + add * (1.0 - scene.rgb / kMaxRgb10a2Range), scene.a);
}

// tech_QuadStencil's vertex stage (vs_Main_QuadStencil, ComputePos2D): 0x4C30F0's quad over a
// screen rectangle (left, top, right, bottom in 0..1, the top left the origin), given here
// instead of its vertices. Without TEST_ENVLIGHT_INTENSITY and EXCLUDE_LIGHTMAPPED_OBJECTS (as
// 0x518D30 draws it), so no texture coordinates.
vertex float4 vs_Main_QuadStencil(uint vid [[vertex_id]], constant float4& rect [[buffer(3)]]) {
    const float2 c = float2(vid & 1, vid >> 1);
    const float2 uv = mix(rect.xy, rect.zw, c);
    return float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
}

// tech_GeomStencil's vertex stage (vs_Main_GeomStencil): a mesh's positions through
// VS_GeomStencilConst.mat_WVP (c4). The positions are the mesh's vertices, indexed.
vertex float4 vs_Main_GeomStencil(uint vid [[vertex_id]], constant packed_float3* positions [[buffer(0)]],
                                  constant float4x4& wvp [[buffer(3)]]) {
    return wvp * float4(float3(positions[vid]), 1.0);
}

// ps_Main_Null (Fill_PS_OUT): 0 into both targets (USE_MRT1); the draws keep colour writes off
// (blend state 0x14), so only the stencil changes
struct NullOut {
    float4 c0 [[color(0)]];
    float4 c1 [[color(1)]];
};
fragment NullOut ps_Main_Null() {
    return NullOut{float4(0.0), float4(0.0)};
}
