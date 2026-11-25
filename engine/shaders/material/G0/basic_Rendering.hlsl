// After material/G0/basic_Rendering.fx's Fire shaders: what FIRe, the HUD's Flash player, draws
// with (tech_FireBasicTex, tech_FireBasicTexUVGen; docs/formats/fire.md 2.4). The render device
// picks the technique and the defines per draw (0x4C1780, 0x4C0800). The file's other techniques
// (tech_BasicTex, tech_LightMap, tech_CopyLightMap) aren't FIRe's and aren't here.
//
// The game compiles one shader per set of defines; here they are specialisation constants of the same names (the
// same indices: Render/Metal/UserInterface.mm sets them per pipeline), which the cross-compiler turns into Metal
// function constants. A draw's combination is picked when its pipeline is made, not when the library is built.
#include "system/system.hlsli"

[[vk::constant_id(0)]] const bool FIRE_USE_TEX = false;
[[vk::constant_id(1)]] const bool FIRE_USE_COLOR = false;
[[vk::constant_id(2)]] const bool FIRE_VS_UV_INPUT = false;
[[vk::constant_id(3)]] const bool FIRE_VS_COLOR_INPUT = false;
[[vk::constant_id(4)]] const bool FIRE_USE_MULT_ALPHABLEND = false;
[[vk::constant_id(5)]] const bool TEX_IN_BC4 = false;

// VS_ObjConst.mat_WVP, VS_FireUVConst.mat_FireUV, VS_FireConst.colorTransformMul and PS_ElemConst.colorTransformAdd, one
// block per draw
struct FireConst {
    float4x4 mat_WVP;
    float4x4 mat_FireUV;
    float4 colorTransformMul;
    float4 colorTransformAdd;
};

ConstantBuffer<FireConst> fire : SHADER_CBUFFER(1);
Texture2D<min16float4> samp_Texture : SHADER_TEXTURE(0);
SamplerState textureSampler : SHADER_SAMPLER(0);

struct FireVertex {
    [[vk::location(0)]] float2 position : POSITION;
    [[vk::location(1)]] float2 uv : TEXCOORD0;      // present with FIRE_VS_UV_INPUT
    [[vk::location(2)]] float4 diffuse : COLOR0;    // present with FIRE_VS_COLOR_INPUT
};

// VS_FIRE_OUTPUT
struct FireOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;       // FIRE_USE_TEX
    float4 diffuse : TEXCOORD1;  // FIRE_USE_COLOR
};

// VS_FireBasicTex: positions with their own UVs (the glyph quads)
FireOut VS_FireBasicTex(FireVertex input) {
    const float4 diffuse = FIRE_VS_COLOR_INPUT ? input.diffuse : float4(1.0, 1.0, 1.0, 1.0);
    const float2 uv = FIRE_VS_UV_INPUT ? input.uv : float2(0.0, 0.0);
    FireOut result;
    result.position = mul(fire.mat_WVP, float4(input.position, 0.0, 1.0));
    result.diffuse = FIRE_USE_COLOR ? diffuse * fire.colorTransformMul : float4(1.0, 1.0, 1.0, 1.0);
    result.uv = FIRE_USE_TEX ? float2(uv.x, 1.0 - uv.y) : float2(0.0, 0.0);  // the textures are stored bottom-up
    return result;
}

// VS_FireBasicTexUVGen: the UVs from the positions through mat_FireUV (the bitmap fills)
FireOut VS_FireBasicTexUVGen(FireVertex input) {
    const float4 diffuse = FIRE_VS_COLOR_INPUT ? input.diffuse : float4(1.0, 1.0, 1.0, 1.0);
    FireOut result;
    result.position = mul(fire.mat_WVP, float4(input.position, 0.0, 1.0));
    result.diffuse = FIRE_USE_COLOR ? diffuse * fire.colorTransformMul : float4(1.0, 1.0, 1.0, 1.0);
    float2 uv = mul(fire.mat_FireUV, float4(input.position, 0.0, 1.0)).xy;
    result.uv = FIRE_USE_TEX ? float2(uv.x, 1.0 - uv.y) : float2(0.0, 0.0);
    return result;
}

// alphaBlendMultiply: a multiply blend's source, white where it's transparent
min16float4 alphaBlendMultiply(min16float4 color) { return color * color.a + min16float4(1.0, 1.0, 1.0, 1.0) * (1.0 - color.a); }

// PS_FireBasicTex (half precision, as the Metal shader and the game's shader are)
min16float4 PS_FireBasicTex(FireOut input) : SV_Target0 {
    min16float4 diffuseColor = FIRE_USE_COLOR ? min16float4(input.diffuse) : min16float4(1.0, 1.0, 1.0, 1.0);
    if (FIRE_USE_TEX) {
        min16float4 diffTex = samp_Texture.Sample(textureSampler, input.uv);
        if (TEX_IN_BC4) {
            diffTex.a = diffTex.r;
            diffTex.rgb = 1.0;
        }
        diffuseColor *= diffTex;
        diffuseColor = lerp(diffuseColor, diffuseColor + min16float4(fire.colorTransformAdd), diffTex.a);
    } else {
        diffuseColor += min16float4(fire.colorTransformAdd);
    }
    if (FIRE_USE_MULT_ALPHABLEND) diffuseColor = alphaBlendMultiply(diffuseColor);
    return diffuseColor;
}
