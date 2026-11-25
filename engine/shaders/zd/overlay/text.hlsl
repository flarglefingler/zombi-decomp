// The status overlay's text and the developer menus' text (Host/Overlay/TextRenderer.h): one quad per glyph and per
// rectangle, in pixels from the target's top left, blended over the finished frame. Ours, not the game's (the retail game
// has no such pass; there is no .fx), so it lives under zd/ with the other shaders of ours. It was the one Metal source
// string of the project, compiled at run time by TextRenderer.mm; it is built with the others now and the overlay loads
// shaders/zd/overlay/text.metallib (docs/after-finishing/shader-rewrite.md, step 6). The blend state (source alpha, one
// minus source alpha; the alpha channel untouched) and the BGRA8 target are the host's.
#include "system/system.hlsli"

// The vertices (buffer 0): 20 bytes each, TextRenderer.mm's `Vertex`: two floats of position (pixels from the top left),
// two floats of UV (the atlas's pixels) and four bytes of colour
ByteAddressBuffer vertices : SHADER_BUFFER(0);

// The target's size in pixels (buffer 1)
cbuffer TargetSize : SHADER_CBUFFER(1) {
    float2 size;
};

static const uint kVertexBytes = 20;
static const uint kUvOffset = 8;
static const uint kColorOffset = 16;

// The position is not invariant, as the Metal source's was (noinvariant in Shaders.cmake): no other draw meets these quads.
struct TextOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : TEXCOORD1;
};

TextOut vs_Text(uint id : SV_VertexID) {
    const uint offset = id * kVertexBytes;
    const float2 p = asfloat(vertices.Load2(offset));
    const uint packedColor = vertices.Load(offset + kColorOffset);
    TextOut o;
    o.position = float4(p.x / size.x * 2.0 - 1.0, 1.0 - p.y / size.y * 2.0, 0.0, 1.0);
    o.uv = asfloat(vertices.Load2(offset + kUvOffset));
    o.color = float4(uint4(packedColor & 0xFF, (packedColor >> 8) & 0xFF, (packedColor >> 16) & 0xFF, packedColor >> 24)) /
              255.0;  // uchar4
    return o;
}

// The glyph atlas (texture 0, 8 bits of coverage). The Metal source sampled it in pixel coordinates with a nearest filter
// (`sampler s(filter::nearest, coord::pixel)`): that is the texel under the UV, read here as a plain load (no sampler to bake).
Texture2D<float4> atlas : SHADER_TEXTURE(0);

float4 ps_Text(TextOut input) : SV_Target0 {
    return float4(input.color.rgb, input.color.a * atlas.Load(int3(int2(floor(input.uv)), 0)).r);
}
