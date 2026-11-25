#include "system/system.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
Texture2D<float> depth : SHADER_TEXTURE(1);
Texture2D<float4> tv : SHADER_TEXTURE(2);
cbuffer DisplayViewFootprint : SHADER_CBUFFER(0) {
    float2 footprint;
};
//zd:sampler s20 filter=nearest mip=none address=clamp_to_edge
SamplerState pointSampler : SHADER_SAMPLER(20);

// A later display entry's view (the minimap's picture in picture) drawn into its rectangle of the
// frame. [I] The exe renders the view into its viewport at the viewport's size; the host renders it
// at the window's size and filters it down here (docs/deviations.md T222): a 4 x 4 box over the
// rectangle's pixel footprint (`footprint`, in the source's UV), each tap weighed by whether the view
// drew there (its depth below the clear's 1). Where it drew nothing the rectangle shows the TV view's
// image (`tv`, read at the pixel), as the exe's shared targets keep the TV view's there
// (docs/deviations.md T250).
float4 ps_DisplayView(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float3 colour = 0;
    float coverage = 0;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            const float2 tap = uv + (float2(i, j) + 0.5 - 2.0) * 0.25 * footprint;
            const float drawn = depth.Sample(pointSampler, tap) < 1.0 ? 1.0 : 0.0;
            colour += source.Sample(pointSampler, tap).rgb * drawn;
            coverage += drawn;
        }
    }
    const float3 behind = tv.Load(int3(uint2(position.xy), 0)).rgb;
    // `mad`: the Metal source's expression is fused around the product `behind * (...)`, which a plain sum and product
    // here would not be (shader-rewrite.md, 2.3)
    return float4(mad(behind, 1.0 - coverage / 16.0, colour / 16.0), 1.0);
}
