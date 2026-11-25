// After postprocess/postprocess_downscale.fx: the post chain's half- and quarter-size scene.

#include "system/system.hlsli"
#include "postprocess/postprocess.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
//zd:sampler s20 filter=linear mip=none address=mirrored_repeat
SamplerState mirrorSampler : SHADER_SAMPLER(20);

// PS_Downscale2x2: slot 17's scene downscale (0x51C090), tech_Downscale2x2, one bilinear tap
// between four source texels (a 2x2 box; bilinear, mirror; its VS_Downscale2x2 is
// core/utils.hlsl's vs_Copy). params.x packs the full-size scene (1/4).
float4 PS_Downscale2x2(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float4 c = source.Sample(mirrorSampler, uv);
    return float4(c.rgb * pass.params.x, c.a);
}
