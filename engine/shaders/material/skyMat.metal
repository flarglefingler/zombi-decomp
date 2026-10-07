// Skies, after material/skyMat.fx (K3D_material_SkyMat): an unlit dome drawn after the lights
// and the fog (the sky renderer, view+0x2F18), depth-tested against the scene without writing
// depth. A vertical gradient on the direction in the dome's own space, with an optional back
// tint, halo and sun, or texture layers; layer 0 replaces the gradient.

#include "include/CommonReg.h"

// PS_ElemConst and the defines
struct SkyUniforms {
    float4 c[16];  // PS_ElemConst (0x4D6740): c0 ColorUp, c1 ColorDown, c2 SlopeParam, c3 SunDir,
                   // c4 SunColor, c5 SunHaloColor, c6 SunPower, c7 ColorBack, c8 + 2i layer i
                   // scroll and scale, c9 + 2i layer i colour
    uint4 flags;   // x: bits 0-3 USE_LAYER0..3, 4 USE_SKY_SUN, 5 USE_HALO, 6 USE_COLORBACK
};

// vs_Output
struct SkyVertexOut {
    float4 position [[position, invariant]];  // ISOLATE (see CMakeLists.txt)
    float3 localPos;  // "WorldPos" in the shader, but the object-space position
    float2 uv;
    float4 color;     // vertex colour 0 (USE_RLI1), without basic.fx's x2
};

// vs_SkyMatMain
vertex SkyVertexOut vs_SkyMatMain(VertexIn in [[stage_in]],
                                  constant FrameUniforms& frame [[buffer(1)]],
                                  constant DrawUniforms& draw [[buffer(2)]]) {
    SkyVertexOut out;
    out.position = draw.modelViewProj * float4(in.position, 1.0);
    out.localPos = in.position;
    out.uv = in.uv0;
    out.color = (draw.features2.x & 1) ? in.color : float4(1.0);
    return out;
}

// ps_SkyMatMain
fragment float4 ps_SkyMatMain(SkyVertexOut in [[stage_in]],
                              constant SkyUniforms& k [[buffer(3)]],
                              texture2d<float> layer0 [[texture(0)]],
                              texture2d<float> layer1 [[texture(1)]],
                              texture2d<float> layer2 [[texture(2)]],
                              texture2d<float> layer3 [[texture(3)]],
                              sampler samp [[sampler(0)]]) {
    const uint flags = k.flags.x;
    const float3 d = normalize(in.localPos);
    const float3 sunDir = k.c[3].xyz;
    float s = saturate(d.z * k.c[2].x + k.c[2].y);
    float t = max(1.0 - s * s, 1e-4);
    float3 sky = mix(k.c[1].rgb, k.c[0].rgb, 1.0 - t * t * t);
    if (flags & 0x40) sky *= mix(float3(1.0), k.c[7].rgb, saturate(pow(saturate(-dot(d, sunDir)), k.c[7].w)));
    if (flags & 0x20) sky = mix(sky, k.c[5].rgb, pow(saturate(dot(d, sunDir)), k.c[6].y) * k.c[5].w);
    if (flags & 0x10) {
        float sd = saturate(dot(d, sunDir));
        sky = mix(sky, k.c[4].rgb, saturate(pow(sd, k.c[6].x) * k.c[6].z + k.c[6].w) * k.c[4].w);
    }
    float alpha = 1.0;
    if (flags & 0x1) {  // USE_LAYER0: replaces the gradient
        float4 l = layer0.sample(samp, in.uv + k.c[8].xy);
        l.rgb *= k.c[9].rgb * in.color.rgb;
        sky = l.rgb * (1.0 + l.a * k.c[9].a);
        alpha = l.a;  // skyMat.fx keeps layer 0 alpha, even when higher layers change RGB.
    }
    if (flags & 0x2) {
        float4 l = layer1.sample(samp, in.uv + k.c[10].xy) * k.c[11] * in.color;
        sky = mix(sky, l.rgb, l.a);
    }
    if (flags & 0x4) {
        float4 l = layer2.sample(samp, in.uv + k.c[12].xy) * k.c[13] * in.color;
        sky = mix(sky, l.rgb, l.a);
    }
    if (flags & 0x8) {
        float4 l = layer3.sample(samp, in.uv + k.c[14].xy) * k.c[15] * in.color;
        sky = mix(sky, l.rgb, l.a);
    }
    return float4(sky, alpha);
}
