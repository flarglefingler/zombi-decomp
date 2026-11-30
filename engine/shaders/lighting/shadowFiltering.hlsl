// The sun's shadow mask, after lighting/shadowFiltering.fx: tech_SunShadow_FilteringMediumDB, the
// one sun technique the PC cache has (file 14, technique 9, no defines). 0x4B0330 -> 0x4AFB60 ->
// 0x4B5550 draws it over the screen into the view's RenderTargetID_DS2LightingShadow (0x4AEF60),
// which the sun's light pass (LIGHT_EMIT_SHADOWS, samp_ShadowAttenuation) then reads. The original
// draws it at a quarter of the size first and again at full size where that one has edges
// (0x4B4BA0, tech_SunLR_Edge / Stencil / Copy): the four entries from ps_Main_SunLR_Shadow on are
// that pass (a sun whose flag 0x20000 is set skips it and takes the full-size filter alone).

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

// ---- The quarter-size pass (0x4B4BA0, Render/Metal/Shadows.mm encodeSunShadowMask) ----
//
// 1. "Sun mini shadow": the filter above drawn into a target of a quarter of the mask's size (each side
//    (floor(size / 4) + 15) & ~15, 1 at least): the same pixel stage at the mini pixel's uv, its depth the
//    G-buffer's texel at that uv (GBufferZRead, a point sample) and its position the uv's own.
// 2. "Sun mini stencil": tech_SunLR_Edge over it, the sum of the four neighbours' differences from the pixel.
// 3. The mask: tech_SunLR_Copy, the mini shadow sampled bilinearly (state 1 of 0x4823C0: filter 4, clamp) at every
//    pixel of the screen.
// 4. Where the edge texture (sampled bilinearly, state 1) is 0.1 or more (tech_SunLR_Stencil's clip, which marks
//    stencil bit 1) and the G-buffer drew (stencil bit 0), the full-size filter again (the draw of state 0xB, stencil
//    EQUAL on both bits), over the copy.
// The stencil buffer's two bits are the two discards of the last entry [I: bit 0 is the G-buffer's `depth < 1`].
// The edge pass reads the mini shadow with state 0 of 0x4823C0 (filter 1, all point; clamp).

Texture2D<float> lrShadow : SHADER_TEXTURE(3);  // "Sun mini shadow"
Texture2D<float> lrEdge : SHADER_TEXTURE(2);    // "Sun mini stencil"
//zd:sampler s20 filter=nearest mip=none address=clamp_to_edge
SamplerState pointClampSampler : SHADER_SAMPLER(20);
//zd:sampler s21 filter=linear mip=none address=clamp_to_edge
SamplerState linearClampSampler : SHADER_SAMPLER(21);

cbuffer SunLRBuffer : SHADER_CBUFFER(0) {
    float4 pixelShift;  // VS_SunLR.f4_PixelShift (c150): (1 / width, 1 / height) of the mini target, then half of each
};

// The first pass: the filter at the mini pixel. [I] the sampler of GBufferZRead is a point sampler.
float ps_Main_SunLR_Shadow(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float depth = depthTex.SampleLevel(pointClampSampler, uv, 0);
    if (depth >= 1.0) return sun.vpValidMad.w;
    const float4 wp = mul(frame.invViewProj, float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0));
    return sunShadow(sun, wp.xyz / wp.w, floor(position.xy), sunShadowMap, shadowSampler);
}

// tech_SunLR_Edge (ps_Main_SunLR_Edge; vs_Main_SunLR_Edge's four texture coordinates are the uv moved by
// +-f4_PixelShift.x and +-f4_PixelShift.y). USE_LIGHTMAP_SHADOWS isn't set for the shipped suns.
float ps_Main_SunLR_Edge(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float centre = lrShadow.SampleLevel(pointClampSampler, uv, 0);
    float4 occlusion;
    occlusion.x = lrShadow.SampleLevel(pointClampSampler, uv + float2(pixelShift.x, 0.0), 0);
    occlusion.y = lrShadow.SampleLevel(pointClampSampler, uv + float2(-pixelShift.x, 0.0), 0);
    occlusion.z = lrShadow.SampleLevel(pointClampSampler, uv + float2(0.0, pixelShift.y), 0);
    occlusion.w = lrShadow.SampleLevel(pointClampSampler, uv + float2(0.0, -pixelShift.y), 0);
    const float4 difference = abs(occlusion - centre);
    return difference.x + difference.y + difference.z + difference.w;
}

// tech_SunLR_Copy (ps_Main_SunLR_Copy)
float ps_Main_SunLR_Copy(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    return lrShadow.SampleLevel(linearClampSampler, uv, 0);
}

// tech_SunLR_Stencil's clip, then the full-size filter (the draw under stencil state 0xB)
float ps_Main_SunLR_Refine(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float depth = depthTex.Load(int3(uint2(position.xy), 0));
    if (depth >= 1.0) discard;
    clip(lrEdge.SampleLevel(linearClampSampler, uv, 0) - 0.1);
    const float4 wp = mul(frame.invViewProj, float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0));
    return sunShadow(sun, wp.xyz / wp.w, floor(position.xy), sunShadowMap, shadowSampler);
}
