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

// Forward pass for USE_ALPHABLEND materials (basic.fx FW_ps_Main without dynamic lights):
// albedo * precomputed lighting, blended over the lit scene.
fragment float4 fs_forward_blend(GBufferVertexOut in [[stage_in]],
                                 constant FrameUniforms& frame [[buffer(1)]],
                                 constant DrawUniforms& draw [[buffer(2)]],
                                 texture2d<float> diffuse [[texture(0)]],
                                 texture2d<float> lightmap [[texture(1)]],
                                 texture2d<float> uv1Params [[texture(2)]],
                                 texture2d<float> rgbaoTex [[texture(3)]],
                                 sampler samp [[sampler(0)]]) {
    float4 c = diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier;
    float blend = draw.params.z > 0.0 ? uv1Params.sample(samp, in.uv0).a : 1.0;
    c *= mix(float4(1.0), vertexColor(draw, in), blend);
    float3 n = normalize(in.normal);
    float4 rgbao = getRgbao(draw, in, rgbaoTex, samp);
    float3 light = precompLighting(draw, frame, in.uv1, n, rgbao.a, rgbao.rgb, lightmap, samp);
    float3 color = c.rgb * light;
    // USE_FOG (ComputeForwardFogAndSmog), before the colour is packed
    if (frame.worldFogRange.y > 0.0) {
        float z = dot(in.worldPos - frame.cameraPos.xyz, frame.cameraForward.xyz);
        color = mix(frame.worldFog.rgb, color, fogTransmission(frame, z));
    }
    return float4(color, c.a);
}
