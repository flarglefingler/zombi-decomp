// The G-buffer's vertex output and targets, and the parts of rabbids/basic.fx's G-buffer path
// other materials share (vertex colour, normal mapping, RGBAO, precomputed lighting, the
// write itself).
#pragma once

#include "include/common.h"

struct GBufferVertexOut {
    float4 position [[position]];
    float3 worldPos;
    float3 normal;
    float3 tangent;
    float3 binormal;
    float2 uv0;
    float2 uv1;
    float4 color;  // vertex colour 0, raw
    float fade;    // crackDirt.fx z fade, before saturate
};

struct GBufferOut {
    float4 albedo  [[color(0)]];
    float4 normal  [[color(1)]];
    float4 precomp [[color(2)]];
    float4 lightParams [[color(3)]];
};

// VS_ComputeVertexColor: colour 0 * 2 with USE_RLI1, otherwise 1; then the instance colour.
static inline float4 vertexColor(constant DrawUniforms& draw, GBufferVertexOut in) {
    float4 color = (draw.features2.x & 1) ? in.color * 2.0 : float4(1.0);
    if (draw.features2.x & 4) {
        color.rgb *= draw.extraParam.xyz;  // USE_INSTANCECOLOR2
    } else if (draw.features2.x & 2) {
        color *= draw.instanceColor;       // USE_INSTANCECOLOR
    }
    return color;
}

// convertNormalMap (system.fxh) then GetWorldSpaceNormal (basic.fx).
static inline float3 mappedNormal(constant DrawUniforms& draw, GBufferVertexOut in, texture2d<float> normalMap, sampler samp) {
    float3 n = normalize(in.normal);
    if (draw.features.w == 0) return n;
    float4 texel = normalMap.sample(samp, in.uv0);
    float3 m;
    if (draw.features.w == 2) {  // USE_NORMALMAP_BC5
        m.xy = texel.xy * 2.0 - 1.0;
        m.z = sqrt(max(1.0 + dot(m.xy, -m.xy), 0.0));
    } else {
        m = texel.xyz * 2.0 - 1.0;
    }
    return normalize(m.x * normalize(in.tangent) + m.y * normalize(in.binormal) + m.z * n);
}

// PS_GetRGBAO: rgb self-illumination, a ambient occlusion.
static inline float4 getRgbao(constant DrawUniforms& draw, GBufferVertexOut in, texture2d<float> rgbaoTex, sampler samp) {
    float4 rgbao = float4(0.0, 0.0, 0.0, 1.0);
    uint mode = draw.features.x;
    if (mode != 0) {
        rgbao = rgbaoTex.sample(samp, draw.features.y ? in.uv1 : in.uv0);
        if (!(mode & 2)) {  // no USE_SELFILLUM: an AO-only map (BC4, value in r)
            rgbao.a = rgbao.r;
            rgbao.rgb = 0.0;
        }
        if (!(mode & 1)) rgbao.a = 1.0;  // no USE_AO
    }
    return rgbao;
}

// GetPrecompLightingAndShadow, in real units.
static inline float3 precompLighting(constant DrawUniforms& draw, constant FrameUniforms& frame, float2 uv1, float3 n,
                              float ao, float3 selfIllum, texture2d<float> lightmap, sampler samp) {
    float3 precomp = 0.0;
    if (draw.lmScale.w > 0.0) {
        float4 lm = lightmap.sample(samp, uv1);
        precomp = lm.rgb * draw.lmScale.rgb + draw.lmOffset.rgb;  // lightmaps include the ambient term
    } else {
        if (draw.params.x > 0.0) {
            precomp = draw.sh[0].rgb + n.x * draw.sh[1].rgb + n.y * draw.sh[2].rgb + n.z * draw.sh[3].rgb;
            precomp = saturate(precomp);
        }
        precomp += frame.ambient.rgb / kMaxRgb10a2Range;
        precomp *= ao;
    }
    precomp += selfIllum;
    return precomp * kMaxRgb10a2Range;
}

// GM_ps_Main. Without USE_UV1_PARAMS the shader uses half4(0, 0, 0, 1): no specular.
static inline GBufferOut writeGBuffer(GBufferVertexOut in, float4 albedo, constant DrawUniforms& draw,
                               constant FrameUniforms& frame, texture2d<float> lightmap,
                               texture2d<float> uv1Params, texture2d<float> rgbaoTex, texture2d<float> normalMap,
                               sampler samp) {
    if (in.worldPos.z > frame.debug.x) discard_fragment();
    float3 n = mappedNormal(draw, in, normalMap, samp);
    float4 params = draw.params.z > 0.0 ? uv1Params.sample(samp, in.uv0) : float4(0.0, 0.0, 0.0, 1.0);
    // PS_ComputeAlbedo: albedo * lerp(1, vertex colour, UV1ParamsMap.a)
    albedo *= mix(float4(1.0), vertexColor(draw, in), params.a);
    float4 rgbao = getRgbao(draw, in, rgbaoTex, samp);
    float ao = rgbao.a;
    if (draw.features.z) {
        // USE_RIM (the rim normal is the vertex normal either way, see known-bugs.md #1)
        float3 viewDir = normalize(in.worldPos - frame.cameraPos.xyz);
        float nDotV = saturate(dot(-viewDir, n));
        float rim = pow(1.0 - nDotV, draw.rimParams.x) * draw.rimParams.y * params.r;
        ao += rim;
        albedo.rgb += rim * frame.rimColor.rgb;
    }
    GBufferOut out;
    out.albedo = float4(albedo.rgb / kBiasAlbedoFactor, draw.lmScale.w > 0.0 ? 0.0 : 1.0);
    out.lightParams = float4(params.r, params.g, draw.rimParams.w, params.b);
    out.normal = float4(n, 0.0);
    out.precomp = float4(precompLighting(draw, frame, in.uv1, n, ao, rgbao.rgb, lightmap, samp), 1.0);
    return out;
}
