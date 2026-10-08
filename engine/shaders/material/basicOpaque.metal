// material/basicOpaque.fx, tech_CreateGBufMono, for the shipped diffuse-only
// BasicOpaque variants (Material 349 and Ground_Default). The PC cache's file 16,
// technique 0 has the plain VS/PS pair 0x10/0x810 and the lightmap/SH masks.
#include "include/CommonReg.h"
#include "include/ReadGBuffer.h"
#include "lighting/precompLighting.h"

struct BasicOpaqueOut {
    float4 position [[position, invariant]];
    float3 worldPos;
    float3 normal;
    float2 uv0;
    float2 uv1;
    float4 color;
    float3 objectPos;
    float3 objectNormal;
    float2 xyzScale;
};

vertex BasicOpaqueOut GM_vs_Main(VertexIn in [[stage_in]],
                                 constant DrawUniforms& draw [[buffer(2)]]) {
    BasicOpaqueOut out;
    out.position = draw.modelViewProj * float4(in.position, 1.0);
    out.worldPos = (draw.model * float4(in.position, 1.0)).xyz;
    out.normal = normalize((draw.model * float4(in.normal, 0.0)).xyz);
    // ComputeSourceUV1: the ground's planar mapper supplies mat_UV1;
    // USE_XYZ_MAPPING below overrides diffuse UVs by its dominant object normal.
    float4 sourceUv = draw.features.x ? float4(in.position, 1.0) : float4(in.uv0, 0.0, 1.0);
    out.uv0 = float2(dot(sourceUv, draw.materialUv[0]), dot(sourceUv, draw.materialUv[1]));
    out.uv1 = in.uv1;
    out.color = in.color;
    // USE_XYZ_MAPPING (m_isLevelDesignMaterial at class +0x218) passes object
    // position/normal and the lengths of the two mat_UV1 rows to GM_ps_Main.
    out.objectPos = in.position;
    out.objectNormal = in.normal;
    out.xyzScale = float2(length(draw.materialUv[0].xyz), length(draw.materialUv[1].xyz));
    return out;
}

fragment GBufferOut GM_ps_Main(BasicOpaqueOut in [[stage_in]],
                               constant FrameUniforms& frame [[buffer(1)]],
                               constant DrawUniforms& draw [[buffer(2)]],
                               texture2d<float> diffuse [[texture(0)]],
                               texture2d<float> lightmap [[texture(1)]],
                               sampler samp [[sampler(0)]]) {
    if (in.worldPos.z > frame.debug.x) discard_fragment();
    // ComputeMaterialDiffuseCoefPSHalf: no detail/mask/colour2 in these two materials.
    float2 uv = in.uv0;
    if (draw.features.y) {
        float3 nAbs = abs(in.objectNormal);
        uv = nAbs.x >= max(nAbs.y, nAbs.z) ? in.objectPos.yz
           : nAbs.y >= max(nAbs.x, nAbs.z) ? in.objectPos.xz : in.objectPos.xy;
        uv *= in.xyzScale;
    }
    float4 color = diffuse.sample(samp, uv) * draw.diffuseMultiplier;
    if (draw.features2.x & 1) color.rgb *= in.color.rgb * (255.0 / 128.0);
    if (draw.features2.x & 2) color.rgb *= draw.instanceColor.rgb;
    const float3 n = normalize(in.normal);
    GBufferOut out;
    out.albedo = float4(color.rgb / kBiasAlbedoFactor, draw.params.x > 0.0 ? 1.0 : 0.0);
    out.normal = float4(n, draw.params.w);
    out.precomp = float4(precompLighting(draw, frame, in.uv1, n, 1.0, float3(0.0), lightmap, samp), 1.0);
    // 0x4EE3D0 uploads LightParam as (raw.x, 4*raw.y, raw.w, raw.z).
    // GBufferReadAll unscales only spec power (x100) and cube blur (x4).
    out.lightParams = float4(draw.rimParams.w, draw.rimParams.x / kSpecPowerScale,
                             draw.rimParams.y * 4.0, draw.rimParams.z * 0.25);
    return out;
}
