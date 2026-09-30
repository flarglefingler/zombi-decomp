// After core/utils.fx: the full-screen triangle every full-screen pass draws, and tech_MulConst
// as the shaft composite draws it.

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
