// Volumetric light shafts, after lighting/lightShaft.fx: the NO_SHAPE, NO_MODUL variant (PC cache
// blobs 57570 / 58546), the shape one (1323118), the modulation one (845070 / 847714) and both
// (474970 / 474366). A spot light with flags 0x240 (shadows and shaft) and a
// shadow map draws K3D_ShaftVisual (0x4C6190): 20 + 20 planes through its apex and 40 cross
// sections, scaled over its cone (0x5063D0). Each slice adds its colour where the shadow map
// lets the light through, screen-blended into a quarter-size target (0x4C8510); the target is
// blurred (0x4C80D0) and screen-blended onto the scene after the transparent draws (0x4C7FA0,
// core/utils.hlsl ps_MulConst_Shaft).

#include "include/CommonReg.hlsli"

// VS_Const (VS_SHAFT_CONST) and PS_Const (PS_SHAFT_CONST)
struct ShaftUniforms {
    float4x4 world;      // slice mesh -> world
    float4x4 lightProj;  // world -> the light's shadow map
    float4 lightPos;     // f4_WorldLightPosDir: the spot's position; w: its shadow map's resolution
    float4 distFade;     // -1 / (far' - near), far' / (far' - near)
    float4 color;        // PS f4_Color: colour x luminance x |multiplier| x fade x intensity x 0.05
    float4 modParam;     // f4_ModParam: x shaft clock x speed modulator, y scale modulator x 4
    uint4 misc;          // x: shadow map slice, y: 1 with a shape texture, z: 1 with a modulation texture
};

ConstantBuffer<ShaftUniforms> shaftConsts : SHADER_CBUFFER(2);
Texture2D<float> sceneDepth : SHADER_TEXTURE(0);
Texture2DArray<float> shadowMaps : SHADER_TEXTURE(1);
Texture2D<float4> shapeTex : SHADER_TEXTURE(2);
Texture2D<float4> modulationTex : SHADER_TEXTURE(3);
SamplerComparisonState shadowSampler : SHADER_SAMPLER(0);
SamplerState shapeSampler : SHADER_SAMPLER(1);
SamplerState modSampler : SHADER_SAMPLER(2);

// vs_Shaft_Input
struct ShaftIn {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv0 : TEXCOORD0;  // the slice's pattern plus its random walk (0x4C6190)
    [[vk::location(3)]] float2 uv1 : TEXCOORD1;  // the slice's scroll direction
};

// vs_Shaft_Output
struct ShaftOut {
    float4 position : SV_Position;
    float4 lightClip : TEXCOORD0;
    float att : TEXCOORD1;
    float2 modCoord : TEXCOORD2;
};

// The column N of a float4x4 (Metal's m[N]; HLSL's m[N] is the row): the world matrix's axes
float3 matrixColumn(float4x4 m, uint column) {
    return float3(m[0][column], m[1][column], m[2][column]);
}

// vs_Main_Shaft: the slice's facing (|N . V|) times the light's distance attenuation.
ShaftOut vs_Main_Shaft(ShaftIn input) {
    const float4 world = mul(shaftConsts.world, float4(input.position, 1.0));
    ShaftOut result;
    result.position = mul(frame.viewProj, world);
    result.lightClip = mul(shaftConsts.lightProj, world);
    // The normals go through the inverse transpose (mat_WIT: 0x4C8510 inverts the world matrix
    // with 0xB69630). The mesh is scaled unevenly (wider along the axis than across), and with
    // orthogonal axes M^-T n = M (n / |column|^2).
    const float3 x = matrixColumn(shaftConsts.world, 0);
    const float3 y = matrixColumn(shaftConsts.world, 1);
    const float3 z = matrixColumn(shaftConsts.world, 2);
    const float3 s2 = float3(dot(x, x), dot(y, y), dot(z, z));
    const float3 n = normalize(mul(shaftConsts.world, float4(input.normal / s2, 0.0)).xyz);
    result.att = abs(dot(n, normalize(frame.cameraPos.xyz - world.xyz)));
    result.att *= saturate(distance(world.xyz, shaftConsts.lightPos.xyz) * shaftConsts.distFade.x + shaftConsts.distFade.y);
    // f2_ModCoord (blob 845070: mul r0.xy, c24.x, v3; mad o3.xy, v2, c24.y, r0)
    result.modCoord = input.uv0 * shaftConsts.modParam.y + input.uv1 * shaftConsts.modParam.x;
    return result;
}

