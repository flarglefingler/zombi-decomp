// Viewer shaders. Hand-written Metal, not translated from the game's HLSL.
//
// Materials follow the engine's three render paths (see docs/formats/material.md):
//   opaque  - G-buffer pass in the game
//   mask    - USE_ALPHATEST: discard below the alpha threshold
//   blend   - forward pass with USE_ALPHABLEND
//
// Lighting is a placeholder (sky + sun) until baked lighting (lightmaps, RLI) is decoded.
// Colours stay in gamma space, like the D3D9 original.

#include <metal_stdlib>
using namespace metal;

struct VertexIn {
    float3 position [[attribute(0)]];
    float3 normal   [[attribute(1)]];
    float2 uv0      [[attribute(2)]];
    float2 uv1      [[attribute(3)]];
};

struct FrameUniforms {
    float4x4 viewProj;
    float4 cameraPos;
    float4 sunDir;       // xyz: direction toward the sun
    float4 params;       // x: alpha test threshold
};

struct DrawUniforms {
    float4x4 model;
};

struct VertexOut {
    float4 position [[position]];
    float3 normal;
    float2 uv0;
};

vertex VertexOut vs_main(VertexIn in [[stage_in]],
                         constant FrameUniforms& frame [[buffer(1)]],
                         constant DrawUniforms& draw [[buffer(2)]]) {
    VertexOut out;
    float4 world = draw.model * float4(in.position, 1.0);
    out.position = frame.viewProj * world;
    out.normal = (draw.model * float4(in.normal, 0.0)).xyz;
    out.uv0 = in.uv0;
    return out;
}

static float3 placeholderLighting(float3 albedo, float3 normal, constant FrameUniforms& frame) {
    float3 n = normalize(normal);
    float sky = 0.5 + 0.5 * n.z;                   // Z is up
    float sun = saturate(dot(n, frame.sunDir.xyz));
    return albedo * (0.45 + 0.35 * sky + 0.35 * sun);
}

fragment float4 fs_opaque(VertexOut in [[stage_in]],
                          constant FrameUniforms& frame [[buffer(1)]],
                          texture2d<float> diffuse [[texture(0)]],
                          sampler samp [[sampler(0)]]) {
    float4 c = diffuse.sample(samp, in.uv0);
    return float4(placeholderLighting(c.rgb, in.normal, frame), 1.0);
}

fragment float4 fs_mask(VertexOut in [[stage_in]],
                        constant FrameUniforms& frame [[buffer(1)]],
                        texture2d<float> diffuse [[texture(0)]],
                        sampler samp [[sampler(0)]]) {
    float4 c = diffuse.sample(samp, in.uv0);
    if (c.a < frame.params.x) discard_fragment();
    return float4(placeholderLighting(c.rgb, in.normal, frame), 1.0);
}

fragment float4 fs_blend(VertexOut in [[stage_in]],
                         constant FrameUniforms& frame [[buffer(1)]],
                         texture2d<float> diffuse [[texture(0)]],
                         sampler samp [[sampler(0)]]) {
    float4 c = diffuse.sample(samp, in.uv0);
    return float4(placeholderLighting(c.rgb, in.normal, frame), c.a);
}
