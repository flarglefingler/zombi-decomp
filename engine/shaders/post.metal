// Tone mapping, after postprocess/hdr_Rendering.fx (ps_FinalRendering with b_UseToneMap):
// Reinhard with a white point on the luminance of the Yxy colour. Then the parts of
// postprocess/postprocess_main.fx (PS_Main) that are decoded, in its order: noise,
// desaturation, colour remap, vignette (by default the noise goes after the remap, see
// deviations.md #3). Bloom, stars, lens effects and the blue shift aren't done yet. Output
// stays in gamma space, like the original.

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

// A 16-texel remap texture read with linear filtering at the original's coordinate,
// (c + 0.5/16) * 15/16 (slightly off the texel centres; see known-bugs.md).
static float remapChannel(constant FrameUniforms& frame, float c, int channel) {
    float u = (c + 0.5 / 16.0) * (15.0 / 16.0);
    float t = clamp(u * 16.0 - 0.5, 0.0, 15.0);
    int i0 = int(floor(t));
    int i1 = min(i0 + 1, 15);
    return mix(frame.remap[i0][channel], frame.remap[i1][channel], t - float(i0));
}

fragment float4 fs_tonemap(QuadOut in [[stage_in]],
                           constant FrameUniforms& frame [[buffer(1)]],
                           texture2d<float> hdr [[texture(0)]],
                           texture2d<float> noise [[texture(1)]],
                           texture2d<float> vignette [[texture(2)]],
                           sampler samp [[sampler(0)]],
                           sampler clampSamp [[sampler(1)]]) {
    float3 hdrColor = hdr.read(uint2(in.position.xy)).rgb;
    if (frame.counts.y != 0) return float4(saturate(hdrColor), 1.0);  // debug views: raw buffer
    float3 color = frame.exposure.z > 0.0 ? hdrColor : toneMap(hdrColor, frame);

    // ENABLE_NOISE: f4_NoiseParams.x * tex + f4_NoiseParams.y. By default it's added after the
    // colour remap instead, so steep remap curves don't multiply it (deviations.md #3).
    float3 grain = 0.0;
    if (frame.post.y > 0.0) {
        float2 uv = in.uv * frame.noiseTransform.xy + frame.noiseTransform.zw;
        grain = frame.post.y * noise.sample(samp, uv).rgb + frame.post.z;
    }
    bool grainAfterRemap = frame.counts.z != 0;
    if (!grainAfterRemap) color += grain;
    // ENABLE_DESAT (linear, so the moved grain gets the same desaturation)
    if (frame.post.x != 1.0) {
        color = mix(float3(dot(color, kLumVector)), color, frame.post.x);
        grain = mix(float3(dot(grain, kLumVector)), grain, frame.post.x);
    }
    // ENABLE_COLOREMAP
    if (frame.post.w > 0.0) {
        color = float3(remapChannel(frame, color.r, 0), remapChannel(frame, color.g, 1), remapChannel(frame, color.b, 2));
    }
    if (grainAfterRemap) color += grain;
    // ENABLE_VIGNETTING
    if (frame.vignette.w > 0.0) {
        float4 image = vignette.sample(clampSamp, in.uv);
        float alpha = image.a * frame.vignette.y + frame.vignette.z;
        color = mix(color, image.rgb, saturate(alpha * frame.vignette.w));
    }
    return float4(saturate(color), 1.0);
}
