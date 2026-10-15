// The sun's shadow mask, after lighting/shadowFiltering.fx: tech_SunShadow_FilteringMediumDB, the
// one sun technique the PC cache has (file 14, technique 9, no defines). 0x4B0330 -> 0x4AFB60 ->
// 0x4B5550 draws it over the screen into the view's RenderTargetID_DS2LightingShadow (0x4AEF60),
// which the sun's light pass (LIGHT_EMIT_SHADOWS, samp_ShadowAttenuation) then reads. The original
// draws it at a quarter of the size first and again at full size where that one has edges
// (0x4B4BA0, tech_SunLR_Edge / Stencil / Copy); this draws it at full size everywhere.

#include "include/CommonReg.h"
#include "include/Shadows.h"

// ps_Main_SunShadow_FilteringMediumDB: f4_ComputeSunLightAmountFilteringMedium at the pixel's
// G-buffer depth (GetViewPosition). [I] Where nothing opaque was drawn (FillHole's depth, 10000 m,
// beyond every viewport's depth range) the mask is f4_VPValidMad.w; no light pass reads it there.
fragment float ps_Main_SunShadow_FilteringMediumDB(QuadOut in [[stage_in]],
                                                   constant FrameUniforms& frame [[buffer(1)]],
                                                   constant SunShadowConsts& sun [[buffer(2)]],
                                                   depth2d<float> depthTex [[texture(0)]],
                                                   depth2d<float> sunShadowMap [[texture(1)]],
                                                   sampler shadowSampler [[sampler(0)]]) {
    const float depth = depthTex.read(uint2(in.position.xy));
    if (depth >= 1.0) return sun.vpValidMad.w;
    const float4 wp = frame.invViewProj * float4(in.uv.x * 2.0 - 1.0, 1.0 - in.uv.y * 2.0, depth, 1.0);
    // VPOS: vs_Main_Quad's f2_GBufTexCoord.zw [I: the pixel's integer position, as D3D9's VPOS;
    // unused while the jitter is 0 (the Rabbids project, 0x4B3BF0)]
    return sunShadow(sun, wp.xyz / wp.w, floor(in.position.xy), sunShadowMap, shadowSampler);
}
