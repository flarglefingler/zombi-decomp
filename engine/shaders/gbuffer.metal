// G-buffer pass, after rabbids/basic.fx (GM_ps_Main) and lighting/precompLighting.fxh.
//
// Targets: 0 albedo (a: 1 = dynamic, i.e. lit by SH instead of a lightmap),
//          1 world normal, 2 precomputed lighting (lightmap or SH + ambient),
//          3 light params (GBufferWrite f4_Buffer1): specular intensity, specular power / 100,
//            cubemap specular intensity, cubemap blur.
// basic.fx scales the normal-mapped normal by 0.00001 before adding the vertex normal, so
// the G-buffer effectively holds the vertex normal; this pass does the same by using it.

struct GBufferVertexOut {
    float4 position [[position]];
    float3 worldPos;
    float3 normal;
    float2 uv0;
    float2 uv1;
};

struct GBufferOut {
    float4 albedo  [[color(0)]];
    float4 normal  [[color(1)]];
    float4 precomp [[color(2)]];
    float4 lightParams [[color(3)]];
};

vertex GBufferVertexOut vs_gbuffer(VertexIn in [[stage_in]],
                                   constant FrameUniforms& frame [[buffer(1)]],
                                   constant DrawUniforms& draw [[buffer(2)]]) {
    GBufferVertexOut out;
    float4 world = draw.model * float4(in.position, 1.0);
    out.position = frame.viewProj * world;
    out.worldPos = world.xyz;
    out.normal = (draw.model * float4(in.normal, 0.0)).xyz;
    out.uv0 = in.uv0;
    out.uv1 = in.uv1;
    return out;
}

// GetPrecompLightingAndShadow, in real units. ao = 1 and selfillum = 0 until the RGBAO
// slot is decoded.
static float3 precompLighting(constant DrawUniforms& draw, constant FrameUniforms& frame, float2 uv1, float3 n,
                              texture2d<float> lightmap, sampler samp) {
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
    }
    return precomp * kMaxRgb10a2Range;
}

// Without USE_UV1_PARAMS the shader uses half4(0, 0, 0, 1): no specular.
static GBufferOut writeGBuffer(GBufferVertexOut in, float4 albedo, constant DrawUniforms& draw,
                               constant FrameUniforms& frame, texture2d<float> lightmap,
                               texture2d<float> uv1Params, sampler samp) {
    if (in.worldPos.z > frame.debug.x) discard_fragment();
    float3 n = normalize(in.normal);
    float4 params = draw.params.z > 0.0 ? uv1Params.sample(samp, in.uv0) : float4(0.0, 0.0, 0.0, 1.0);
    GBufferOut out;
    out.albedo = float4(albedo.rgb, draw.lmScale.w > 0.0 ? 0.0 : 1.0);
    out.lightParams = float4(params.r, params.g, draw.params.w, params.b);
    out.normal = float4(n, 0.0);
    out.precomp = float4(precompLighting(draw, frame, in.uv1, n, lightmap, samp), 1.0);
    return out;
}

fragment GBufferOut fs_gbuffer(GBufferVertexOut in [[stage_in]],
                               constant FrameUniforms& frame [[buffer(1)]],
                               constant DrawUniforms& draw [[buffer(2)]],
                               texture2d<float> diffuse [[texture(0)]],
                               texture2d<float> lightmap [[texture(1)]],
                               texture2d<float> uv1Params [[texture(2)]],
                               sampler samp [[sampler(0)]]) {
    // PS_ComputeAlbedo: diffuse * f4_Diffuse1Multiplier (vertex colour is 1 without RLI)
    return writeGBuffer(in, diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier, draw, frame, lightmap, uv1Params, samp);
}

// USE_ALPHATEST
fragment GBufferOut fs_gbuffer_mask(GBufferVertexOut in [[stage_in]],
                                    constant FrameUniforms& frame [[buffer(1)]],
                                    constant DrawUniforms& draw [[buffer(2)]],
                                    texture2d<float> diffuse [[texture(0)]],
                                    texture2d<float> lightmap [[texture(1)]],
                                    texture2d<float> uv1Params [[texture(2)]],
                                    sampler samp [[sampler(0)]]) {
    float4 c = diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier;
    if (c.a < draw.params.y) discard_fragment();  // clip(albedo.a - f4_AlphaThreshold)
    return writeGBuffer(in, c, draw, frame, lightmap, uv1Params, samp);
}

// Forward pass for USE_ALPHABLEND materials (basic.fx FW_ps_Main without dynamic lights):
// albedo * precomputed lighting, blended over the lit scene.
fragment float4 fs_forward_blend(GBufferVertexOut in [[stage_in]],
                                 constant FrameUniforms& frame [[buffer(1)]],
                                 constant DrawUniforms& draw [[buffer(2)]],
                                 texture2d<float> diffuse [[texture(0)]],
                                 texture2d<float> lightmap [[texture(1)]],
                                 sampler samp [[sampler(0)]]) {
    float4 c = diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier;
    float3 n = normalize(in.normal);
    float3 light = precompLighting(draw, frame, in.uv1, n, lightmap, samp);
    return float4(c.rgb * light, c.a);
}

// Depth only, for shadow maps.
vertex float4 vs_shadow(VertexIn in [[stage_in]],
                        constant float4x4& lightViewProj [[buffer(1)]],
                        constant DrawUniforms& draw [[buffer(2)]]) {
    return lightViewProj * (draw.model * float4(in.position, 1.0));
}
