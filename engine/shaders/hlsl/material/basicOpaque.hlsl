// material/basicOpaque.fx, tech_CreateGBufMono, as material/basicOpaque.metal has it: the shipped diffuse-only BasicOpaque
// variants (Material 349 and Ground_Default). HLSL spike (README.md): this is the shader the invariance check rides on,
// since its position is the same model x view x projection product as rabbids/basic's, which stays Metal.
#include "include/CommonReg.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "include/precompLighting.hlsli"

struct BasicOpaqueOut {
    float4 position : SV_Position;
    float3 worldPos : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv0 : TEXCOORD2;
    float2 uv1 : TEXCOORD3;
    float4 color : TEXCOORD4;
    float3 objectPos : TEXCOORD5;
    float3 objectNormal : TEXCOORD6;
    float2 xyzScale : TEXCOORD7;
};

Texture2D<float4> diffuse : register(t0, space1);
Texture2D<float4> lightmap : register(t1, space1);
SamplerState samp : register(s0, space2);

BasicOpaqueOut GM_vs_Main(VertexIn input) {
    BasicOpaqueOut result;
    result.position = mul(draw.modelViewProj, float4(input.position, 1.0));
    result.worldPos = mul(draw.model, float4(input.position, 1.0)).xyz;
    result.normal = normalize(mul(draw.model, float4(input.normal, 0.0)).xyz);
    // ComputeSourceUV1: the ground's planar mapper supplies mat_UV1;
    // USE_XYZ_MAPPING below overrides diffuse UVs by its dominant object normal.
    float4 sourceUv = draw.features.x != 0 ? float4(input.position, 1.0) : float4(input.uv0, 0.0, 1.0);
    result.uv0 = float2(dot(sourceUv, draw.materialUv[0]), dot(sourceUv, draw.materialUv[1]));
    result.uv1 = input.uv1;
    result.color = input.color;
    // USE_XYZ_MAPPING (m_isLevelDesignMaterial at class +0x218) passes object position/normal and the lengths of the two
    // mat_UV1 rows to GM_ps_Main.
    result.objectPos = input.position;
    result.objectNormal = input.normal;
    result.xyzScale = float2(length(draw.materialUv[0].xyz), length(draw.materialUv[1].xyz));
    return result;
}

GBufferOut GM_ps_Main(BasicOpaqueOut input) {
    if (input.worldPos.z > frame.debug.x) discard;
    // ComputeMaterialDiffuseCoefPSHalf: no detail/mask/colour2 in these two materials.
    float2 uv = input.uv0;
    if (draw.features.y != 0) {
        float3 nAbs = abs(input.objectNormal);
        uv = nAbs.x >= max(nAbs.y, nAbs.z) ? input.objectPos.yz
           : nAbs.y >= max(nAbs.x, nAbs.z) ? input.objectPos.xz : input.objectPos.xy;
        uv *= input.xyzScale;
    }
    float4 color = diffuse.Sample(samp, uv) * draw.diffuseMultiplier;
    if (draw.features2.x & 1) color.rgb *= input.color.rgb * (255.0 / 128.0);
    if (draw.features2.x & 2) color.rgb *= draw.instanceColor.rgb;
    const float3 n = normalize(input.normal);
    GBufferOut result;
    result.albedo = float4(color.rgb / kBiasAlbedoFactor, draw.params.x > 0.0 ? 1.0 : 0.0);
    result.normal = float4(n, draw.params.w);
    result.precomp = float4(precompLighting(input.uv1, n, 1.0, float3(0.0, 0.0, 0.0), lightmap), 1.0);
    // 0x4EE3D0 uploads LightParam as (raw.x, 4*raw.y, raw.w, raw.z).
    // GBufferReadAll unscales only spec power (x100) and cube blur (x4).
    result.lightParams = float4(draw.rimParams.w, draw.rimParams.x / kSpecPowerScale, draw.rimParams.y * 4.0,
                                draw.rimParams.z * 0.25);
    return result;
}
