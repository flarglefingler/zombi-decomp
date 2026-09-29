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
    if (frame.counts.y != 0) return float4(color, 1.0);
    // The PC's scene buffer is A2R10G10B10 holding colour / 4 (USE_RGB10A2), so the lit scene
    // tops out at 4.
    color = clamp(color, 0.0, kMaxRgb10a2Range);
    if (frame.exposure.z > 0.0) return float4(color, 1.0);
    return float4(toneMap(color, frame), 1.0);
}

// Per-pass constants for the bloom passes.
struct BloomPass {
    float4 params;     // f4_LogBlurParams: xy offset (uv), zw weights (rgb, alpha); brightpass: xy texel size
    float4 threshold;  // f4_Threshold
    float4 texel;      // xy: the source's texel size
};

// Slot 17's scene downscale (0x51C090): tech_Downscale2x2, one bilinear tap between four
// source texels (a 2x2 box; bilinear, mirror). params.x packs the full-size scene (1/4).
fragment float4 fs_downscale2x2(QuadOut in [[stage_in]],
                                constant BloomPass& pass [[buffer(2)]],
                                texture2d<float> source [[texture(0)]]) {
    constexpr sampler s(filter::linear, address::mirrored_repeat);
    float4 c = source.sample(s, in.uv);
    return float4(c.rgb * pass.params.x, c.a);
}

// View-space depth like GBufferZRead on PC: the G-buffer normal target's w, view z in metres.
// Where nothing was drawn the original reads its cleared target (taken as 0; not verified).
static float viewDepth(constant FrameUniforms& frame, depth2d<float> depth, float2 uv) {
    uint2 size = uint2(depth.get_width(), depth.get_height());
    uint2 px = min(uint2(uv * float2(size)), size - 1);
    float z = depth.read(px);
    if (z >= 1.0) return 0.0;
    float4 wp = frame.invViewProj * float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, z, 1.0);
    return dot(wp.xyz / wp.w - frame.cameraPos.xyz, frame.cameraForward.xyz);
}

// PS_DOF_FirstPass: the unpacked half-size scene (clamped to 1 by the A8R8G8B8 target), and in
// alpha 0.5 * near + 0.5 * far: 0 full near blur, 0.5 sharp, 1 full far blur.
fragment float4 fs_dof_first(QuadOut in [[stage_in]],
                             constant FrameUniforms& frame [[buffer(1)]],
                             constant BloomPass& pass [[buffer(2)]],
                             texture2d<float> source [[texture(0)]],
                             depth2d<float> depth [[texture(1)]]) {
    constexpr sampler s(filter::linear, address::mirrored_repeat);
    float d = viewDepth(frame, depth, in.uv);
    float2 nearFar = saturate(pass.params.xz * d + pass.params.yw);
    float4 c = source.sample(s, in.uv);
    return float4(saturate(c.rgb * kMaxRgb10a2Range), 0.5 * nearFar.x + 0.5 * nearFar.y);
}

// PS_DOF_BorderPass: the smallest blur amount of the centre and four point taps, blended back
// toward the centre's (spreads near blur over edges).
fragment float4 fs_dof_border(QuadOut in [[stage_in]],
                              constant BloomPass& pass [[buffer(2)]],
                              texture2d<float> source [[texture(0)]]) {
    constexpr sampler s(filter::nearest, address::clamp_to_edge);
    float2 o1 = pass.params.xy, o2 = pass.params.zw;
    float4 c = source.sample(s, in.uv);
    float m = min(min(source.sample(s, in.uv + o1).a, source.sample(s, in.uv - o1).a),
                  min(source.sample(s, in.uv + o2).a, source.sample(s, in.uv - o2).a));
    m = min(m, c.a);
    return float4(c.rgb, mix(m, c.a, saturate(4.0 * m)));
}

