// The trail's shipped VertexLitTransparency layer, from material/vertexTransparency.fx
// (vs_Transparency_NoLighting + ps_Transparency_Vertex, USE_RLI1; the cached
// technique-1 VS has no USE_UV_TRANSFORM despite the material's stored modifier).
#include "include/CommonReg.h"
#include "include/forwardLighting.h"

struct TrailVertex {
    packed_float3 position;
    packed_float2 uv;
    uchar4 color;
};

struct TrailUniforms {
    float4 uv[2];
    float4 color;
};

struct TrailOut {
    float4 position [[position, invariant]];
    float2 uv;
    float4 color;
};

vertex TrailOut vs_Transparency_NoLighting(const device TrailVertex* vertices [[buffer(0)]],
                                            constant FrameUniforms& frame [[buffer(1)]],
                                            constant TrailUniforms& k [[buffer(2)]],
                                            uint vid [[vertex_id]]) {
    TrailVertex in = vertices[vid];
    TrailOut out;
    out.position = frame.viewProj * float4(float3(in.position), 1);
    const float2 uv = float2(in.uv);
    out.uv = float2(dot(float3(uv, 1), float3(k.uv[0].x, k.uv[0].y, k.uv[0].w)),
                    dot(float3(uv, 1), float3(k.uv[1].x, k.uv[1].y, k.uv[1].w)));
    // PC USE_RLI1: vertex colour bytes divided by 128; alpha saturated after multiplication.
    out.color = k.color * (float4(in.color) / 128.0);
    out.color.a = min(out.color.a, 1.0);
    return out;
}

fragment float4 ps_Transparency_Vertex(TrailOut in [[stage_in]],
                                        texture2d<float> diffuse [[texture(0)]],
                                        sampler samp [[sampler(0)]]) {
    // The active layer has no detail, environment, depth bias, or fog textures.
    return diffuse.sample(samp, in.uv) * in.color;
}

// The bus windows' lit variant of the same cached file (technique 0). The PC
// vertex shader applies full Lambert diffuse, unlike BasicRabbids' biased light.
struct LitTransparencyOut {
    float4 position [[position, invariant]];
    float2 uv;
    float4 color;
};

vertex LitTransparencyOut vs_Transparency_Vertex(VertexIn in [[stage_in]],
                                                  constant FrameUniforms& frame [[buffer(1)]],
                                                  constant DrawUniforms& draw [[buffer(2)]],
                                                  constant GpuLight* lights [[buffer(3)]]) {
    LitTransparencyOut out;
    float3 p = (draw.model * float4(in.position, 1.0)).xyz;
    float3 n = normalize((draw.model * float4(in.normal, 0.0)).xyz);
    out.position = draw.modelViewProj * float4(in.position, 1.0);
    out.uv = in.uv0 * draw.uvScale.xy;
    float3 lit = frame.ambient.rgb;
    for (uint i = 0; i < draw.forwardCounts.x + draw.forwardCounts.y; i++) {
        constant GpuLight& l = lights[draw.forwardLights[i / 4][i % 4]];
        float3 delta = l.position.xyz - p;
        float dist = length(delta);
        float3 dir = delta / max(dist, 1e-5);
        float att = saturate(dot(n, dir)) * saturate(dist * l.info.x + l.info.y);
        if (i >= draw.forwardCounts.x) att *= saturate(dot(dir, -l.direction.xyz) * l.info.z + l.info.w);
        lit += forwardLightColor(frame, l) * att;
    }
    out.color = float4(lit * draw.diffuseMultiplier.rgb + draw.decalDiffuse.rgb,
                       draw.diffuseMultiplier.a);  // VS_Element.f4_SelfIllum.xyz
    if (draw.features2.x & 1) out.color *= in.color * (255.0 / 128.0);
    out.color.a = min(out.color.a, 1.0);
    return out;
}

fragment float4 ps_Transparency_Vertex_Scene(LitTransparencyOut in [[stage_in]],
                                              texture2d<float> diffuse [[texture(0)]],
                                              sampler samp [[sampler(0)]]) {
    return diffuse.sample(samp, in.uv) * in.color;
}

vertex LitTransparencyOut vs_Transparency_NoLighting_Scene(VertexIn in [[stage_in]],
                                                            constant DrawUniforms& draw [[buffer(2)]]) {
    LitTransparencyOut out;
    out.position = draw.modelViewProj * float4(in.position, 1.0);
    out.uv = in.uv0 * draw.uvScale.xy;
    out.color = float4(draw.diffuseMultiplier);
    if (draw.features2.x & 1) out.color *= in.color * (255.0 / 128.0);
    out.color.a = min(out.color.a, 1.0);
    return out;
}
