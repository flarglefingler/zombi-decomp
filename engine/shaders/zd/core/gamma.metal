#include <metal_stdlib>
using namespace metal;

struct QuadOut { float4 position [[position]]; float2 uv; };

// ZOMBI.exe 0x5A02B0 -> 0x5A93D0: the D3D gamma ramp uses
// clamp(pow(i / 255, 1 / gamma) * 65535, 0, 65535) for each channel.
// [I] Metal applies the equivalent ramp to the completed frame in a pass.
fragment float4 ps_DisplayGamma(QuadOut in [[stage_in]],
                                 constant float& inverseGamma [[buffer(0)]],
                                 texture2d<float> source [[texture(0)]]) {
    uint2 pixel = uint2(in.position.xy);
    float4 c = source.read(pixel);
    float3 level = floor(clamp(c.rgb, 0.0, 1.0) * 255.0 + 0.5) / 255.0;
    float3 mapped = floor(min(pow(level, float3(inverseGamma)) * 65535.0, 65535.0)) / 65535.0;
    return float4(mapped, c.a);
}

// The game's viewport set into the window (renderer.mm, encode): the finished frame, drawn at the
// viewport's size (the display ramp already applied), copied to the viewport's rectangle, whose first
// pixel is `origin`.
fragment float4 ps_DisplayViewport(QuadOut in [[stage_in]],
                                    constant uint2& origin [[buffer(0)]],
                                    texture2d<float> source [[texture(0)]]) {
    return source.read(uint2(in.position.xy) - origin);
}
