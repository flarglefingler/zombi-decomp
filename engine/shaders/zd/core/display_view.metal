#include <metal_stdlib>
using namespace metal;

struct QuadOut { float4 position [[position]]; float2 uv; };

// A later display entry's view (the minimap's picture in picture) drawn into its rectangle of the
// frame. [I] The exe renders the view into its viewport at the viewport's size; the host renders it
// at the window's size and filters it down here (docs/deviations.md T222): a 4 x 4 box over the
// rectangle's pixel footprint (`footprint`, in the source's UV), each tap weighed by whether the view
// drew there (its depth below the clear's 1). Where it drew nothing the rectangle shows the TV view's
// image (`tv`, read at the pixel), as the exe's shared targets keep the TV view's there
// (docs/deviations.md T250).
fragment float4 ps_DisplayView(QuadOut in [[stage_in]], texture2d<float> source [[texture(0)]],
                               depth2d<float> depth [[texture(1)]], texture2d<float> tv [[texture(2)]],
                               constant float2& footprint [[buffer(0)]]) {
    constexpr sampler point(filter::nearest, address::clamp_to_edge);
    float3 colour = 0;
    float coverage = 0;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            const float2 uv = in.uv + (float2(i, j) + 0.5 - 2.0) * 0.25 * footprint;
            const float drawn = depth.sample(point, uv) < 1.0 ? 1.0 : 0.0;
            colour += source.sample(point, uv).rgb * drawn;
            coverage += drawn;
        }
    }
    const float3 behind = tv.read(uint2(in.position.xy)).rgb;
    return float4(colour / 16.0 + behind * (1.0 - coverage / 16.0), 1.0);
}
