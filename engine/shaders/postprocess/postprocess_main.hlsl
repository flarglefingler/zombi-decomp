// After postprocess/postprocess_main.fx: the DOF passes, the edge anti-aliasing pass, PS_Main
// (refraction, DOF, bloom depth fog, bloom, lens flares, noise, desaturation, colour remap,
// fullscreen colour, vignette) and chromatic aberration as the last pass (postprocess.md). The
// vertex shaders (VS_Main, VS_Blur, VS_DOF_BorderPass, VS_EdgeDetect, ...) are core/utils.hlsl's
// vs_Copy: the pixel stages compute their offsets.

#include "include/CommonReg.hlsli"
#include "system/system.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "postprocess/hdr.hlsli"
#include "postprocess/postprocess.hlsli"
#include "zd/core/select.hlsli"

// The passes' textures, by the slot each is bound at: the passes that read one source share it
Texture2D<float4> source : SHADER_TEXTURE(0);   // the DOF passes', the zoom blur's and the chromatic aberration's
Texture2D<float> dofDepth : SHADER_TEXTURE(1);  // PS_DOF_FirstPass's depth
Texture2D<float4> current : SHADER_TEXTURE(0);  // PS_RemanenceCopy: this frame's half-size scene
Texture2D<float4> previous : SHADER_TEXTURE(1); // and the last frame's
Texture2D<float4> scene : SHADER_TEXTURE(0);    // PS_Main's and PS_EdgeSmooth's scene
Texture2D<float4> noiseTex : SHADER_TEXTURE(1);
Texture2D<float4> vignette : SHADER_TEXTURE(2);
Texture2D<float4> bloom : SHADER_TEXTURE(3);
Texture2D<float4> lens : SHADER_TEXTURE(4);
Texture2D<float> depth : SHADER_TEXTURE(5);
Texture2D<float4> dofTex : SHADER_TEXTURE(6);
Texture2D<float4> perturbation : SHADER_TEXTURE(7);
Texture2D<float4> vignettePrevious : SHADER_TEXTURE(8);
Texture2D<float4> zoomBlurTex : SHADER_TEXTURE(9);
Texture2D<float4> maskTex : SHADER_TEXTURE(10);
Texture2D<float4> remanenceTex : SHADER_TEXTURE(11);

// PS_Main's samplers, the host's (sampler state 0, 1 and 5 of the game's: point, bilinear clamp, bilinear wrap)
SamplerState samp : SHADER_SAMPLER(0);
SamplerState clampSamp : SHADER_SAMPLER(1);
SamplerState wrapSamp : SHADER_SAMPLER(2);

// The samplers the passes fix themselves (what the Metal source wrote as constexpr samplers)
//zd:sampler s20 filter=linear mip=none address=mirrored_repeat
SamplerState linearMirror : SHADER_SAMPLER(20);
//zd:sampler s21 filter=nearest mip=none address=clamp_to_edge
SamplerState pointClamp : SHADER_SAMPLER(21);
//zd:sampler s22 filter=nearest mip=none address=mirrored_repeat
SamplerState pointMirror : SHADER_SAMPLER(22);
//zd:sampler s23 filter=linear mip=none address=clamp_to_edge
SamplerState linearClamp : SHADER_SAMPLER(23);

// PS_DOF_FirstPass: the unpacked half-size scene (clamped to 1 by the A8R8G8B8 target), and in
// alpha 0.5 * near + 0.5 * far: 0 full near blur, 0.5 sharp, 1 full far blur.
float4 PS_DOF_FirstPass(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float d = viewDepth(dofDepth, uv);
    float2 nearFar = saturate(pass.params.xz * d + pass.params.yw);
    float4 c = source.Sample(linearMirror, uv);
    return float4(saturate(c.rgb * kMaxRgb10a2Range), 0.5 * nearFar.x + 0.5 * nearFar.y);
}

// PS_DOF_BorderPass: the smallest blur amount of the centre and four point taps, blended back
// toward the centre's (spreads near blur over edges).
float4 PS_DOF_BorderPass(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float2 o1 = pass.params.xy, o2 = pass.params.zw;
    float4 c = source.Sample(pointClamp, uv);
    float m = min(min(source.Sample(pointClamp, uv + o1).a, source.Sample(pointClamp, uv - o1).a),
                  min(source.Sample(pointClamp, uv + o2).a, source.Sample(pointClamp, uv - o2).a));
    m = min(m, c.a);
    return float4(c.rgb, lerp(m, c.a, saturate(4.0 * m)));
}