// PS_DOF_BlurPass: four bilinear taps at the corners of +/-params.xy, averaged.
fragment float4 fs_dof_blur(QuadOut in [[stage_in]],
                            constant BloomPass& pass [[buffer(2)]],
                            texture2d<float> source [[texture(0)]]) {
    constexpr sampler s(filter::linear, address::mirrored_repeat);
    float2 o = pass.params.xy;
    float4 c = source.sample(s, in.uv + o) + source.sample(s, in.uv - o) + source.sample(s, in.uv + float2(o.x, -o.y)) +
               source.sample(s, in.uv + float2(-o.x, o.y));
    return c * 0.25;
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
    return select(float4(0.0), c, c > t) * pass.params.z;  // z: the bloom feedback's blend factor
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

// Lens flares (lighting/lensFlare.fx, drawn by 0xC13C60 into a half-size buffer). One quad per
// flare element; the CPU works out its centre, size, rotation and colour like the original.
// Visibility comes from an occlusion query on the flare's box, as in the original.
struct FlareElement {
    float4 centerHalf;  // xy: centre (screen uv, y up); z: half width before the screen aspect; w: half height
    float4 rotation;    // x cos, y sin; z: 1 = UVs flipped (flag 1, left half); w: screen width / height
    float4 color;       // PS_LensFlareParams.color
    float4 dirt;        // x: 1 = USE_DIRT_TEXTURE; y: 1 = restore the PC's crushed dirt (raw texture), z: its scale
    uint flare;         // index into the visibility buffer
};

struct FlareVisibilityIn {
    float fade;         // distance fades (flare flags 2 and 4)
    float smoothing;    // +0x3C
    float intensity;    // +0x4C
    uint first;         // flag 0x40: take the new value at once
    uint flare;
};

struct FlareQuery {
    float4 box[8];      // corners, world space
    uint flare;
};

struct FlareOut {
    float4 position [[position]];
    float2 uv;
    float2 dirtUV;
    float visibility;
};

// The occlusion query (tech_LensFlare_OcclQuery): the flare's box, drawn with the depth test
// against the scene and no writes. Any fragment that survives marks the flare visible.
constant uchar kBoxTriangles[36] = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                    2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};

vertex float4 vs_flare_query(uint vid [[vertex_id]],
                             constant FrameUniforms& frame [[buffer(1)]],
                             constant FlareQuery& q [[buffer(2)]]) {
    return frame.viewProj * q.box[kBoxTriangles[vid]];
}

[[early_fragment_tests]] fragment void fs_flare_query(constant FlareQuery& q [[buffer(2)]],
                                                      device atomic_uint* hits [[buffer(3)]]) {
    atomic_store_explicit(&hits[q.flare], 1u, memory_order_relaxed);
}

// 0xC13C60: v = ((query * fades - v) * smoothing + v) * intensity, or query * fades * intensity
// on the first frame. The intensity is applied to the stored value every frame, as in the
// original, so a flare below full intensity settles lower than its first frame.
kernel void cs_flare_visibility(constant FlareVisibilityIn& in [[buffer(2)]],
                                device float* state [[buffer(3)]],
                                device const uint* hits [[buffer(4)]]) {
    float target = (hits[in.flare] != 0 ? 1.0 : 0.0) * in.fade;
    float v = state[in.flare];
    state[in.flare] = in.first != 0 ? target * in.intensity : ((target - v) * in.smoothing + v) * in.intensity;
}

vertex FlareOut vs_flare(uint vid [[vertex_id]],
                         constant FlareElement& e [[buffer(2)]],
                         device const float* visibility [[buffer(3)]]) {
    float2 q = float2((vid & 1) ? 1.0 : -1.0, (vid & 2) ? 1.0 : -1.0);
    float2 p = q * e.centerHalf.zw;
    float2 r = float2(p.x * e.rotation.x + p.y * e.rotation.y, -p.x * e.rotation.y + p.y * e.rotation.x);
    r.x /= e.rotation.w;
    float2 uv = e.centerHalf.xy + r;
    FlareOut out;
    out.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    float2 t = q * 0.5 + 0.5;
    out.uv = e.rotation.z > 0.0 ? float2(1.0 - t.x, t.y) : float2(t.x, 1.0 - t.y);
    out.dirtUV = uv;  // screen position with y up, as the original samples it (so the image is flipped)
    out.visibility = visibility[e.flare];
    return out;
}

