// STR's 0x48E770 screen quads with the shipped SimpleSprite cache variant
// (vs key 0x1e, ps key 0x81e): sampled diffuse multiplied by vertex colour
// and VS_Element.f4_DiffuseColorMul. The FOD UV order comes from 0x48E770.
#include <metal_stdlib>
using namespace metal;

struct Glyph {
    float4 rect;       // x, y, width, height in viewport pixels
    float4 uv;         // u0, v0, u1, v1
    float4 color;      // D3DCOLOR converted to RGBA, times material colour
    float2 viewport;
};

struct VertexOut {
    float4 position [[position]];
    float2 uv;
    float4 color;
};

vertex VertexOut VS_STR(uint vid [[vertex_id]], constant Glyph& g [[buffer(0)]]) {
    constexpr uint corners[6] = {0, 1, 2, 0, 2, 3};
    const uint corner = corners[vid];
    const float x = g.rect.x + ((corner == 2 || corner == 3) ? g.rect.z : 0.0f);
    const float y = g.rect.y + ((corner == 1 || corner == 2) ? g.rect.w : 0.0f);
    VertexOut out;
    out.position = float4(2.0f * x / g.viewport.x - 1.0f,
                          1.0f - 2.0f * y / g.viewport.y, 0.0f, 1.0f);
    out.uv = float2((corner == 2 || corner == 3) ? g.uv.z : g.uv.x,
                    (corner == 1 || corner == 2) ? g.uv.y : g.uv.w);
    out.color = g.color;
    return out;
}

fragment float4 PS_STR(VertexOut in [[stage_in]],
                       texture2d<float> diffuse [[texture(0)]],
                       sampler sampleState [[sampler(0)]]) {
    return diffuse.sample(sampleState, in.uv) * in.color;
}