// PS_DOF_BlurPass: four bilinear taps at the corners of +/-params.xy, averaged.
float4 PS_DOF_BlurPass(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float2 o = pass.params.xy;
    float4 c = source.Sample(linearMirror, uv + o) + source.Sample(linearMirror, uv - o) +
               source.Sample(linearMirror, uv + float2(o.x, -o.y)) + source.Sample(linearMirror, uv + float2(-o.x, o.y));
    return c * 0.25;
}

// PS_RemanenceCopy (tech_RemanenceCopy, 0x5202E0): the mean of this frame's and the last frame's half-size scene (point,
// mirror: sampler state 10), and in alpha 255 times how much they differ (the summed channel differences), the four
// scaled by f4_RemanenceParams = (s, s, s, weight * s), 0 in alpha on the frame the buffer is made. The A8R8G8B8 target
// clamps to 0..1 and the blend (blend state 0x18) mixes it into the buffer.
float4 PS_RemanenceCopy(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float4 cur = current.Sample(pointMirror, uv);
    const float4 prev = previous.Sample(pointMirror, uv);
    float4 result;
    result.rgb = lerp(cur, prev, 0.5).rgb;
    result.a = 255.0 * dot(abs(cur.rgb - prev.rgb), float3(1.0, 1.0, 1.0));
    return result * pass.params;
}

// A 16-texel remap texture read with linear filtering at the original's coordinate,
// (c + 0.5/16) * 15/16 (slightly off the texel centres; see known-bugs.md).
float remapChannel(float c, int channel) {
    float u = (c + 0.5 / 16.0) * (15.0 / 16.0);
    float t = clamp(u * 16.0 - 0.5, 0.0, 15.0);
    int i0 = int(floor(t));
    int i1 = min(i0 + 1, 15);
    return lerp(frame.remap[i0][channel], frame.remap[i1][channel], t - float(i0));
}

// Shipped postprocess_main.fx, PS_ComputeZoomBlur; parameters set by 0x51E9B0.
float4 PS_ComputeZoomBlur(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const half2 uvStep = half(pass.params.z) * (half2(uv) - half2(pass.params.xy));
    half2 tap = half2(uv);
    half4 color = half4(source.Sample(pointClamp, float2(tap)));
    for (int i = 1; i < 6; ++i) {
        tap -= uvStep;
        color += half4(source.Sample(pointClamp, float2(tap)));
    }
    return float4(float3(color.rgb * half(1.0 / 6.0)), pass.params.w);
}

