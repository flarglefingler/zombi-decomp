// Ours, for lighting/lensFlare.hlsl: work the original does on the CPU (the flares' eased
// visibility, from the occlusion queries' results) or not at all (restoring the lens dirt,
// deviations.md #3), done on the GPU. No .fx counterpart.

#include "system/system.hlsli"

struct FlareVisibilityIn {
    float fade;       // distance fades (flare flags 2 and 4)
    float smoothing;  // +0x3C
    float intensity;  // +0x4C
    uint first;       // flag 0x40: take the new value at once
    uint flare;
};

ConstantBuffer<FlareVisibilityIn> visibilityIn : SHADER_CBUFFER(2);
RWStructuredBuffer<float> state : SHADER_RWBUFFER(3);
StructuredBuffer<uint> hits : SHADER_BUFFER(4);

// 0xC13C60: v = ((query * fades - v) * smoothing + v) * intensity, or query * fades * intensity
// on the first frame. The intensity is applied to the stored value every frame, as in the
// original, so a flare below full intensity settles lower than its first frame. The occlusion
// queries (lighting/lensFlare.hlsl PS_LensFlare_OcclQuery) filled the hits.
[numthreads(1, 1, 1)] void cs_flare_visibility() {
    const float target = (hits[visibilityIn.flare] != 0 ? 1.0 : 0.0) * visibilityIn.fade;
    const float v = state[visibilityIn.flare];
    state[visibilityIn.flare] = visibilityIn.first != 0
                                    ? target * visibilityIn.intensity
                                    : ((target - v) * visibilityIn.smoothing + v) * visibilityIn.intensity;
}

Texture2D<float4> dirt : SHADER_TEXTURE(0);
RWTexture2D<float4> restored : SHADER_RWTEXTURE(1);
SamplerState samp : SHADER_SAMPLER(0);

// deviations.md #3, once per dirt texture: read it as stored (as the PC does, so it reaches at
// most 20/255, 8%); PS_LensFlare_Render stretches its 0..20/255 to the full range. Its faint haze
// only has a few levels, so a 16-tap blur over about 6 texels smooths the steps.
[numthreads(16, 16, 1)] void cs_restore_lens_dirt(uint2 gid : SV_DispatchThreadID) {
    uint width, height;
    restored.GetDimensions(width, height);
    const uint2 size = uint2(width, height);
    if (any(gid >= size)) return;
    const float2 texel = 1.0 / float2(size);
    const float2 uv = (float2(gid) + 0.5) * texel;
    float4 raw = 0.0;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            raw += dirt.SampleLevel(samp, uv + (float2(x, y) - 1.5) * texel * 1.5, 0.0);
    raw /= 16.0;
    // DXT1 keeps green at 6 bits and red and blue at 5, so the texture's faint haze (1-2/255)
    // only survived in green. Below about 6/255 the colour isn't trustworthy: those texels
    // become grey at their brightest channel.
    float level = max(raw.r, max(raw.g, raw.b));
    float trust = saturate((level * 255.0 - 2.0) / 4.0);
    raw.rgb = lerp(float3(level, level, level), raw.rgb, trust);
    restored[gid] = raw;
}
