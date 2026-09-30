// After postprocess/postprocess_bloom.fx: the bloom's brightpass, at quarter size (postprocess.md,
// Bloom; the blur passes are postprocess_utils.metal's PS_LogBlur). The PC build renders it with
// USE_RGB10A2: the buffers hold colour / MAX_RGB10A2_RANGE, and PS_Main adds them without
// unpacking.

#include "system/system.h"
#include "postprocess/hdr.h"
#include "postprocess/postprocess.h"

// PS_BloomBrightpass (USE_RGB10A2; its VS_BloomBrightpass is core/utils.metal's vs_Copy): the max
// of the centre and four diagonal neighbours, luminance in alpha, then everything at or under the
// threshold dropped.
fragment float4 PS_BloomBrightpass(QuadOut in [[stage_in]],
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
