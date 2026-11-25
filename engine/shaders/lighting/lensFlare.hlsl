// After lighting/lensFlare.fx: the occlusion queries and the flares' sprites (postprocess.md, Lens
// flares).

#include "include/CommonReg.hlsli"
#include "lighting/lensFlare.hlsli"
#include "zd/core/select.hlsli"

// Lens flares (drawn by 0xC13C60 into a half-size A8R8G8B8 buffer, which clamps each element's
// colour and alpha to 0..1 before the blend). One quad per flare element (lighting/lensFlare.hlsli).
// Visibility comes from an occlusion query on the view's helper cube under the flare's matrix
// (0xC13AC0), as in the original, eased each frame by zd/lighting/lensFlare.hlsl's
// cs_flare_visibility.
struct FlareQuery {
    float4 box[8];  // the helper cube's corners (-1..1 in the flare object's space), world space
    uint flare;
};

ConstantBuffer<FlareElement> element : SHADER_CBUFFER(2);
ConstantBuffer<FlareQuery> query : SHADER_CBUFFER(2);
StructuredBuffer<float> visibilityBuffer : SHADER_BUFFER(3);
RWStructuredBuffer<uint> hits : SHADER_RWBUFFER(3);
Texture2D<float4> sprite : SHADER_TEXTURE(1);
Texture2D<float4> dirt : SHADER_TEXTURE(2);
SamplerState samp : SHADER_SAMPLER(0);

// ps_Input
struct FlareOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float2 dirtUV : TEXCOORD1;
    float visibility : TEXCOORD2;
};

// The occlusion query (tech_LensFlare_OcclQuery; PC cache file 12, technique 4: four dp4 and a
// pixel shader that returns 0): the helper cube, drawn with the depth test against the G-buffer's
// depth and no writes. Any fragment that survives marks the flare visible.
static const uint kBoxTriangles[36] = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                       2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};

float4 VS_3D(uint vid : SV_VertexID) : SV_Position {
    return mul(frame.viewProj, query.box[kBoxTriangles[vid]]);
}

[earlydepthstencil] void PS_LensFlare_OcclQuery() {
    uint previous;
    InterlockedExchange(hits[query.flare], 1u, previous);
}

// VS_Main (tech_LensFlare_Render)
FlareOut VS_Main(uint vid : SV_VertexID) {
    float2 q = float2((vid & 1) ? 1.0 : -1.0, (vid & 2) ? 1.0 : -1.0);
    float2 p = q * element.centerHalf.zw;
    float2 r = float2(p.x * element.rotation.x + p.y * element.rotation.y, -p.x * element.rotation.y + p.y * element.rotation.x);
    r.x /= element.rotation.w;
    float2 uv = element.centerHalf.xy + r;
    FlareOut result;
    result.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    float2 t = q * 0.5 + 0.5;
    result.uv = scalarSelect(element.rotation.z > 0.0, float2(1.0 - t.x, t.y), float2(t.x, 1.0 - t.y));
    result.dirtUV = uv;  // screen position with y up, as the original samples it (so the image is flipped)
    result.visibility = visibilityBuffer[element.flare];
    // The original skips elements whose alpha with the visibility is under 1/255 (the CPU
    // only knows the alpha): the quad collapses to a point and draws nothing.
    if (element.color.a * result.visibility < 1.0 / 255.0) result.position = float4(0.0, 0.0, 0.0, 1.0);
    return result;
}

// PS_LensFlare_Render (PC cache file 12, technique 0: texld, [texld, mul,] mul oC0, r0, c0). The
// target is fixed point, so what leaves here is clamped to 0..1 before the SrcAlpha / One blend.
float4 PS_LensFlare_Render(FlareOut input) : SV_Target0 {
    float4 color = sprite.Sample(samp, input.uv);
    if (element.dirt.x > 0.0) {  // USE_DIRT_TEXTURE
        float4 d = dirt.Sample(samp, input.dirtUV);
        if (element.dirt.y > 0.0) d.rgb *= element.dirt.z;  // restored (zd/lighting/lensFlare.hlsl cs_restore_lens_dirt): stretch it
        color *= d;
    }
    color *= element.color;
    color.a *= input.visibility;
    return color;
}