fragment float4 fs_flare(FlareOut in [[stage_in]],
                         constant FlareElement& e [[buffer(2)]],
                         texture2d<float> sprite [[texture(1)]],
                         texture2d<float> dirt [[texture(2)]],
                         sampler samp [[sampler(0)]]) {
    float4 color = sprite.sample(samp, in.uv);
    if (e.dirt.x > 0.0) {  // USE_DIRT_TEXTURE
        float4 d;
        if (e.dirt.y > 0.0) {
            // deviations.md #3: read the dirt texture as stored (the PC decodes it as sRGB,
            // which leaves at most 0.7%) and stretch its 0..20/255 to the full range. Its faint
            // haze only has a few levels, so a 16-tap blur over about 6 texels smooths the steps.
            float2 texel = 1.0 / float2(dirt.get_width(), dirt.get_height());
            float4 raw = 0.0;
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++)
                    raw += dirt.sample(samp, in.dirtUV + (float2(x, y) - 1.5) * texel * 1.5);
            raw /= 16.0;
            // DXT1 keeps green at 6 bits and red and blue at 5, so the texture's faint haze
            // (1-2/255) only survived in green. Below about 6/255 the colour isn't trustworthy:
            // those texels become grey at their brightest channel.
            float level = max(raw.r, max(raw.g, raw.b));
            float trust = saturate((level * 255.0 - 2.0) / 4.0);
            raw.rgb = mix(float3(level), raw.rgb, trust);
            d = float4(raw.rgb * e.dirt.z, raw.a);
        } else {
            d = dirt.sample(samp, in.dirtUV);
        }
        color *= d;
    }
    color *= e.color;
    color.a *= in.visibility;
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
                        texture2d<float> lens [[texture(4)]],
                        depth2d<float> depth [[texture(5)]],
                        texture2d<float> dofTex [[texture(6)]],
                        sampler samp [[sampler(0)]],
                        sampler clampSamp [[sampler(1)]],
                        sampler wrapSamp [[sampler(2)]]) {
    float3 color = scene.read(uint2(in.position.xy)).rgb;
    if (frame.counts.y == 7) return float4(saturate(lens.sample(clampSamp, in.uv).rgb * 4.0), 1.0);  // flare buffer
    if (frame.counts.y != 0) return float4(saturate(color), 1.0);  // debug views: raw buffer

    // ENABLE_CHROMATIC_ABERRATION: green and blue sampled nearer the centre. Only here when
    // nothing else runs; otherwise it's the last pass (fs_chromatic).
    if (frame.chromatic.w > 0.0 && frame.chromatic.z == 0.0) {
        float2 uvG = (in.uv - 0.5) * frame.chromatic.x + 0.5;
        float2 uvB = (in.uv - 0.5) * frame.chromatic.y + 0.5;
        color = float3(scene.sample(clampSamp, in.uv).r, scene.sample(clampSamp, uvG).g, scene.sample(clampSamp, uvB).b);
    }

    // ENABLE_DOF: towards the blurred scene by 2 * |amount - 0.5|
    if (frame.dof.x > 0.0) {
        float4 d = dofTex.sample(wrapSamp, in.uv);
        color = mix(color, d.rgb, 2.0 * abs(d.a - 0.5));
    }

    // ENABLE_BLOOM: a screen blend, plus half the blurred luminance
    if (frame.bloom.x > 0.0) {
        float4 b = bloom.sample(wrapSamp, in.uv);  // packed units (colour / 4)
        // ENABLE_BLOOM_DEPTH_FOG: blend toward a colour ramped by the bloom, desaturated, by
        // view depth; the bloom itself is scaled.
        if (frame.bloom.z > 0.0) {
            float4 t = saturate(float4(b.rgb, viewDepth(frame, depth, in.uv)) * frame.fogCoef + frame.fogOffset);
            float3 fogColor = mix(float3(dot(t.rgb, kLumVector)), t.rgb, frame.fogParams.x);
            float f = pow(max(t.a, 1e-4), frame.fogParams.z) * frame.fogParams.w;
            color = mix(color, fogColor, f);
            b.rgb *= frame.fogParams.y;
        }
        color = color + b.rgb - color * b.rgb + b.a / 2.0;
    }
    // ENABLE_LENSFLARE: a screen blend
    if (frame.bloom.y > 0.0) {
        float3 l = lens.sample(clampSamp, in.uv).rgb;
        color = color + l - color * l;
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
    // ENABLE_FULLSCREENCOLOR (no PostProcessMask objects: the whole screen)
    if (frame.fullscreen.w > 0.0) color = mix(color, frame.fullscreen.rgb, frame.fullscreen.a);
    // ENABLE_VIGNETTING
    if (frame.vignette.w > 0.0) {
        float4 image = vignette.sample(clampSamp, in.uv);
        float alpha = image.a * frame.vignette.y + frame.vignette.z;
        color = mix(color, image.rgb, saturate(alpha * frame.vignette.w));
    }
    return float4(saturate(color), 1.0);
}

// Chromatic aberration as the post chain's last pass (0x522120): the finished image read again,
// green and blue nearer the centre (bilinear).
fragment float4 fs_chromatic(QuadOut in [[stage_in]],
                             constant FrameUniforms& frame [[buffer(1)]],
                             texture2d<float> source [[texture(0)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    float2 uvG = (in.uv - 0.5) * frame.chromatic.x + 0.5;
    float2 uvB = (in.uv - 0.5) * frame.chromatic.y + 0.5;
    return float4(saturate(float3(source.sample(s, in.uv).r, source.sample(s, uvG).g, source.sample(s, uvB).b)), 1.0);
}

// AA (slot 1, 0x51C710): PS_EdgeDetect marks pixels that differ from four half-texel
// neighbours by more than the threshold; PS_EdgeSmooth replaces those with the centre and
// four taps along the local gradient (a gradient filter from FXAA), the rest are copied
// (PS_CopyAA). The original does it in three draws with the stencil; one pass is the same.
fragment float4 fs_aa(QuadOut in [[stage_in]],
                      constant FrameUniforms& frame [[buffer(1)]],
                      texture2d<float> scene [[texture(0)]]) {
    constexpr sampler point(filter::nearest, address::clamp_to_edge);
    constexpr sampler bilinear(filter::linear, address::clamp_to_edge);
    const float2 px = frame.viewport.zw;
    const float2 uv = in.uv;
    const float3 c = scene.sample(point, uv).rgb;

    // PS_EdgeDetect: ED_vs_Param offsets (.5, 1), (1, -.5), (-.5, -1), (-1, .5) pixels
    float3 n = scene.sample(bilinear, uv + float2(0.5, 1.0) * px).rgb + scene.sample(bilinear, uv + float2(1.0, -0.5) * px).rgb +
               scene.sample(bilinear, uv + float2(-0.5, -1.0) * px).rgb + scene.sample(bilinear, uv + float2(-1.0, 0.5) * px).rgb;
    if (dot(abs(c * -4.0 + n), frame.aaWeights.xyz) < frame.aaWeights.w) return float4(c, 1.0);
    if (frame.aaParams.z > 0.0) return float4(1.0, 0.0, 0.0, 1.0);  // DISPLAY_AA_EDGES

    // f3_EdgeSmooth, on unpacked colour (the original's packed maths comes out the same)
    const float third = 1.0 / 3.0;
    float lumaNe = dot(scene.sample(point, uv + float2(1.0, -1.0) * px).rgb, float3(third)) + 1.0 / 384.0;
    float lumaSw = dot(scene.sample(point, uv + float2(-1.0, 1.0) * px).rgb, float3(third));
    float lumaNw = dot(scene.sample(point, uv + float2(-1.0, -1.0) * px).rgb, float3(third));
    float lumaSe = dot(scene.sample(point, uv + float2(1.0, 1.0) * px).rgb, float3(third));
    float3 dir;
    dir.x = -lumaNe + lumaSw - lumaNw + lumaSe;
    dir.y = -lumaNe + lumaSw + lumaNw - lumaSe;
    dir.z = frame.aaParams.y;
    dir = normalize(dir);
    float lumaC = dot(c, float3(third));
    float2 dir2 = float2(lumaSw - lumaC, lumaNw - lumaC);
    float2 dir3 = float2(lumaC - lumaNe, lumaC - lumaSe);
    float conv = smoothstep(-0.1, 0.0, dot(dir2, dir3));
    dir.xy *= conv * 1.2;
    dir.xy *= 1.2 - smoothstep(0.0, 0.7, min(abs(dir.x), abs(dir.y)));
    dir.xy *= px;
    // f4_DirectionShift = (s, 2s, 3s, 4s); taps at .yyww
    float4 v12 = dir.xyxy * float4(2.0, 2.0, 4.0, 4.0) * frame.aaParams.x;
    float3 sum = c + scene.sample(point, uv + v12.xy).rgb + scene.sample(point, uv + v12.zw).rgb +
                 scene.sample(point, uv - v12.xy).rgb + scene.sample(point, uv - v12.zw).rgb;
    return float4(sum / 5.0, 1.0);
}

// core/fog.fx ps_Fog_Smog: the fog colour with the transmission in alpha, blended as
// src * (1 - a) + dst * a over the lit scene. Only where geometry was drawn (the original
// tests a stencil bit the G-buffer sets; not verified).
fragment float4 fs_fog(QuadOut in [[stage_in]],
                       constant FrameUniforms& frame [[buffer(1)]],
                       depth2d<float> depth [[texture(0)]]) {
    uint2 px = uint2(in.position.xy);
    if (depth.read(px) >= 1.0) discard_fragment();
    return float4(frame.worldFog.rgb, fogTransmission(frame, viewDepth(frame, depth, in.uv)));
}
