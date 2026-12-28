#include "system/system.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
Texture2D<float> sceneDepth : SHADER_TEXTURE(1);
SamplerState linearClamp : SHADER_SAMPLER(0);
cbuffer EyeResolve : SHADER_CBUFFER(0) {
    float2 sourceSize;
    float inverseGamma;
};

struct Resolved {
    float4 color : SV_Target0;
    float depth : SV_Depth;
};

// Ours, not the game's (a ZD_VR build, docs/after-finishing/vr.md): a view drawn smaller than the eye's image, onto that image
// with the display's gamma. A Catmull-Rom filter (its corners left out: five bilinear reads), which keeps the edges that a
// bilinear one blurs, held between the four nearest pixels so that it does not ring; at the image's own size it is a copy. The
// depth is the nearest pixel's, for what is drawn over the eye.
Resolved ps_EyeResolve(float4 position : SV_Position, float2 uv : TEXCOORD0) {
    const float2 pixel = uv * sourceSize;
    const float2 middle = floor(pixel - 0.5) + 0.5;
    const float2 f = pixel - middle;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const float2 w3 = f * f * (-0.5 + 0.5 * f);
    const float2 w12 = w1 + w2;
    const float2 texel = 1.0 / sourceSize;
    const float2 near = (middle - 1.0) * texel;
    const float2 centre = (middle + w2 / w12) * texel;
    const float2 far = (middle + 2.0) * texel;

    float4 sum = float4(source.SampleLevel(linearClamp, centre, 0).rgb, 1.0) * (w12.x * w12.y);
    sum += float4(source.SampleLevel(linearClamp, float2(centre.x, near.y), 0).rgb, 1.0) * (w12.x * w0.y);
    sum += float4(source.SampleLevel(linearClamp, float2(centre.x, far.y), 0).rgb, 1.0) * (w12.x * w3.y);
    sum += float4(source.SampleLevel(linearClamp, float2(near.x, centre.y), 0).rgb, 1.0) * (w0.x * w12.y);
    sum += float4(source.SampleLevel(linearClamp, float2(far.x, centre.y), 0).rgb, 1.0) * (w3.x * w12.y);

    const int2 last = int2(sourceSize) - 1;
    const int2 corner = int2(middle);
    const float3 a = source.Load(int3(clamp(corner, 0, last), 0)).rgb;
    const float3 b = source.Load(int3(clamp(corner + int2(1, 0), 0, last), 0)).rgb;
    const float3 c = source.Load(int3(clamp(corner + int2(0, 1), 0, last), 0)).rgb;
    const float3 d = source.Load(int3(clamp(corner + int2(1, 1), 0, last), 0)).rgb;
    const float3 color = clamp(sum.rgb / sum.a, min(min(a, b), min(c, d)), max(max(a, b), max(c, d)));

    Resolved result;
    result.color = float4(pow(saturate(color), float3(inverseGamma, inverseGamma, inverseGamma)), 1.0);
    result.depth = sceneDepth.Load(int3(clamp(int2(pixel), 0, last), 0));
    return result;
}
