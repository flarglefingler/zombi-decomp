// G-buffer pass, after rabbids/basic.fx (GM_ps_Main) and lighting/precompLighting.fxh.
//
// Targets: 0 albedo / 2 (BIAS_ALBEDO; a: 1 = dynamic, i.e. lit by SH instead of a lightmap),
//          1 world normal, 2 precomputed lighting (lightmap or SH + ambient),
//          3 light params (GBufferWrite f4_Buffer1): specular intensity, specular power / 100,
//            cubemap specular intensity, cubemap blur.
// The PC build's basic.fx scales the normal-mapped normal by 0.00001 before adding the
// vertex normal (known-bugs.md #1), so the PC G-buffer holds the vertex normal. Like the
// Wii U, this pass uses the normal map (deviations.md #2; draws get no map when
// ZD_PC_NORMALS is set).

#include "include/gbuffer.h"
#include "include/forwardLighting.h"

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
    out.uv0 = in.uv0 * draw.uvScale.xy;
    out.uv1 = in.uv1;
    out.color = in.color;
    out.fade = out.position.w * out.position.w * draw.decalFade.x + draw.decalFade.y;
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


// tech_Forward (FW_vs_Main / FW_ps_Main): BasicRabbids with a transparency mode, alpha blended
// in the forward pass with blend state 0x25..0x28 (pipeline state). With DO_DIFFUSE_LIGHTING or
// DO_SPECULAR_LIGHTING (flags 0x80 / 0x100) a draw is lit: precomputed lighting plus up to 3 omni
// and 6 spot lights per vertex, Phong specular on them and the box environment cube maps, with
// the normal map. Without either it only gets its self-illumination and the ambient (x AO).
// Units as in rabbids/sfxMat.metal: the scene target holds the colour before PackColor.
struct ForwardVertexOut {
    float4 position [[position]];
    float3 worldPos;
    float3 normal;       // f4_WNrmBinZ.xyz: world normal, normalised per vertex
    float3 tangent;      // f3_Tangent
    float3 binormal;     // f4_vtxLightingBinX.w, f4_WLDirBinY.w, f4_WNrmBinZ.w
    float2 uv0;
    float2 uv1;
    float4 color;        // vertex colour 0, raw
    float3 vtxLighting;  // f4_vtxLightingBinX.xyz
    float3 lightDir;     // f4_WLDirBinY.xyz
    float2 envAtt;       // f4_ViewPosEnv0Att.w, f4_Env1Att.w (x MAX_RGB10A2_RANGE)
};

vertex ForwardVertexOut vs_forward(VertexIn in [[stage_in]],
                                   constant FrameUniforms& frame [[buffer(1)]],
                                   constant DrawUniforms& draw [[buffer(2)]],
                                   constant GpuLight* lights [[buffer(3)]]) {
    ForwardVertexOut out;
    float4 world = draw.model * float4(in.position, 1.0);
    out.position = frame.viewProj * world;
    out.worldPos = world.xyz;
    out.uv0 = in.uv0;
    out.uv1 = in.uv1;
    out.color = in.color;
    const float3 n = normalize((draw.model * float4(in.normal, 0.0)).xyz);
    out.normal = n;
    // The forward binormal is cross(T, N), the G-buffer's cross(N, T) (known-bugs.md #13)
    const float3 t = normalize((draw.model * float4(in.tangent.xyz, 0.0)).xyz);
    out.tangent = t;
    out.binormal = normalize(cross(t, n) * in.tangent.w);
    out.vtxLighting = 0.0;
    out.lightDir = n * 0.0001;
    out.envAtt = 0.0;
    const uint flags = draw.forward.x;
    if (flags & (kBasicDiffuseLighting | kBasicSpecularLighting)) {
        accumulateLighting(frame, lights, draw.forwardLights, draw.forwardCounts.x, draw.forwardCounts.y, world.xyz, n, true,
                           out.vtxLighting, out.lightDir);
        // DO_ENV_LIGHTING: ComputeEnvLighting x MAX_RGB10A2_RANGE
        if (draw.forwardCounts.z) out.envAtt.x = envAttenuation(lights[draw.forwardCounts.z - 1], frame.lighting.y, world.xyz);
        if (draw.forwardCounts.w) out.envAtt.y = envAttenuation(lights[draw.forwardCounts.w - 1], frame.lighting.y, world.xyz);
        out.envAtt *= kMaxRgb10a2Range;
    }
    return out;
}

