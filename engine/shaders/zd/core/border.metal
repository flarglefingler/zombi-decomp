#include <metal_stdlib>
using namespace metal;

struct QuadOut { float4 position [[position]]; float2 uv; };

// ZOMBI.exe 0x4B9C20: the view's border (render settings +0x748, the cinematics' bars) is two
// rectangles of one constant colour (0x5A9E90, register 0) drawn by 0x4C30F0 over the finished image.
// [I] The exe's rectangle shader and its blend state (0x481280's key) aren't traced: the host writes
// the colour's RGB opaque (docs/deviations.md T-NEW-cine-1).
fragment float4 ps_Border(QuadOut in [[stage_in]], constant float4& colour [[buffer(0)]]) {
    return float4(colour.rgb, 1.0);
}
