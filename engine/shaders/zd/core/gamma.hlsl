#include "system/system.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
cbuffer DisplayGamma : SHADER_CBUFFER(0) {
    float inverseGamma;
};
cbuffer DisplayViewport : SHADER_CBUFFER(0) {
    uint2 origin;
};
cbuffer DisplayGammaViewport : SHADER_CBUFFER(0) {
    uint2 gammaOrigin;
    float gammaInverse;
};

// ZOMBI.exe 0x5A02B0 -> 0x5A93D0: the D3D gamma ramp uses
// clamp(pow(i / 255, 1 / gamma) * 65535, 0, 65535) for each channel.
// [I] Metal applies the equivalent ramp to the completed frame in a pass.
float4 ps_DisplayGamma(float4 position : SV_Position) : SV_Target0 {
    uint2 pixel = uint2(position.xy);
    float4 c = source.Load(int3(pixel, 0));
    float3 level = floor(clamp(c.rgb, 0.0, 1.0) * 255.0 + 0.5) / 255.0;
    float3 mapped = floor(min(pow(level, float3(inverseGamma, inverseGamma, inverseGamma)) * 65535.0, 65535.0)) / 65535.0;
    return float4(mapped, c.a);
}

// The game's viewport set into the window (renderer.mm, encode): the finished frame, drawn at the
// viewport's size (the display ramp already applied), copied to the viewport's rectangle, whose first
// pixel is `origin`.
float4 ps_DisplayViewport(float4 position : SV_Position) : SV_Target0 {
    return source.Load(int3(uint2(position.xy) - origin, 0));
}

// The ramp and the viewport in one pass (renderer.mm, encode): ps_DisplayGamma's colour, written straight into the
// viewport's rectangle of the window, whose first pixel is `gammaOrigin`; the same bytes as the ramp into a target of the
// viewport's size and ps_DisplayViewport's copy of it (both targets are 8-bit unsigned normalised: the copy is exact).
float4 ps_DisplayGammaViewport(float4 position : SV_Position) : SV_Target0 {
    uint2 pixel = uint2(position.xy) - gammaOrigin;
    float4 c = source.Load(int3(pixel, 0));
    float3 level = floor(clamp(c.rgb, 0.0, 1.0) * 255.0 + 0.5) / 255.0;
    float3 mapped = floor(min(pow(level, float3(gammaInverse, gammaInverse, gammaInverse)) * 65535.0, 65535.0)) / 65535.0;
    return float4(mapped, c.a);
}