// PS_Main (tech_Main)
float4 PS_Main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float3 color = scene.Load(int3(uint2(position.xy), 0)).rgb;
    if (frame.counts.y == 7) return float4(saturate(lens.Sample(clampSamp, uv).rgb * 4.0), 1.0);  // flare buffer
    if (frame.counts.y == 10 && frame.refraction.x > 0.0)  // the perturbation texture
        return float4(perturbation.Load(int3(uint2(position.xy), 0)).rgb, 1.0);
    if (frame.counts.y != 0) return float4(saturate(color), 1.0);  // debug views: raw buffer

    // ENABLE_REFRACTION, first: every later read uses the shifted UV. The perturbation texture
    // (point, clamp: sampler state 0) moves the lookup by (xy * 2 - 1) * z * w * 255/128; with
    // REFRACTION_MASK only when the texel it lands on was drawn too (z >= 0.01). The scene is
    // then read bilinear (samp_SourceSceneBilinear, state 1) instead of point.
    float2 sceneUv = uv;
    if (frame.refraction.x > 0.0) {
        const float4 t = perturbation.Sample(pointClamp, uv);
        const float2 shifted = (t.xy * 2.0 - 1.0) * t.z * t.w * (255.0 / 128.0) + uv;
        sceneUv = scalarSelect(frame.refraction.y > 0.0 && perturbation.Sample(pointClamp, shifted).z - 0.01 < 0.0, uv, shifted);
        color = scene.Sample(clampSamp, sceneUv).rgb;
    }

    // EffectMask = tex2D(samp_Mask, f2_TexCoord0) (point: sampler state 0), at the refraction's shifted UV, read when
    // one of COLOREMAP_USE_MASK (r), BOXBLUR_USE_MASK (g) or FULLSCREENCOLOR_USE_MASK (b) is on: the post chain's
    // PostProcessMask texture (post_process_mask.mm, 0x4B8950)
    float4 effectMask = float4(1.0, 1.0, 1.0, 1.0);
    if (frame.mask.x + frame.mask.y + frame.mask.z > 0.0) {
        effectMask = maskTex.Sample(pointClamp, sceneUv);
    }

    // ENABLE_CHROMATIC_ABERRATION: green and blue sampled nearer the centre. Only here when
    // nothing else runs; otherwise it's the last pass (PS_Main_ChromaticAberration).
    if (frame.chromatic.w > 0.0 && frame.chromatic.z == 0.0) {
        float2 uvG = (sceneUv - 0.5) * frame.chromatic.x + 0.5;
        float2 uvB = (sceneUv - 0.5) * frame.chromatic.y + 0.5;
        color = float3(scene.Sample(clampSamp, sceneUv).r, scene.Sample(clampSamp, uvG).g, scene.Sample(clampSamp, uvB).b);
    }

    // ENABLE_DOF: towards the blurred scene by 2 * |amount - 0.5|
    if (frame.dof.x > 0.0) {
        float4 d = dofTex.Sample(wrapSamp, sceneUv);
        color = lerp(color, d.rgb, 2.0 * abs(d.a - 0.5));
    }

    // ENABLE_REMANENCE: towards the accumulation buffer (colour in packed units, so by 4) by its alpha, the movement it
    // has gathered; bilinear wrap (samp_Remanence, sampler state 5)
    if (frame.postExtra.y > 0.0) {
        const float4 r = remanenceTex.Sample(wrapSamp, sceneUv);
        color = lerp(color, r.rgb * kMaxRgb10a2Range, r.a);
    }

    // ENABLE_ZOOMBLUR: the quarter-size result holds packed RGB and the effect's opacity.
    if (frame.zoomBlur.x > 0.0) {
        const float4 z = zoomBlurTex.Sample(wrapSamp, sceneUv);
        color = lerp(color, z.rgb * kMaxRgb10a2Range, z.a);
    }

    // ENABLE_BLOOM: a screen blend, plus half the blurred luminance
    if (frame.bloom.x > 0.0) {
        float4 b = bloom.Sample(wrapSamp, sceneUv);  // packed units (colour / 4)
        // ENABLE_BLOOM_DEPTH_FOG: blend toward a colour ramped by the bloom, desaturated, by
        // view depth; the bloom itself is scaled.
        if (frame.bloom.z > 0.0) {
            float4 t = saturate(float4(b.rgb, viewDepth(depth, sceneUv)) * frame.fogCoef + frame.fogOffset);
            float3 fogColor = lerp(dot(t.rgb, kLumVector).xxx, t.rgb, frame.fogParams.x);
            float f = pow(max(t.a, 1e-4), frame.fogParams.z) * frame.fogParams.w;
            color = lerp(color, fogColor, f);
            b.rgb *= frame.fogParams.y;
        }
        color = color + b.rgb - color * b.rgb + b.a / 2.0;
    }
    // ENABLE_LENSFLARE: a screen blend
    if (frame.bloom.y > 0.0) {
        float3 l = lens.Sample(clampSamp, sceneUv).rgb;
        color = color + l - color * l;
    }
    // ENABLE_NOISE: f4_NoiseParams.x * tex + f4_NoiseParams.y, at the vertex shader's own
    // coordinates (f4_Noise), not shifted by the refraction
    if (frame.post.y > 0.0) {
        float2 noiseUv = uv * frame.noiseTransform.xy + frame.noiseTransform.zw;
        color += frame.post.y * noiseTex.Sample(samp, noiseUv).rgb + frame.post.z;
    }
    // ENABLE_DESAT, by the mask's r with COLOREMAP_USE_MASK (the desaturation shares the colour remap's key)
    if (frame.post.x != 1.0) {
        const float3 desaturated = lerp(dot(color, kLumVector).xxx, color, frame.post.x);
        color = scalarSelect(frame.mask.x > 0.0, lerp(color, desaturated, effectMask.r), desaturated);
    }
    // ENABLE_COLOREMAP, by the mask's r with COLOREMAP_USE_MASK
    if (frame.post.w > 0.0) {
        const float3 remapped = float3(remapChannel(color.r, 0), remapChannel(color.g, 1), remapChannel(color.b, 2));
        color = scalarSelect(frame.mask.x > 0.0, lerp(color, remapped, effectMask.r), remapped);
    }
    // ENABLE_FULLSCREENCOLOR, times the mask's b with FULLSCREENCOLOR_USE_MASK; left out (its key cleared, 0x4B9120)
    // when the mask excludes it
    if (frame.fullscreen.w > 0.0 && frame.mask.w == 0.0) {
        const float fullscreenMask = frame.mask.z > 0.0 ? effectMask.b : 1.0;
        color = lerp(color, frame.fullscreen.rgb, frame.fullscreen.a * fullscreenMask);
    }
    // ENABLE_VIGNETTING, with ENABLE_VIGNETTING_BLEND the old texture (samp_VignettingPrevious) blended to the new by
    // f4_VignettingParams.x, all four channels
    if (frame.vignette.w > 0.0) {
        float4 image = vignette.Sample(clampSamp, sceneUv);
        if (frame.postExtra.x > 0.0) image = lerp(vignettePrevious.Sample(clampSamp, sceneUv), image, frame.vignette.x);
        float alpha = image.a * frame.vignette.y + frame.vignette.z;
        color = lerp(color, image.rgb, saturate(alpha * frame.vignette.w));
    }
    return float4(saturate(color), 1.0);
}

