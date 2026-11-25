// The trail's shipped VertexLitTransparency layer, from material/vertexTransparency.fx
// (vs_Transparency_NoLighting + ps_Transparency_Vertex, USE_RLI1; the cached
// technique-1 VS has no USE_UV_TRANSFORM despite the material's stored modifier).
#include "include/CommonReg.hlsli"
#include "include/forwardLighting.hlsli"

// The trail's vertices, 24 bytes each: packed_float3 position, packed_float2 uv, four colour bytes (a byte buffer, as the
// Metal source's packed struct)
ByteAddressBuffer trailVertices : SHADER_BUFFER(0);
static const uint kTrailVertexSize = 24;

cbuffer TrailUniforms : SHADER_CBUFFER(2) {
    float4 trailUv[2];
    float4 trailColor;
};

struct TrailOut {
    float4 position : SV_Position;  // ISOLATE (every vertex stage's position is invariant: zd_spirv_to_msl)
    float2 uv : TEXCOORD0;
    float4 color : TEXCOORD1;
};

Texture2D<float4> diffuse : SHADER_TEXTURE(0);
SamplerState samp : SHADER_SAMPLER(0);

TrailOut vs_Transparency_NoLighting(uint vid : SV_VertexID) {
    const uint offset = vid * kTrailVertexSize;
    const float3 position = asfloat(trailVertices.Load3(offset));
    const float2 uv = asfloat(trailVertices.Load2(offset + 12));
    const uint packedColor = trailVertices.Load(offset + 20);
    const float4 vertexColor = float4(uint4(packedColor & 0xFF, (packedColor >> 8) & 0xFF, (packedColor >> 16) & 0xFF,
                                            packedColor >> 24));  // uchar4
    TrailOut result;
    result.position = mul(frame.viewProj, float4(position, 1));
    result.uv = float2(dot(float3(uv, 1), float3(trailUv[0].x, trailUv[0].y, trailUv[0].w)),
                       dot(float3(uv, 1), float3(trailUv[1].x, trailUv[1].y, trailUv[1].w)));
    // PC USE_RLI1: vertex colour bytes divided by 128; alpha saturated after multiplication.
    result.color = trailColor * (vertexColor / 128.0);
    result.color.a = min(result.color.a, 1.0);
    return result;
}

float4 ps_Transparency_Vertex(TrailOut input) : SV_Target0 {
    // The active layer has no detail, environment, depth bias, or fog textures.
    return diffuse.Sample(samp, input.uv) * input.color;
}

// The bus windows' lit variant of the same cached file (technique 0). The PC
// vertex shader applies full Lambert diffuse, unlike BasicRabbids' biased light.
struct LitTransparencyOut {
    float4 position : SV_Position;  // ISOLATE
    float2 uv : TEXCOORD0;
    float4 color : TEXCOORD1;
};

LitTransparencyOut vs_Transparency_Vertex(VertexIn input) {
    LitTransparencyOut result;
    const float3 p = mul(draw.model, float4(input.position, 1.0)).xyz;
    const float3 n = normalize(mul(draw.model, float4(input.normal, 0.0)).xyz);
    result.position = mul(draw.modelViewProj, float4(input.position, 1.0));
    result.uv = input.uv0 * draw.uvScale.xy;
    float3 lit = frame.ambient.rgb;
    for (uint i = 0; i < draw.forwardCounts.x + draw.forwardCounts.y; i++) {
        const GpuLight l = lights[draw.forwardLights[i / 4][i % 4]];
        const float3 delta = l.position.xyz - p;
        const float dist = length(delta);
        const float3 dir = delta / max(dist, 1e-5);
        float att = saturate(dot(n, dir)) * saturate(dist * l.info.x + l.info.y);
        if (i >= draw.forwardCounts.x) att *= saturate(dot(dir, -l.direction.xyz) * l.info.z + l.info.w);
        lit += forwardLightColor(l) * att;
    }
    result.color = float4(lit * draw.diffuseMultiplier.rgb + draw.decalDiffuse.rgb,
                          draw.diffuseMultiplier.a);  // VS_Element.f4_SelfIllum.xyz
    if (draw.features2.x & 1) result.color *= input.color * (255.0 / 128.0);
    result.color.a = min(result.color.a, 1.0);
    return result;
}

float4 ps_Transparency_Vertex_Scene(LitTransparencyOut input) : SV_Target0 {
    return diffuse.Sample(samp, input.uv) * input.color;
}

LitTransparencyOut vs_Transparency_NoLighting_Scene(VertexIn input) {
    LitTransparencyOut result;
    result.position = mul(draw.modelViewProj, float4(input.position, 1.0));
    result.uv = input.uv0 * draw.uvScale.xy;
    result.color = draw.diffuseMultiplier;
    if (draw.features2.x & 1) result.color *= input.color * (255.0 / 128.0);
    result.color.a = min(result.color.a, 1.0);
    return result;
}
