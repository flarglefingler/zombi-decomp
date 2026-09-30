// After include/ShadowsHelper.fxh: fetching the shadow maps.
#pragma once

#include "system/system.h"

// fFetchShadowMapLod: one hardware-compared bilinear tap. The reference depth is the lookup's
// own: no bias in the compare. The map sits in the corner of its slice (renderShadowMaps); the
// taps clamp to it, as the original's clamp sampler does on its own texture.
static float shadowTap(depth2d_array<float> shadowMaps, sampler shadowSampler, uint slice, float2 texel,
                       float resolution, float depth) {
    const float2 uv = clamp(texel, 0.5, resolution - 0.5) / float2(shadowMaps.get_width(), shadowMaps.get_height());
    return shadowMaps.sample_compare(shadowSampler, uv, slice, depth);
}
