#include <metal_stdlib>
using namespace metal;

struct QuadOut { float4 position [[position]]; float2 uv; };

// ZOMBI.exe 0x4B9C20: the view's border (render settings +0x748, the cinematics' bars) is two
// rectangles of one constant colour (0x5A9E90, register 0) drawn by 0x4C30F0 over the finished image.
// The shader is core/utils.fx tech_FillConst (0x4829D0 builds the key, 0x481280): ps_FillConst returns the
// constant, with blend state 0 and no depth test. The host writes the colour's RGB opaque; the block's alpha
// (0 in the shipped block) only reaches a back buffer's alpha, which the exe never shows.
fragment float4 ps_Border(QuadOut in [[stage_in]], constant float4& colour [[buffer(0)]]) {
    return float4(colour.rgb, 1.0);
}
