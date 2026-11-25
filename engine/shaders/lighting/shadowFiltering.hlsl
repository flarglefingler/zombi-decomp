// The sun's shadow mask, after lighting/shadowFiltering.fx: tech_SunShadow_FilteringMediumDB, the
// one sun technique the PC cache has (file 14, technique 9, no defines). 0x4B0330 -> 0x4AFB60 ->
// 0x4B5550 draws it over the screen into the view's RenderTargetID_DS2LightingShadow (0x4AEF60),
// which the sun's light pass (LIGHT_EMIT_SHADOWS, samp_ShadowAttenuation) then reads. The original
// draws it at a quarter of the size first and again at full size where that one has edges
// (0x4B4BA0, tech_SunLR_Edge / Stencil / Copy); this draws it at full size everywhere.

#include "include/CommonReg.hlsli"
#include "include/Shadows.hlsli"

cbuffer SunShadowBuffer : SHADER_CBUFFER(2) {
    SunShadowConsts sun;
};
Texture2D<float> depthTex : SHADER_TEXTURE(0);
Texture2D<float> sunShadowMap : SHADER_TEXTURE(1);
SamplerComparisonState shadowSampler : SHADER_SAMPLER(0);

// ps_Main_SunShadow_FilteringMediumDB: f4_ComputeSunLightAmountFilteringMedium at the pixel's
// G-buffer depth (GetViewPosition). [I] Where nothing opaque was drawn (FillHole's depth, 10000 m,
// beyond every viewport's depth range) the mask is f4_VPValidMad.w; no light pass reads it there.
// Its vs_Main_Quad is core/utils.hlsl's vs_Copy; the position and uv are what it writes.
float ps_Main_SunShadow_FilteringMediumDB(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float depth = depthTex.Load(int3(uint2(position.xy), 0));
    if (depth >= 1.0) return sun.vpValidMad.w;
    const float4 wp = mul(frame.invViewProj, float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0));
    // VPOS: vs_Main_Quad's f2_GBufTexCoord.zw [I: the pixel's integer position, as D3D9's VPOS;
    // unused while the jitter is 0 (the Rabbids project, 0x4B3BF0)]
    return sunShadow(sun, wp.xyz / wp.w, floor(position.xy), sunShadowMap, shadowSampler);
}
