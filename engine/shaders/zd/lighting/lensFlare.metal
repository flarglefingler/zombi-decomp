// Ours, for lighting/lensFlare.metal: work the original does on the CPU (the flares' eased
// visibility, from the occlusion queries' results) or not at all (restoring the lens dirt,
// deviations.md #3), done on the GPU. No .fx counterpart.

#include "system/system.h"

struct FlareVisibilityIn {
    float fade;         // distance fades (flare flags 2 and 4)
    float smoothing;    // +0x3C
    float intensity;    // +0x4C
    uint first;         // flag 0x40: take the new value at once
    uint flare;
};

// 0xC13C60: v = ((query * fades - v) * smoothing + v) * intensity, or query * fades * intensity
// on the first frame. The intensity is applied to the stored value every frame, as in the
// original, so a flare below full intensity settles lower than its first frame. The occlusion
// queries (lighting/lensFlare.metal PS_LensFlare_OcclQuery) filled the hits.
kernel void cs_flare_visibility(constant FlareVisibilityIn& in [[buffer(2)]],
                                device float* state [[buffer(3)]],
                                device const uint* hits [[buffer(4)]]) {
    float target = (hits[in.flare] != 0 ? 1.0 : 0.0) * in.fade;
    float v = state[in.flare];
    state[in.flare] = in.first != 0 ? target * in.intensity : ((target - v) * in.smoothing + v) * in.intensity;
}

// deviations.md #3, once per dirt texture: read it as stored (as the PC does, so it reaches at
// most 20/255, 8%); PS_LensFlare_Render stretches its 0..20/255 to the full range. Its faint haze
// only has a few levels, so a 16-tap blur over about 6 texels smooths the steps.
kernel void cs_restore_lens_dirt(texture2d<float> dirt [[texture(0)]],
                                 texture2d<float, access::write> restored [[texture(1)]],
                                 sampler samp [[sampler(0)]],
                                 uint2 gid [[thread_position_in_grid]]) {
    const uint2 size = uint2(restored.get_width(), restored.get_height());
    if (any(gid >= size)) return;
    const float2 texel = 1.0 / float2(size);
    const float2 uv = (float2(gid) + 0.5) * texel;
    float4 raw = 0.0;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            raw += dirt.sample(samp, uv + (float2(x, y) - 1.5) * texel * 1.5, level(0.0));
    raw /= 16.0;
    // DXT1 keeps green at 6 bits and red and blue at 5, so the texture's faint haze (1-2/255)
    // only survived in green. Below about 6/255 the colour isn't trustworthy: those texels
    // become grey at their brightest channel.
    float level = max(raw.r, max(raw.g, raw.b));
    float trust = saturate((level * 255.0 - 2.0) / 4.0);
    raw.rgb = mix(float3(level), raw.rgb, trust);
    restored.write(raw, gid);
}
