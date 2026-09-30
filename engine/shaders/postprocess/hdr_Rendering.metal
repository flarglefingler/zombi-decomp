// The scene the post chain reads, after postprocess/hdr_Rendering.fx. The PC build never draws
// its tone map (postprocess.md, Tone mapping); ZD_TONEMAP=1 brings back the Reinhard stand-in
// for comparison.

#include "include/CommonReg.h"
#include "postprocess/hdr.h"

static float3 rgbToXyz(float3 c) {
    return float3(dot(float3(0.5141364, 0.3238786, 0.16036376), c),
                  dot(float3(0.265068, 0.67023428, 0.06409157), c),
                  dot(float3(0.0241188, 0.1228178, 0.84442666), c));
}

static float3 xyzToRgb(float3 c) {
    return float3(dot(float3(2.5651, -1.1665, -0.3986), c),
                  dot(float3(-1.0217, 1.9777, 0.0439), c),
                  dot(float3(0.0753, -0.2543, 1.1892), c));
}

static float3 toneMap(float3 color, constant FrameUniforms& frame) {
    float3 xyz = rgbToXyz(color);
    float sum = xyz.x + xyz.y + xyz.z;
    if (sum <= 1e-6) return 0.0;
    float3 yxy = float3(xyz.y, xyz.x / sum, xyz.y / sum);
    float lp = frame.exposure.x * yxy.x;
    float white = frame.exposure.y;
    yxy.x = (lp * (1.0 + lp / (white * white))) / (1.0 + lp);
    xyz = float3(yxy.x * yxy.y / yxy.z, yxy.x, yxy.x * (1.0 - yxy.y - yxy.z) / yxy.z);
    return saturate(xyzToRgb(xyz));
}

// ps_FinalRendering (tech_FinalShading; its vs_Main_Quad is core/utils.metal's vs_Copy): the
// scene the post chain reads (samp_SourceScene), in real units. Debug views pass the raw buffer
// through.
fragment float4 ps_FinalRendering(QuadOut in [[stage_in]],
                                  constant FrameUniforms& frame [[buffer(1)]],
                                  texture2d<float> hdr [[texture(0)]]) {
    float3 color = hdr.read(uint2(in.position.xy)).rgb;
    if (frame.counts.y != 0) return float4(color, 1.0);
    // The PC's scene buffer is A2R10G10B10 holding colour / 4 (USE_RGB10A2), so the lit scene
    // tops out at 4.
    color = clamp(color, 0.0, kMaxRgb10a2Range);
    if (frame.exposure.z > 0.0) return float4(color, 1.0);
    return float4(toneMap(color, frame), 1.0);
}
