// Environment maps captured at run time, after lighting/environmentLight.fx.
//
// An environment light without a baked cubemap gets one drawn at run time (0x4B13C0): the scene
// from the light's position into the six faces of a 128² A2R10G10B10 cube (the lit scene in the
// packed light-buffer units, before the post chain; zd/lighting/environmentLight.hlsl), four
// smaller levels blurred from it one after the other (tech_EnvFilter, EnvFilterMainPS), then each
// level copied into an A8R8G8B8 cube from a pool of ten with the light's colour, contrast and
// saturation (tech_EnvCopy), the texels along the face edges averaged with their neighbours across
// the edge (tech_EnvBlend2, tech_EnvBlend3; all three in EnvCopyMainPS). Their vertex shaders
// (EnvFilterMainVS, ...) are core/utils.hlsl's vs_Copy, the face direction computed per pixel.
// Renderer::captureEnvLight drives it.

#include "include/CommonReg.hlsli"

// vs_axisParam, ps_EnvFilterParam and ps_EnvParam
struct EnvFaceUniforms {
    float4 axisX, axisY, axisZ;  // vs_axisParam: the face's right, up and forward axes (0x4B1170)
    float4 filter;               // x: ps_EnvFilterParam.f4_Offset.x
    float4 envColor;             // ps_EnvParam.f4_EnvColor
    float4 contSat;              // ps_EnvParam.f4_ContSat: contrast, offset, saturation
    uint4 size;                  // x: the level's size in texels
};

ConstantBuffer<EnvFaceUniforms> face : SHADER_CBUFFER(0);
TextureCube<float4> source : SHADER_TEXTURE(0);
SamplerState samp : SHADER_SAMPLER(0);

// The direction a texel of the face looks along: ComputeScaledUV (uv x (2, -2) + (-1, 1)) on the
// face's axes, unnormalised like the original's.
float3 faceDirection(float2 uv) {
    const float2 s = uv * float2(2.0, -2.0) + float2(-1.0, 1.0);
    return face.axisX.xyz * s.x + face.axisY.xyz * s.y + face.axisZ.xyz;
}

// EnvFilterMainPS (PC cache): the texel's direction and 5 x 6 taps shifted along the world axes by
// f4_Offset.x x i / 2 (i = 0..4), summed and divided by 31.
float4 EnvFilterMainPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float3 d = faceDirection(uv);
    float4 sum = source.Sample(samp, d);
    for (int i = 0; i < 5; i++) {
        const float o = face.filter.x * float(i) * 0.5;
        sum += source.Sample(samp, float3(d.x - o, d.y, d.z));
        sum += source.Sample(samp, float3(d.x + o, d.y, d.z));
        sum += source.Sample(samp, float3(d.x, d.y + o, d.z));
        sum += source.Sample(samp, float3(d.x, d.y - o, d.z));
        sum += source.Sample(samp, float3(d.x, d.y, d.z + o));
        sum += source.Sample(samp, float3(d.x, d.y, d.z - o));
    }
    return sum * 0.0322581;
}

// EnvCopyMainPS over the face, then EnvBlend2MainPS over each one-texel strip along an edge and
// EnvBlend3MainPS over each corner texel (0x4B1CC0 draws them in that order): the texel's
// direction and its mirror images across the planes between this face and the neighbours
// (normalize(+-axis - forward), f4_PlaneSym1/2), averaged; then contrast (x) and offset (y),
// saturation about the mean (z) and the colour.
float4 EnvCopyMainPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float3 d = faceDirection(uv);
    const uint2 px = uint2(position.xy);
    const uint last = face.size.x - 1;
    float3 planes[2];
    uint count = 0;
    if (px.y == 0) planes[count++] = normalize(face.axisY.xyz - face.axisZ.xyz);
    else if (px.y == last) planes[count++] = normalize(-face.axisY.xyz - face.axisZ.xyz);
    if (px.x == 0) planes[count++] = normalize(-face.axisX.xyz - face.axisZ.xyz);
    else if (px.x == last) planes[count++] = normalize(face.axisX.xyz - face.axisZ.xyz);
    float3 c = source.Sample(samp, d).rgb;
    for (uint k = 0; k < count; k++) c += source.Sample(samp, d - planes[k] * (2.0 * dot(d, planes[k]))).rgb;
    c = c * (face.contSat.x / float(count + 1)) + face.contSat.y;
    const float mean = dot(c, float3(0.333333, 0.333333, 0.333333));
    c = lerp(float3(mean, mean, mean), c, face.contSat.z);
    return float4(c * face.envColor.rgb, 1.0);
}
