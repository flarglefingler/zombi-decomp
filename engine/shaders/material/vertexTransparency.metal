// The trail's shipped VertexLitTransparency layer, from material/vertexTransparency.fx
// (vs_Transparency_NoLighting + ps_Transparency_Vertex, USE_RLI1 and USE_UV_TRANSFORM).
#include "include/CommonReg.h"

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
