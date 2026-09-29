// Tone mapping, after postprocess/hdr_Rendering.fx (ps_FinalRendering with b_UseToneMap):
// Reinhard with a white point on the luminance of the Yxy colour. Bloom, stars and the
// blue shift aren't done yet. Output stays in gamma space, like the original.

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

fragment float4 fs_tonemap(QuadOut in [[stage_in]],
                           constant FrameUniforms& frame [[buffer(1)]],
                           texture2d<float> hdr [[texture(0)]]) {
    float3 color = hdr.read(uint2(in.position.xy)).rgb;
    float3 xyz = rgbToXyz(color);
    float sum = xyz.x + xyz.y + xyz.z;
    if (sum <= 1e-6) return float4(0.0, 0.0, 0.0, 1.0);
    float3 yxy = float3(xyz.y, xyz.x / sum, xyz.y / sum);
    float lp = frame.exposure.x * yxy.x;
    float white = frame.exposure.y;
    yxy.x = (lp * (1.0 + lp / (white * white))) / (1.0 + lp);
    xyz = float3(yxy.x * yxy.y / yxy.z, yxy.x, yxy.x * (1.0 - yxy.y - yxy.z) / yxy.z);
    return float4(saturate(xyzToRgb(xyz)), 1.0);
}
