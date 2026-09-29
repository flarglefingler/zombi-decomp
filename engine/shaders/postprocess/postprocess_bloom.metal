// postprocess/postprocess_bloom.fx (brightpass) and PS_LogBlur: bloom at quarter size
// (postprocess.md, Bloom). The PC build renders it with USE_RGB10A2: the buffers hold
// colour / MAX_RGB10A2_RANGE, and PS_Main adds them without unpacking.

#include "include/postprocess.h"

// PS_BloomBrightpass (USE_RGB10A2): the max of the centre and four diagonal neighbours,
// luminance in alpha, then everything at or under the threshold dropped.
fragment float4 fs_bloom_brightpass(QuadOut in [[stage_in]],
                                    constant BloomPass& pass [[buffer(2)]],
                                    texture2d<float> source [[texture(0)]],
                                    sampler samp [[sampler(0)]]) {
    float2 d = pass.params.xy;
    float4 c = source.sample(samp, in.uv);
    float4 c0 = max(source.sample(samp, in.uv + float2(-d.x, -d.y)), source.sample(samp, in.uv + float2(-d.x, d.y)));
    float4 c1 = max(source.sample(samp, in.uv + float2(d.x, -d.y)), source.sample(samp, in.uv + float2(d.x, d.y)));
    c = max(c, max(c0, c1));
    c.a = dot(c.rgb, kLumVector);
    float4 t = pass.threshold / kMaxRgb10a2Range;
    return select(float4(0.0), c, c > t) * pass.params.z;  // z: the bloom feedback's blend factor
}

// PS_LogBlur: the centre weighted (1 - w), three taps (+offset, +/-offset/2) at w/3 each;
// rgb and alpha have their own w.
fragment float4 fs_bloom_blur(QuadOut in [[stage_in]],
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