// PS_Main with only ENABLE_CHROMATIC_ABERRATION, as the post chain's last pass (0x522120): the
// finished image read again, green and blue nearer the centre (bilinear).
float4 PS_Main_ChromaticAberration(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float2 uvG = (uv - 0.5) * frame.chromatic.x + 0.5;
    float2 uvB = (uv - 0.5) * frame.chromatic.y + 0.5;
    return float4(saturate(float3(source.Sample(linearClamp, uv).r, source.Sample(linearClamp, uvG).g,
                                  source.Sample(linearClamp, uvB).b)),
                  1.0);
}

// AA (slot 1, 0x51C710): PS_EdgeDetect marks pixels that differ from four half-texel
// neighbours by more than the threshold; PS_EdgeSmooth replaces those with the centre and
// four taps along the local gradient (a gradient filter from FXAA), the rest are copied
// (PS_CopyAA). The original does it in three draws with the stencil (tech_CopyAA,
// tech_EdgeDetect, tech_EdgeSmooth); one pass is the same.
float4 PS_EdgeSmooth(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float2 px = frame.viewport.zw;
    const float3 c = scene.Sample(pointClamp, uv).rgb;

    // PS_EdgeDetect: ED_vs_Param offsets (.5, 1), (1, -.5), (-.5, -1), (-1, .5) pixels
    float3 n = scene.Sample(linearClamp, uv + float2(0.5, 1.0) * px).rgb + scene.Sample(linearClamp, uv + float2(1.0, -0.5) * px).rgb +
               scene.Sample(linearClamp, uv + float2(-0.5, -1.0) * px).rgb + scene.Sample(linearClamp, uv + float2(-1.0, 0.5) * px).rgb;
    if (dot(abs(c * -4.0 + n), frame.aaWeights.xyz) < frame.aaWeights.w) return float4(c, 1.0);
    if (frame.aaParams.z > 0.0) return float4(1.0, 0.0, 0.0, 1.0);  // DISPLAY_AA_EDGES

    // f3_EdgeSmooth, on unpacked colour (the original's packed maths comes out the same)
    const float third = 1.0 / 3.0;
    float lumaNe = dot(scene.Sample(pointClamp, uv + float2(1.0, -1.0) * px).rgb, float3(third, third, third)) + 1.0 / 384.0;
    float lumaSw = dot(scene.Sample(pointClamp, uv + float2(-1.0, 1.0) * px).rgb, float3(third, third, third));
    float lumaNw = dot(scene.Sample(pointClamp, uv + float2(-1.0, -1.0) * px).rgb, float3(third, third, third));
    float lumaSe = dot(scene.Sample(pointClamp, uv + float2(1.0, 1.0) * px).rgb, float3(third, third, third));
    float3 dir;
    dir.x = -lumaNe + lumaSw - lumaNw + lumaSe;
    dir.y = -lumaNe + lumaSw + lumaNw - lumaSe;
    dir.z = frame.aaParams.y;
    dir = normalize(dir);
    float lumaC = dot(c, float3(third, third, third));
    float2 dir2 = float2(lumaSw - lumaC, lumaNw - lumaC);
    float2 dir3 = float2(lumaC - lumaNe, lumaC - lumaSe);
    float conv = smoothstep(-0.1, 0.0, dot(dir2, dir3));
    dir.xy *= conv * 1.2;
    dir.xy *= 1.2 - smoothstep(0.0, 0.7, min(abs(dir.x), abs(dir.y)));
    dir.xy *= px;
    // f4_DirectionShift = (s, 2s, 3s, 4s); taps at .yyww
    float4 v12 = dir.xyxy * float4(2.0, 2.0, 4.0, 4.0) * frame.aaParams.x;
    float3 sum = c + scene.Sample(pointClamp, uv + v12.xy).rgb + scene.Sample(pointClamp, uv + v12.zw).rgb +
                 scene.Sample(pointClamp, uv - v12.xy).rgb + scene.Sample(pointClamp, uv - v12.zw).rgb;
    return float4(sum / 5.0, 1.0);
}
