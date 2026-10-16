#include <metal_stdlib>
using namespace metal;

struct QuadOut { float4 position [[position]]; float2 uv; };

// A later display entry's view (the minimap's picture in picture) drawn into its rectangle of the
// frame. [I] The exe renders the view into its viewport at the viewport's size; the host renders it
// at the window's size and filters it down here (docs/deviations.md T222).
fragment float4 ps_DisplayView(QuadOut in [[stage_in]], texture2d<float> source [[texture(0)]]) {
    constexpr sampler linear(filter::linear, address::clamp_to_edge);
    return source.sample(linear, in.uv);
}
