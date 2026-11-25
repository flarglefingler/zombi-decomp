// After postprocess/postprocess_utils.fx: the log blur, which the bloom runs 8 times at quarter
// size (postprocess.md, Bloom).

#include "system/system.hlsli"
#include "postprocess/postprocess.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
SamplerState samp : SHADER_SAMPLER(0);

// PS_LogBlur (tech_LogBlur; its VS_LogBlur is core/utils.hlsl's vs_Copy): the centre weighted
// (1 - w), three taps (+offset, +/-offset/2) at w/3 each; rgb and alpha have their own w.
float4 PS_LogBlur(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float2 off = pass.params.xy;
    float4 centerWeight = saturate(1.0 - pass.params.zw).xxxy;
    float4 coefs = (pass.params.zw / 3.0).xxxy;
    float4 color = centerWeight * source.Sample(samp, uv);
    color += coefs * source.Sample(samp, uv + 0.5 * off);
    color += coefs * source.Sample(samp, uv - 0.5 * off);
    color += coefs * source.Sample(samp, uv + off);
    return color;
}
