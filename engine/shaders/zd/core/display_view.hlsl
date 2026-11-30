#include "system/system.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
Texture2D<float> depth : SHADER_TEXTURE(1);
Texture2D<float4> tv : SHADER_TEXTURE(2);

// A later display entry's view (the minimap's picture in picture) drawn into its rectangle of the
// frame. The view is drawn at the display's scale through the projection that places it in its
// rectangle (the exe's 0x48C9F0, docs/deviations.md T222), so each pixel of the rectangle is the view's own
// pixel at the same place; the pass is viewported to the rectangle and takes the pixel as it is. Each is weighed by
// whether the view drew there (its depth below the clear's 1); where it drew nothing the rectangle shows
// the TV view's image (`tv`, read at the pixel), as the exe's shared targets keep the TV view's there
// (docs/deviations.md T250).
float4 ps_DisplayView(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const int3 pixel = int3(uint2(position.xy), 0);
    const float drawn = depth.Load(pixel) < 1.0 ? 1.0 : 0.0;
    const float3 colour = source.Load(pixel).rgb * drawn;
    const float3 behind = tv.Load(pixel).rgb;
    // `mad`: the Metal source's expression is fused around the product `behind * (...)`, which a plain sum and product
    // here would not be (shader-rewrite.md, 2.3)
    return float4(mad(behind, 1.0 - drawn, colour), 1.0);
}
