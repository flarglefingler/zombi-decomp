// After postprocess/postprocess_utils.fx: the log blur, which the bloom runs 8 times at quarter
// size (postprocess.md, Bloom).

#include "system/system.h"
#include "postprocess/postprocess.h"

// PS_LogBlur (tech_LogBlur; its VS_LogBlur is core/utils.metal's vs_Copy): the centre weighted
// (1 - w), three taps (+offset, +/-offset/2) at w/3 each; rgb and alpha have their own w.
fragment float4 PS_LogBlur(QuadOut in [[stage_in]],
                           constant BloomPass& pass [[buffer(2)]],
                           texture2d<float> source [[texture(0)]],
                           sampler samp [[sampler(0)]]) {
    float2 off = pass.params.xy;
    float4 centerWeight = saturate(1.0 - pass.params.zw).xxxy;
    float4 coefs = (pass.params.zw / 3.0).xxxy;
    float4 color = centerWeight * source.sample(samp, in.uv);
    color += coefs * source.sample(samp, in.uv + 0.5 * off);
    color += coefs * source.sample(samp, in.uv - 0.5 * off);
    color += coefs * source.sample(samp, in.uv + off);
    return color;
}
