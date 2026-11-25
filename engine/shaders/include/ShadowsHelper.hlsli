// After include/ShadowsHelper.fxh: fetching the shadow maps.
#ifndef ZD_SHADOWS_HELPER_HLSLI
#define ZD_SHADOWS_HELPER_HLSLI

// fFetchShadowMapLod: one hardware-compared bilinear tap (the sampler's compare function is the host's: a
// SamplerComparisonState). The reference depth is the lookup's own: no bias in the compare. The map sits in the corner
// of its slice (renderShadowMaps); the taps clamp to it, as the original's clamp sampler does on its own texture.
float shadowTap(Texture2DArray<float> shadowMaps, SamplerComparisonState shadowSampler, uint slice, float2 texel,
                float resolution, float depth) {
    uint width, height, slices;
    shadowMaps.GetDimensions(width, height, slices);
    const float2 uv = clamp(texel, 0.5, resolution - 0.5) / float2(width, height);
    return shadowMaps.SampleCmp(shadowSampler, float3(uv, slice), depth);
}

#endif
