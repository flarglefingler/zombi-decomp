// After postprocess/postprocess_bloom.fx: the bloom's brightpass, at quarter size (postprocess.md,
// Bloom; the blur passes are postprocess_utils.hlsl's PS_LogBlur). The PC build renders it with
// USE_RGB10A2: the buffers hold colour / MAX_RGB10A2_RANGE, and PS_Main adds them without
// unpacking.

#include "system/system.hlsli"
#include "postprocess/hdr.hlsli"
#include "postprocess/postprocess.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
SamplerState samp : SHADER_SAMPLER(0);

// PS_BloomBrightpass (USE_RGB10A2; its VS_BloomBrightpass is core/utils.hlsl's vs_Copy): the max
// of the centre and four diagonal neighbours, luminance in alpha, then everything at or under the
// threshold dropped.
float4 PS_BloomBrightpass(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float2 d = pass.params.xy;
    float4 c = source.Sample(samp, uv);
    float4 c0 = max(source.Sample(samp, uv + float2(-d.x, -d.y)), source.Sample(samp, uv + float2(-d.x, d.y)));
    float4 c1 = max(source.Sample(samp, uv + float2(d.x, -d.y)), source.Sample(samp, uv + float2(d.x, d.y)));
    c = max(c, max(c0, c1));
    c.a = dot(c.rgb, kLumVector);
    float4 t = pass.threshold / kMaxRgb10a2Range;
    return (c > t ? c : float4(0.0, 0.0, 0.0, 0.0)) * pass.params.z;  // z: the bloom feedback's blend factor
}
