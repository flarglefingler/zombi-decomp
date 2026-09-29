// Tone mapping, after postprocess/hdr_Rendering.fx (ps_FinalRendering with b_UseToneMap):
// Reinhard with a white point on the luminance of the Yxy colour. Then bloom
// (postprocess_downscale.fx, postprocess_bloom.fx, postprocess_utils.fx; driven by 0x4BAC30),
// and the parts of postprocess/postprocess_main.fx (PS_Main) that are decoded, in its order:
// bloom merge, noise, desaturation, colour remap, vignette. Each runs only when the settings'
// effect mask switches it on (see the renderer). Stars, lens effects and the blue shift aren't
// done yet.
// Output stays in gamma space, like the original.
//
// The PC build renders the post chain with USE_RGB10A2 (0x4B87B0 sets it when view+0x268 is on,
// the default): the scene buffer holds colour / MAX_RGB10A2_RANGE. The bloom buffers keep those
// packed units and PS_Main adds them without unpacking, so the engine does the same.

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

// The scene the post chain reads (samp_SourceScene), in real units. Debug views pass the raw
// buffer through.
fragment float4 fs_scene(QuadOut in [[stage_in]],
                         constant FrameUniforms& frame [[buffer(1)]],
                         texture2d<float> hdr [[texture(0)]]) {
    float3 color = hdr.read(uint2(in.position.xy)).rgb;
    if (frame.counts.y != 0 || frame.exposure.z > 0.0) return float4(color, 1.0);
    return float4(toneMap(color, frame), 1.0);
}

// Per-pass constants for the bloom passes.
struct BloomPass {
    float4 params;     // f4_LogBlurParams: xy offset (uv), zw weights (rgb, alpha); brightpass: xy texel size
    float4 threshold;  // f4_Threshold
    float4 texel;      // xy: the source's texel size
};

// PS_Downscale4x4: four bilinear taps one source texel from the centre, averaged (a 4x4 box).
// Packs the result like the RGB10A2 scene buffer.
fragment float4 fs_bloom_downscale(QuadOut in [[stage_in]],
                                   constant BloomPass& pass [[buffer(2)]],
                                   texture2d<float> scene [[texture(0)]],
                                   sampler samp [[sampler(0)]]) {
    float2 d = pass.texel.xy;
    float4 c = scene.sample(samp, in.uv + float2(-d.x, -d.y));
    c += scene.sample(samp, in.uv + float2(d.x, d.y));
    c += scene.sample(samp, in.uv + float2(-d.x, d.y));
    c += scene.sample(samp, in.uv + float2(d.x, -d.y));
    c /= 4.0;
    return float4(c.rgb / kMaxRgb10a2Range, c.a);
}

// PS_BloomBrightpass (USE_RGB10A2): the max of the centre and four diagonal neighbours,
// luminance in alpha, then everything at or under the threshold dropped.
fragment float4 fs_bloom_brightpass(QuadOut in [[stage_in]],
                                    constant BloomPass& pass [[buffer(2)]],
                                    texture2d<float> source [[texture(0)]],
                                    sampler samp [[sampler(0)]]) {
    float2 d = pass.params.xy;
    float4 c = source.sample(samp, in.uv);
    float4 c0 = max(source.sample(samp, in.uv + float2(-d.x, -d.y)), source.sample(samp, in.uv + float2(-d.x, d.y)));
    float4 c1 = max(source.sample(samp, in.uv + float2(d.x, -d.y)), source.sample(samp, in.uv + float2(d.x, d.y)));
    c = max(c, max(c0, c1));
    c.a = dot(c.rgb, kLumVector);
    float4 t = pass.threshold / kMaxRgb10a2Range;
    return select(float4(0.0), c, c > t);
}

// PS_LogBlur: the centre weighted (1 - w), three taps (+offset, +/-offset/2) at w/3 each;
// rgb and alpha have their own w.
fragment float4 fs_bloom_blur(QuadOut in [[stage_in]],
                              constant BloomPass& pass [[buffer(2)]],
                              texture2d<float> source [[texture(0)]],
                              sampler samp [[sampler(0)]]) {
    float2 off = pass.params.xy;
    float4 centerWeight = saturate(1.0 - pass.params.zw).xxxy;
    float4 coefs = (pass.params.zw / 3.0).xxxy;
    float4 color = centerWeight * source.sample(samp, in.uv);
    color += coefs * source.sample(samp, in.uv + 0.5 * off);
    color += coefs * source.sample(samp, in.uv - 0.5 * off);
    color += coefs * source.sample(samp, in.uv + off);
    return color;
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

fragment float4 fs_post(QuadOut in [[stage_in]],
                        constant FrameUniforms& frame [[buffer(1)]],
                        texture2d<float> scene [[texture(0)]],
                        texture2d<float> noise [[texture(1)]],
                        texture2d<float> vignette [[texture(2)]],
                        texture2d<float> bloom [[texture(3)]],
                        sampler samp [[sampler(0)]],
                        sampler clampSamp [[sampler(1)]]) {
    float3 color = scene.read(uint2(in.position.xy)).rgb;
    if (frame.counts.y != 0) return float4(saturate(color), 1.0);  // debug views: raw buffer

    // ENABLE_CHROMATIC_ABERRATION: green and blue sampled nearer the centre
    if (frame.chromatic.w > 0.0) {
        float2 uvG = (in.uv - 0.5) * frame.chromatic.x + 0.5;
        float2 uvB = (in.uv - 0.5) * frame.chromatic.y + 0.5;
        color = float3(scene.sample(clampSamp, in.uv).r, scene.sample(clampSamp, uvG).g, scene.sample(clampSamp, uvB).b);
    }

    // ENABLE_BLOOM: a screen blend, plus half the blurred luminance
    if (frame.bloom.x > 0.0) {
        float4 b = bloom.sample(clampSamp, in.uv);
        color = color + b.rgb - color * b.rgb + b.a / 2.0;
    }
    // ENABLE_NOISE: f4_NoiseParams.x * tex + f4_NoiseParams.y
    if (frame.post.y > 0.0) {
        float2 uv = in.uv * frame.noiseTransform.xy + frame.noiseTransform.zw;
        color += frame.post.y * noise.sample(samp, uv).rgb + frame.post.z;
    }
    // ENABLE_DESAT
    if (frame.post.x != 1.0) color = mix(float3(dot(color, kLumVector)), color, frame.post.x);
    // ENABLE_COLOREMAP
    if (frame.post.w > 0.0) {
        color = float3(remapChannel(frame, color.r, 0), remapChannel(frame, color.g, 1), remapChannel(frame, color.b, 2));
    }
    // ENABLE_VIGNETTING
    if (frame.vignette.w > 0.0) {
        float4 image = vignette.sample(clampSamp, in.uv);
        float alpha = image.a * frame.vignette.y + frame.vignette.z;
        color = mix(color, image.rgb, saturate(alpha * frame.vignette.w));
    }
    return float4(saturate(color), 1.0);
}
