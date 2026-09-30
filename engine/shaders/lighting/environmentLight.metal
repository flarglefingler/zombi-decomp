// Environment maps captured at run time, after lighting/environmentLight.fx.
//
// An environment light without a baked cubemap gets one drawn at run time (0x4B13C0): the scene
// from the light's position into the six faces of a 128² A2R10G10B10 cube (the lit scene in the
// packed light-buffer units, before the post chain; fs_env_pack), four smaller levels blurred
// from it one after the other (tech_EnvFilter, fs_env_filter), then each level copied into an
// A8R8G8B8 cube from a pool of ten with the light's colour, contrast and saturation
// (tech_EnvCopy), the texels along the face edges averaged with their neighbours across the edge
// (tech_EnvBlend2, tech_EnvBlend3; all three in fs_env_copy). Renderer::captureEnvLight drives it.

#include "include/common.h"

struct EnvFaceUniforms {
    float4 axisX, axisY, axisZ;  // vs_axisParam: the face's right, up and forward axes (0x4B1170)
    float4 filter;               // x: ps_EnvFilterParam.f4_Offset.x
    float4 envColor;             // ps_EnvParam.f4_EnvColor
    float4 contSat;              // ps_EnvParam.f4_ContSat: contrast, offset, saturation
    uint4 size;                  // x: the level's size in texels
};

// The direction a texel of the face looks along: ComputeScaledUV (uv x (2, -2) + (-1, 1)) on the
// face's axes, unnormalised like the original's.
static float3 faceDirection(constant EnvFaceUniforms& u, float2 uv) {
    const float2 s = uv * float2(2.0, -2.0) + float2(-1.0, 1.0);
    return u.axisX.xyz * s.x + u.axisY.xyz * s.y + u.axisZ.xyz;
}

// A face of the capture: the lit scene stored like the original's light buffer (colour / 4,
// clamped by the A2R10G10B10 format). The engine's camera is right-handed, so it sees each face
// mirrored left to right compared with the original's (left-handed) face cameras.
fragment float4 fs_env_pack(QuadOut in [[stage_in]], texture2d<float> scene [[texture(0)]]) {
    const uint2 px = uint2(in.position.xy);
    const float3 c = scene.read(uint2(scene.get_width() - 1 - px.x, px.y)).rgb;
    return float4(c / kMaxRgb10a2Range, 1.0);
}

// EnvFilterMainPS (PC cache): the texel's direction and 5 x 6 taps shifted along the world axes by
// f4_Offset.x x i / 2 (i = 0..4), summed and divided by 31.
fragment float4 fs_env_filter(QuadOut in [[stage_in]], constant EnvFaceUniforms& u [[buffer(0)]],
                              texturecube<float> source [[texture(0)]], sampler samp [[sampler(0)]]) {
    const float3 d = faceDirection(u, in.uv);
    float4 sum = source.sample(samp, d);
    for (int i = 0; i < 5; i++) {
        const float o = u.filter.x * float(i) * 0.5;
        sum += source.sample(samp, float3(d.x - o, d.y, d.z));
        sum += source.sample(samp, float3(d.x + o, d.y, d.z));
        sum += source.sample(samp, float3(d.x, d.y + o, d.z));
        sum += source.sample(samp, float3(d.x, d.y - o, d.z));
        sum += source.sample(samp, float3(d.x, d.y, d.z + o));
        sum += source.sample(samp, float3(d.x, d.y, d.z - o));
    }
    return sum * 0.0322581;
}

// EnvCopyMainPS over the face, then EnvBlend2MainPS over each one-texel strip along an edge and
// EnvBlend3MainPS over each corner texel (0x4B1CC0 draws them in that order): the texel's
// direction and its mirror images across the planes between this face and the neighbours
// (normalize(+-axis - forward), f4_PlaneSym1/2), averaged; then contrast (x) and offset (y),
// saturation about the mean (z) and the colour.
fragment float4 fs_env_copy(QuadOut in [[stage_in]], constant EnvFaceUniforms& u [[buffer(0)]],
                            texturecube<float> source [[texture(0)]], sampler samp [[sampler(0)]]) {
    const float3 d = faceDirection(u, in.uv);
    const uint2 px = uint2(in.position.xy);
    const uint last = u.size.x - 1;
    float3 planes[2];
    uint count = 0;
    if (px.y == 0) planes[count++] = normalize(u.axisY.xyz - u.axisZ.xyz);
    else if (px.y == last) planes[count++] = normalize(-u.axisY.xyz - u.axisZ.xyz);
    if (px.x == 0) planes[count++] = normalize(-u.axisX.xyz - u.axisZ.xyz);
    else if (px.x == last) planes[count++] = normalize(u.axisX.xyz - u.axisZ.xyz);
    float3 c = source.sample(samp, d).rgb;
    for (uint k = 0; k < count; k++) c += source.sample(samp, d - planes[k] * (2.0 * dot(d, planes[k]))).rgb;
    c = c * (u.contSat.x / float(count + 1)) + u.contSat.y;
    const float mean = dot(c, float3(0.333333));
    c = mix(float3(mean), c, u.contSat.z);
    return float4(c * u.envColor.rgb, 1.0);
}