fragment float4 fs_forward(ForwardVertexOut in [[stage_in]],
                           constant FrameUniforms& frame [[buffer(1)]],
                           constant DrawUniforms& draw [[buffer(2)]],
                           texture2d<float> diffuse [[texture(0)]],
                           texture2d<float> lightmap [[texture(1)]],
                           texture2d<float> uv1Params [[texture(2)]],
                           texture2d<float> rgbaoTex [[texture(3)]],
                           texture2d<float> normalMap [[texture(4)]],
                           texturecube<float> env0 [[texture(8)]],
                           texturecube<float> env1 [[texture(9)]],
                           sampler samp [[sampler(0)]]) {
    GBufferVertexOut base;
    base.uv0 = in.uv0;
    base.uv1 = in.uv1;
    base.color = in.color;
    // PS_ComputeAlbedo; without USE_UV1_PARAMS the shader uses half4(0, 0, 0, 1)
    const float4 params = draw.params.z > 0.0 ? uv1Params.sample(samp, in.uv0) : float4(0.0, 0.0, 0.0, 1.0);
    float4 c = diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier;
    c *= mix(float4(1.0), vertexColor(draw, base), params.a);
    const float4 rgbao = getRgbao(draw, base, rgbaoTex, samp);
    const uint flags = draw.forward.x;
    float3 color;
    if (flags & (kBasicDiffuseLighting | kBasicSpecularLighting)) {
        // USE_BUMP_TEXTURE: GetWorldSpaceNormal on the interpolated T, B, N
        float3 normal;
        if (draw.features.w != 0) {
            const float4 texel = normalMap.sample(samp, in.uv0);
            float3 m;
            if (draw.features.w == 2) {  // USE_NORMALMAP_BC5
                m.xy = texel.xy * 2.0 - 1.0;
                m.z = sqrt(max(1.0 + dot(m.xy, -m.xy), 0.0));
            } else {
                m = texel.xyz * 2.0 - 1.0;
            }
            normal = normalize(m.x * in.tangent + m.y * in.binormal + m.z * in.normal);
        } else {
            normal = normalize(in.normal);
        }
        const float3 vertexLighting = in.vtxLighting;
        const float3 lightDir = normalize(in.lightDir);
        float3 pixelLighting = 0.0;
        if (flags & kBasicDiffuseLighting) pixelLighting += dot(normal, lightDir) * vertexLighting;
        const float3 viewDir = normalize(in.worldPos - frame.cameraPos.xyz);
        const float specIntensity = params.r;
        const float3 reflected = reflect(viewDir, normal);
        float3 specLight = 0.0;
        if (flags & kBasicSpecularLighting) {
            specLight = pow(saturate(dot(lightDir, reflected)), params.g * 100.0) * vertexLighting;
        }
        const float3 precomp = precompLighting(draw, frame, in.uv1, normal, rgbao.a, rgbao.rgb, lightmap, samp);
        color = c.rgb * (precomp + pixelLighting);
        if (flags & kBasicSpecularLighting) {
            // BOX_ENV0/1: the cube maps at the blur level from the _ENC map
            const float lod = params.b * 4.0;
            if (draw.forwardCounts.z) color += env0.sample(samp, reflected, level(lod)).rgb * in.envAtt.x * specIntensity * draw.rimParams.w;
            if (draw.forwardCounts.w) color += env1.sample(samp, reflected, level(lod)).rgb * in.envAtt.y * specIntensity * draw.rimParams.w;
            color += specIntensity * specLight;
        }
        if (draw.features.z) {  // USE_RIM
            const float nDotV = saturate(dot(-viewDir, normal));
            const float rim = pow(1.0 - nDotV, draw.rimParams.x) * draw.rimParams.y * params.r;
            color += rim * frame.rimColor.rgb;
        }
    } else {
        // Self-illumination and ambient only
        color = c.rgb * (rgbao.rgb * kMaxRgb10a2Range + rgbao.a * frame.ambient.rgb);
    }
    // ComputeForwardFogAndSmog: USE_FOG when the material allows it (smog volumes aren't drawn)
    if ((flags & kBasicFog) && frame.worldFogRange.y > 0.0) {
        float z = dot(in.worldPos - frame.cameraPos.xyz, frame.cameraForward.xyz);
        // the additive blend states 0x27 / 0x28 carry fog mode 1: fog towards black (0x5AFA10)
        color = mix(draw.forward.y ? float3(0.0) : frame.worldFog.rgb, color, fogTransmission(frame, z));
    }
    // PackColor into the RGB10A2 target
    return float4(clamp(color, 0.0, kMaxRgb10a2Range), saturate(c.a));
}
