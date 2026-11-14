// After postprocess/postprocess_main.fx: the DOF passes, the edge anti-aliasing pass, PS_Main
// (refraction, DOF, bloom depth fog, bloom, lens flares, noise, desaturation, colour remap,
// fullscreen colour, vignette) and chromatic aberration as the last pass (postprocess.md). The
// vertex shaders (VS_Main, VS_Blur, VS_DOF_BorderPass, VS_EdgeDetect, ...) are core/utils.metal's
// vs_Copy: the pixel stages compute their offsets.

#include "include/CommonReg.h"
#include "system/system.h"
#include "include/ReadGBuffer.h"
#include "postprocess/hdr.h"
#include "postprocess/postprocess.h"

// PS_DOF_FirstPass: the unpacked half-size scene (clamped to 1 by the A8R8G8B8 target), and in
// alpha 0.5 * near + 0.5 * far: 0 full near blur, 0.5 sharp, 1 full far blur.
fragment float4 PS_DOF_FirstPass(QuadOut in [[stage_in]],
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
fragment float4 PS_DOF_BorderPass(QuadOut in [[stage_in]],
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
fragment float4 PS_DOF_BlurPass(QuadOut in [[stage_in]],
                                constant BloomPass& pass [[buffer(2)]],
                                texture2d<float> source [[texture(0)]]) {
    constexpr sampler s(filter::linear, address::mirrored_repeat);
    float2 o = pass.params.xy;
    float4 c = source.sample(s, in.uv + o) + source.sample(s, in.uv - o) + source.sample(s, in.uv + float2(o.x, -o.y)) +
               source.sample(s, in.uv + float2(-o.x, o.y));
    return c * 0.25;
}

// PS_RemanenceCopy (tech_RemanenceCopy, 0x5202E0): the mean of this frame's and the last frame's half-size scene (point,
// mirror: sampler state 10), and in alpha 255 times how much they differ (the summed channel differences), the four
// scaled by f4_RemanenceParams = (s, s, s, weight * s), 0 in alpha on the frame the buffer is made. The A8R8G8B8 target
// clamps to 0..1 and the blend (blend state 0x18) mixes it into the buffer.
fragment float4 PS_RemanenceCopy(QuadOut in [[stage_in]],
                                 constant BloomPass& pass [[buffer(2)]],
                                 texture2d<float> current [[texture(0)]],
                                 texture2d<float> previous [[texture(1)]]) {
    constexpr sampler pointMirror(filter::nearest, address::mirrored_repeat);
    const float4 cur = current.sample(pointMirror, in.uv);
    const float4 prev = previous.sample(pointMirror, in.uv);
    float4 out;
    out.rgb = mix(cur, prev, 0.5).rgb;
    out.a = 255.0 * dot(abs(cur.rgb - prev.rgb), float3(1.0));
    return out * pass.params;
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

// Shipped postprocess_main.fx, PS_ComputeZoomBlur; parameters set by 0x51E9B0.
fragment float4 PS_ComputeZoomBlur(QuadOut in [[stage_in]],
                                  constant BloomPass& pass [[buffer(2)]],
                                  texture2d<float> source [[texture(0)]]) {
    constexpr sampler pointClamp(filter::nearest, address::clamp_to_edge);
    const half2 step = half(pass.params.z) * (half2(in.uv) - half2(pass.params.xy));
    half2 uv = half2(in.uv);
    half4 color = half4(source.sample(pointClamp, float2(uv)));
    for (int i = 1; i < 6; ++i) {
        uv -= step;
        color += half4(source.sample(pointClamp, float2(uv)));
    }
    return float4(float3(color.rgb * half(1.0 / 6.0)), pass.params.w);
}

// PS_Main (tech_Main)
fragment float4 PS_Main(QuadOut in [[stage_in]],
                        constant FrameUniforms& frame [[buffer(1)]],
                        texture2d<float> scene [[texture(0)]],
                        texture2d<float> noise [[texture(1)]],
                        texture2d<float> vignette [[texture(2)]],
                        texture2d<float> bloom [[texture(3)]],
                        texture2d<float> lens [[texture(4)]],
                        depth2d<float> depth [[texture(5)]],
                        texture2d<float> dofTex [[texture(6)]],
                        texture2d<float> perturbation [[texture(7)]],
                        texture2d<float> vignettePrevious [[texture(8)]],
                        texture2d<float> zoomBlurTex [[texture(9)]],
                        texture2d<float> maskTex [[texture(10)]],
                        texture2d<float> remanenceTex [[texture(11)]],
                        sampler samp [[sampler(0)]],
                        sampler clampSamp [[sampler(1)]],
                        sampler wrapSamp [[sampler(2)]]) {
    float3 color = scene.read(uint2(in.position.xy)).rgb;
    if (frame.counts.y == 7) return float4(saturate(lens.sample(clampSamp, in.uv).rgb * 4.0), 1.0);  // flare buffer
    if (frame.counts.y == 10 && frame.refraction.x > 0.0)  // the perturbation texture
        return float4(perturbation.read(uint2(in.position.xy)).rgb, 1.0);
    if (frame.counts.y != 0) return float4(saturate(color), 1.0);  // debug views: raw buffer

    // ENABLE_REFRACTION, first: every later read uses the shifted UV. The perturbation texture
    // (point, clamp: sampler state 0) moves the lookup by (xy * 2 - 1) * z * w * 255/128; with
    // REFRACTION_MASK only when the texel it lands on was drawn too (z >= 0.01). The scene is
    // then read bilinear (samp_SourceSceneBilinear, state 1) instead of point.
    float2 uv = in.uv;
    if (frame.refraction.x > 0.0) {
        constexpr sampler pointClamp(filter::nearest, address::clamp_to_edge);
        const float4 t = perturbation.sample(pointClamp, in.uv);
        const float2 shifted = (t.xy * 2.0 - 1.0) * t.z * t.w * (255.0 / 128.0) + in.uv;
        uv = frame.refraction.y > 0.0 && perturbation.sample(pointClamp, shifted).z - 0.01 < 0.0 ? in.uv : shifted;
        color = scene.sample(clampSamp, uv).rgb;
    }

    // EffectMask = tex2D(samp_Mask, f2_TexCoord0) (point: sampler state 0), at the refraction's shifted UV, read when
    // one of COLOREMAP_USE_MASK (r), BOXBLUR_USE_MASK (g) or FULLSCREENCOLOR_USE_MASK (b) is on: the post chain's
    // PostProcessMask texture (post_process_mask.mm, 0x4B8950)
    float4 effectMask = float4(1.0);
    if (frame.mask.x + frame.mask.y + frame.mask.z > 0.0) {
        constexpr sampler maskSamp(filter::nearest, address::clamp_to_edge);
        effectMask = maskTex.sample(maskSamp, uv);
    }

    // ENABLE_CHROMATIC_ABERRATION: green and blue sampled nearer the centre. Only here when
    // nothing else runs; otherwise it's the last pass (PS_Main_ChromaticAberration).
    if (frame.chromatic.w > 0.0 && frame.chromatic.z == 0.0) {
        float2 uvG = (uv - 0.5) * frame.chromatic.x + 0.5;
        float2 uvB = (uv - 0.5) * frame.chromatic.y + 0.5;
        color = float3(scene.sample(clampSamp, uv).r, scene.sample(clampSamp, uvG).g, scene.sample(clampSamp, uvB).b);
    }

    // ENABLE_DOF: towards the blurred scene by 2 * |amount - 0.5|
    if (frame.dof.x > 0.0) {
        float4 d = dofTex.sample(wrapSamp, uv);
        color = mix(color, d.rgb, 2.0 * abs(d.a - 0.5));
    }

    // ENABLE_REMANENCE: towards the accumulation buffer (colour in packed units, so by 4) by its alpha, the movement it
    // has gathered; bilinear wrap (samp_Remanence, sampler state 5)
    if (frame.postExtra.y > 0.0) {
        const float4 r = remanenceTex.sample(wrapSamp, uv);
        color = mix(color, r.rgb * kMaxRgb10a2Range, r.a);
    }

    // ENABLE_ZOOMBLUR: the quarter-size result holds packed RGB and the effect's opacity.
    if (frame.zoomBlur.x > 0.0) {
        const float4 z = zoomBlurTex.sample(wrapSamp, uv);
        color = mix(color, z.rgb * kMaxRgb10a2Range, z.a);
    }

    // ENABLE_BLOOM: a screen blend, plus half the blurred luminance
    if (frame.bloom.x > 0.0) {
        float4 b = bloom.sample(wrapSamp, uv);  // packed units (colour / 4)
        // ENABLE_BLOOM_DEPTH_FOG: blend toward a colour ramped by the bloom, desaturated, by
        // view depth; the bloom itself is scaled.
        if (frame.bloom.z > 0.0) {
            float4 t = saturate(float4(b.rgb, viewDepth(frame, depth, uv)) * frame.fogCoef + frame.fogOffset);
            float3 fogColor = mix(float3(dot(t.rgb, kLumVector)), t.rgb, frame.fogParams.x);
            float f = pow(max(t.a, 1e-4), frame.fogParams.z) * frame.fogParams.w;
            color = mix(color, fogColor, f);
            b.rgb *= frame.fogParams.y;
        }
        color = color + b.rgb - color * b.rgb + b.a / 2.0;
    }
    // ENABLE_LENSFLARE: a screen blend
    if (frame.bloom.y > 0.0) {
        float3 l = lens.sample(clampSamp, uv).rgb;
        color = color + l - color * l;
    }
    // ENABLE_NOISE: f4_NoiseParams.x * tex + f4_NoiseParams.y, at the vertex shader's own
    // coordinates (f4_Noise), not shifted by the refraction
    if (frame.post.y > 0.0) {
        float2 noiseUv = in.uv * frame.noiseTransform.xy + frame.noiseTransform.zw;
        color += frame.post.y * noise.sample(samp, noiseUv).rgb + frame.post.z;
    }
    // ENABLE_DESAT, by the mask's r with COLOREMAP_USE_MASK (the desaturation shares the colour remap's key)
    if (frame.post.x != 1.0) {
        const float3 desaturated = mix(float3(dot(color, kLumVector)), color, frame.post.x);
        color = frame.mask.x > 0.0 ? mix(color, desaturated, effectMask.r) : desaturated;
    }
    // ENABLE_COLOREMAP, by the mask's r with COLOREMAP_USE_MASK
    if (frame.post.w > 0.0) {
        const float3 remapped =
            float3(remapChannel(frame, color.r, 0), remapChannel(frame, color.g, 1), remapChannel(frame, color.b, 2));
        color = frame.mask.x > 0.0 ? mix(color, remapped, effectMask.r) : remapped;
    }
    // ENABLE_FULLSCREENCOLOR, times the mask's b with FULLSCREENCOLOR_USE_MASK; left out (its key cleared, 0x4B9120)
    // when the mask excludes it
    if (frame.fullscreen.w > 0.0 && frame.mask.w == 0.0) {
        const float fullscreenMask = frame.mask.z > 0.0 ? effectMask.b : 1.0;
        color = mix(color, frame.fullscreen.rgb, frame.fullscreen.a * fullscreenMask);
    }
    // ENABLE_VIGNETTING, with ENABLE_VIGNETTING_BLEND the old texture (samp_VignettingPrevious) blended to the new by
    // f4_VignettingParams.x, all four channels
    if (frame.vignette.w > 0.0) {
        float4 image = vignette.sample(clampSamp, uv);
        if (frame.postExtra.x > 0.0) image = mix(vignettePrevious.sample(clampSamp, uv), image, frame.vignette.x);
        float alpha = image.a * frame.vignette.y + frame.vignette.z;
        color = mix(color, image.rgb, saturate(alpha * frame.vignette.w));
    }
    return float4(saturate(color), 1.0);
}

// PS_Main with only ENABLE_CHROMATIC_ABERRATION, as the post chain's last pass (0x522120): the
// finished image read again, green and blue nearer the centre (bilinear).
fragment float4 PS_Main_ChromaticAberration(QuadOut in [[stage_in]],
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
// (PS_CopyAA). The original does it in three draws with the stencil (tech_CopyAA,
// tech_EdgeDetect, tech_EdgeSmooth); one pass is the same.
fragment float4 PS_EdgeSmooth(QuadOut in [[stage_in]],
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