// ps_Main_Shaft: shadow x attenuation x colour, behind nothing opaque (the reduced depth buffer
// of 0x4C82F0, tech_ZBufResize: one full-size depth sample per quarter-size pixel). The shadow is one hardware-compared
// bilinear tap (fFetchShadowMapLod) at the slice's own depth, without a bias. The mesh reaches past
// the shadow map's frustum (1.05 x bigAlpha against bigAlpha, and the pyramid's corners): there the
// original's clamp sampler repeats the map's edge, which the clamp to the map's corner of the slice
// reproduces (renderShadowMaps).
float4 ps_Main_Shaft(ShaftOut input) : SV_Target0 {
    uint depthWidth, depthHeight;
    sceneDepth.GetDimensions(depthWidth, depthHeight);
    const uint2 size = uint2(depthWidth, depthHeight);
    const uint2 px = min(uint2(input.position.xy) * 4 + 2, size - 1);
    if (input.position.z > sceneDepth.Load(int3(px, 0))) discard;
    const float resolution = shaftConsts.lightPos.w;
    float shadow = 1.0;
    if (input.lightClip.w > 0.0 && resolution > 0.0) {
        const float3 ndc = input.lightClip.xyz / input.lightClip.w;
        const float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
        const float2 texel = clamp(uv * resolution, 0.5, resolution - 0.5);
        uint mapWidth, mapHeight, mapSlices;
        shadowMaps.GetDimensions(mapWidth, mapHeight, mapSlices);
        shadow = shadowMaps.SampleCmp(shadowSampler, float3(texel / float2(mapWidth, mapHeight), shaftConsts.misc.x), ndc.z);
        // Shape variant (PC cache blob 1323118): x tex2Dproj(samp_Attenuation, f4_ShapePos).x, the
        // texture projected over the light's frustum (mat_ShapeProj = world x the shadow camera x
        // the 0.5 / -0.5 texture matrix, 0x4C8510). Its sampler state is the texture's own (the host binds it).
        if (shaftConsts.misc.y) shadow *= shapeTex.Sample(shapeSampler, uv).r;
    }
    // Modulation variant (blob 847714): x tex2D(samp_ShaftMod, f2_ModCoord).x. Its sampler state is
    // the texture's own (0x4ACCB0, the host binds it): wrap in the shipped ones, as the coordinates scroll without bound.
    if (shaftConsts.misc.z) shadow *= modulationTex.Sample(modSampler, input.modCoord).r;
    return shadow * input.att * shaftConsts.color;
}

// ps_Main_ShaftBlur (tech_ShaftBlur, 0x4C80D0): the mean of 3 taps at 0 and +-1.5 texels,
// horizontally then vertically. The vertical pass steps 1.5 / width, not 1.5 / height
// (known-bugs.md #17). Its vs_Main_ShaftBlur is core/utils.hlsl's vs_Copy.
cbuffer ShaftBlurStep : SHADER_CBUFFER(0) {
    float2 blurStep;
};
Texture2D<float4> shaftTex : SHADER_TEXTURE(0);
SamplerState linearSampler : SHADER_SAMPLER(0);

float4 ps_Main_ShaftBlur(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    return (shaftTex.Sample(linearSampler, uv - blurStep) + shaftTex.Sample(linearSampler, uv) +
            shaftTex.Sample(linearSampler, uv + blurStep)) / 3.0;
}
