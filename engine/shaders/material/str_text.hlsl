// STR's 0x48E770 screen quads with the shipped SimpleSprite cache variant
// (vs key 0x1e, ps key 0x81e): sampled diffuse multiplied by vertex colour
// and VS_Element.f4_DiffuseColorMul. The FOD UV order comes from 0x48E770.
#include "system/system.hlsli"

// The glyph's constants (buffer 0)
cbuffer Glyph : SHADER_CBUFFER(0) {
    float4 rect;        // x, y, width, height in viewport pixels
    float4 uvRect;      // u0, v0, u1, v1
    float4 glyphColor;  // D3DCOLOR converted to RGBA, times material colour
    float2 viewport;
};

// The position is not invariant, as the Metal source's was (noinvariant in Shaders.cmake).
struct VertexOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : TEXCOORD1;
};

static const uint kCorners[6] = {0, 1, 2, 0, 2, 3};

VertexOut VS_STR(uint vid : SV_VertexID) {
    const uint corner = kCorners[vid];
    const float x = rect.x + ((corner == 2 || corner == 3) ? rect.z : 0.0f);
    const float y = rect.y + ((corner == 1 || corner == 2) ? rect.w : 0.0f);
    VertexOut result;
    result.position = float4(2.0f * x / viewport.x - 1.0f, 1.0f - 2.0f * y / viewport.y, 0.0f, 1.0f);
    result.uv = float2((corner == 2 || corner == 3) ? uvRect.z : uvRect.x, (corner == 1 || corner == 2) ? uvRect.y : uvRect.w);
    result.color = glyphColor;
    return result;
}

Texture2D<float4> diffuse : SHADER_TEXTURE(0);
SamplerState sampleState : SHADER_SAMPLER(0);

float4 PS_STR(VertexOut input) : SV_Target0 {
    return diffuse.Sample(sampleState, input.uv) * input.color;
}
