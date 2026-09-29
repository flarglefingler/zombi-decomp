// G-buffer pass, after rabbids/basic.fx (GM_ps_Main) and lighting/precompLighting.fxh.
//
// Targets: 0 albedo (a: 1 = dynamic, i.e. lit by SH instead of a lightmap),
//          1 world normal, 2 precomputed lighting (lightmap or SH + ambient),
//          3 light params (GBufferWrite f4_Buffer1): specular intensity, specular power / 100,
//            cubemap specular intensity, cubemap blur.
// The PC build's basic.fx scales the normal-mapped normal by 0.00001 before adding the
// vertex normal (known-bugs.md #1), so the PC G-buffer holds the vertex normal. Like the
// Wii U, this pass uses the normal map (deviations.md #2; draws get no map when
// ZD_PC_NORMALS is set).

struct GBufferVertexOut {
    float4 position [[position]];
    float3 worldPos;
    float3 normal;
    float3 tangent;
    float3 binormal;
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
    // ComputeBumpVectorVS: binormal = cross(normal, tangent) * tangent.w
    float3 n = normalize(out.normal);
    float3 t = normalize((draw.model * float4(in.tangent.xyz, 0.0)).xyz);
    out.tangent = t;
    out.binormal = cross(n, t) * in.tangent.w;
    out.uv0 = in.uv0;
    out.uv1 = in.uv1;
    return out;
}

// convertNormalMap (system.fxh) then GetWorldSpaceNormal (basic.fx).
static float3 mappedNormal(constant DrawUniforms& draw, GBufferVertexOut in, texture2d<float> normalMap, sampler samp) {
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
static float4 getRgbao(constant DrawUniforms& draw, GBufferVertexOut in, texture2d<float> rgbaoTex, sampler samp) {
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
static float3 precompLighting(constant DrawUniforms& draw, constant FrameUniforms& frame, float2 uv1, float3 n,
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
static GBufferOut writeGBuffer(GBufferVertexOut in, float4 albedo, constant DrawUniforms& draw,
                               constant FrameUniforms& frame, texture2d<float> lightmap,
                               texture2d<float> uv1Params, texture2d<float> rgbaoTex, texture2d<float> normalMap,
                               sampler samp) {
    if (in.worldPos.z > frame.debug.x) discard_fragment();
    float3 n = mappedNormal(draw, in, normalMap, samp);
    float4 params = draw.params.z > 0.0 ? uv1Params.sample(samp, in.uv0) : float4(0.0, 0.0, 0.0, 1.0);
    // PS_ComputeAlbedo: lerp(1, vertex colour, UV1ParamsMap.a); the vertex colour is 1 without RLI.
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
    out.albedo = float4(albedo.rgb, draw.lmScale.w > 0.0 ? 0.0 : 1.0);
    out.lightParams = float4(params.r, params.g, draw.rimParams.w, params.b);
    out.normal = float4(n, 0.0);
    out.precomp = float4(precompLighting(draw, frame, in.uv1, n, ao, rgbao.rgb, lightmap, samp), 1.0);
    return out;
}

fragment GBufferOut fs_gbuffer(GBufferVertexOut in [[stage_in]],
                               constant FrameUniforms& frame [[buffer(1)]],
                               constant DrawUniforms& draw [[buffer(2)]],
                               texture2d<float> diffuse [[texture(0)]],
                               texture2d<float> lightmap [[texture(1)]],
                               texture2d<float> uv1Params [[texture(2)]],
                               texture2d<float> rgbao [[texture(3)]],
                               texture2d<float> normalMap [[texture(4)]],
                               sampler samp [[sampler(0)]]) {
    // PS_ComputeAlbedo: diffuse * f4_Diffuse1Multiplier
    return writeGBuffer(in, diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier, draw, frame, lightmap, uv1Params,
                        rgbao, normalMap, samp);
}

// USE_ALPHATEST
fragment GBufferOut fs_gbuffer_mask(GBufferVertexOut in [[stage_in]],
                                    constant FrameUniforms& frame [[buffer(1)]],
                                    constant DrawUniforms& draw [[buffer(2)]],
                                    texture2d<float> diffuse [[texture(0)]],
                                    texture2d<float> lightmap [[texture(1)]],
                                    texture2d<float> uv1Params [[texture(2)]],
                                    texture2d<float> rgbao [[texture(3)]],
                                    texture2d<float> normalMap [[texture(4)]],
                                    sampler samp [[sampler(0)]]) {
    float4 c = diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier;
    if (c.a < draw.params.y) discard_fragment();  // clip(albedo.a - f4_AlphaThreshold)
    return writeGBuffer(in, c, draw, frame, lightmap, uv1Params, rgbao, normalMap, samp);
}

// Forward pass for USE_ALPHABLEND materials (basic.fx FW_ps_Main without dynamic lights):
// albedo * precomputed lighting, blended over the lit scene.
fragment float4 fs_forward_blend(GBufferVertexOut in [[stage_in]],
                                 constant FrameUniforms& frame [[buffer(1)]],
                                 constant DrawUniforms& draw [[buffer(2)]],
                                 texture2d<float> diffuse [[texture(0)]],
                                 texture2d<float> lightmap [[texture(1)]],
                                 texture2d<float> rgbaoTex [[texture(3)]],
                                 sampler samp [[sampler(0)]]) {
    float4 c = diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier;
    float3 n = normalize(in.normal);
    float4 rgbao = getRgbao(draw, in, rgbaoTex, samp);
    float3 light = precompLighting(draw, frame, in.uv1, n, rgbao.a, rgbao.rgb, lightmap, samp);
    return float4(c.rgb * light, c.a);
}

// Depth only, for shadow maps.
vertex float4 vs_shadow(VertexIn in [[stage_in]],
                        constant float4x4& lightViewProj [[buffer(1)]],
                        constant DrawUniforms& draw [[buffer(2)]]) {
    return lightViewProj * (draw.model * float4(in.position, 1.0));
}
