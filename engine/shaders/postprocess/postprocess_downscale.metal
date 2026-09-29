// postprocess/postprocess_downscale.fx: the post chain's half- and quarter-size scene.

#include "include/postprocess.h"

// Slot 17's scene downscale (0x51C090): tech_Downscale2x2, one bilinear tap between four
// source texels (a 2x2 box; bilinear, mirror). params.x packs the full-size scene (1/4).
fragment float4 fs_downscale2x2(QuadOut in [[stage_in]],
                                constant BloomPass& pass [[buffer(2)]],
                                texture2d<float> source [[texture(0)]]) {
    constexpr sampler s(filter::linear, address::mirrored_repeat);
    float4 c = source.sample(s, in.uv);
    return float4(c.rgb * pass.params.x, c.a);
}
