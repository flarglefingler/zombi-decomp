// Skies, after material/skyMat.fx (K3D_material_SkyMat): an unlit dome drawn after the lights
// and the fog (the sky renderer, view+0x2F18), depth-tested against the scene without writing
// depth. A vertical gradient on the direction in the dome's own space, with an optional back
// tint, halo and sun, or texture layers; layer 0 replaces the gradient.

#include "include/CommonReg.hlsli"

// PS_ElemConst and the defines
struct SkyUniforms {
    float4 c[16];  // PS_ElemConst (0x4D6740): c0 ColorUp, c1 ColorDown, c2 SlopeParam, c3 SunDir,
                   // c4 SunColor, c5 SunHaloColor, c6 SunPower, c7 ColorBack, c8 + 2i layer i
                   // scroll and scale, c9 + 2i layer i colour
    uint4 flags;   // x: bits 0-3 USE_LAYER0..3, 4 USE_SKY_SUN, 5 USE_HALO, 6 USE_COLORBACK
};

ConstantBuffer<SkyUniforms> k : SHADER_CBUFFER(3);
Texture2D<float4> layer0 : SHADER_TEXTURE(0);
Texture2D<float4> layer1 : SHADER_TEXTURE(1);
Texture2D<float4> layer2 : SHADER_TEXTURE(2);
Texture2D<float4> layer3 : SHADER_TEXTURE(3);
SamplerState samp : SHADER_SAMPLER(0);

// vs_Output
struct SkyVertexOut {
    float4 position : SV_Position;  // ISOLATE (every vertex stage's position is invariant: zd_spirv_to_msl)
    float3 localPos : TEXCOORD0;    // "WorldPos" in the shader, but the object-space position
    float2 uv : TEXCOORD1;
    float4 color : TEXCOORD2;       // vertex colour 0 (USE_RLI1), without basic.fx's x2
};

// vs_SkyMatMain
SkyVertexOut vs_SkyMatMain(VertexIn input) {
    SkyVertexOut result;
    result.position = mul(draw.modelViewProj, float4(input.position, 1.0));
    result.localPos = input.position;
    result.uv = input.uv0;
    result.color = float4(1.0, 1.0, 1.0, 1.0);
    if (draw.features2.x & 1) result.color = input.color;
    return result;
}

// ps_SkyMatMain
float4 ps_SkyMatMain(SkyVertexOut input) : SV_Target0 {
    const uint flags = k.flags.x;
    const float3 d = normalize(input.localPos);
    const float3 sunDir = k.c[3].xyz;
    float s = saturate(d.z * k.c[2].x + k.c[2].y);
    float t = max(1.0 - s * s, 1e-4);
    float3 sky = lerp(k.c[1].rgb, k.c[0].rgb, 1.0 - t * t * t);
    if (flags & 0x40) sky *= lerp(float3(1.0, 1.0, 1.0), k.c[7].rgb, saturate(pow(saturate(-dot(d, sunDir)), k.c[7].w)));
    if (flags & 0x20) sky = lerp(sky, k.c[5].rgb, pow(saturate(dot(d, sunDir)), k.c[6].y) * k.c[5].w);
    if (flags & 0x10) {
        float sd = saturate(dot(d, sunDir));
        sky = lerp(sky, k.c[4].rgb, saturate(pow(sd, k.c[6].x) * k.c[6].z + k.c[6].w) * k.c[4].w);
    }
    float alpha = 1.0;
    if (flags & 0x1) {  // USE_LAYER0: replaces the gradient
        float4 l = layer0.Sample(samp, input.uv + k.c[8].xy);
        l.rgb *= k.c[9].rgb * input.color.rgb;
        sky = l.rgb * (1.0 + l.a * k.c[9].a);
        alpha = l.a;  // skyMat.fx keeps layer 0 alpha, even when higher layers change RGB.
    }
    if (flags & 0x2) {
        float4 l = layer1.Sample(samp, input.uv + k.c[10].xy) * k.c[11] * input.color;
        sky = lerp(sky, l.rgb, l.a);
    }
    if (flags & 0x4) {
        float4 l = layer2.Sample(samp, input.uv + k.c[12].xy) * k.c[13] * input.color;
        sky = lerp(sky, l.rgb, l.a);
    }
    if (flags & 0x8) {
        float4 l = layer3.Sample(samp, input.uv + k.c[14].xy) * k.c[15] * input.color;
        sky = lerp(sky, l.rgb, l.a);
    }
    return float4(sky, alpha);
}
