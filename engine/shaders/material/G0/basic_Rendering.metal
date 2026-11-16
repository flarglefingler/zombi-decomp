// After material/G0/basic_Rendering.fx's Fire shaders: what FIRe, the HUD's Flash player, draws
// with (tech_FireBasicTex, tech_FireBasicTexUVGen; docs/formats/fire.md 2.4). The render device
// picks the technique and the defines per draw (0x4C1780, 0x4C0800); the defines are the function
// constants below, of the same names, which the renderer sets per pipeline (Render/Metal/fire.mm).
// The file's other techniques (tech_BasicTex, tech_LightMap, tech_CopyLightMap) aren't FIRe's and
// aren't here.

#include "system/system.h"

constant bool FIRE_USE_TEX [[function_constant(0)]];
constant bool FIRE_USE_COLOR [[function_constant(1)]];
constant bool FIRE_VS_UV_INPUT [[function_constant(2)]];
constant bool FIRE_VS_COLOR_INPUT [[function_constant(3)]];
constant bool FIRE_USE_MULT_ALPHABLEND [[function_constant(4)]];
constant bool TEX_IN_BC4 [[function_constant(5)]];

// VS_ObjConst.mat_WVP, VS_FireUVConst.mat_FireUV, VS_FireConst.colorTransformMul and
// PS_ElemConst.colorTransformAdd, one block per draw
struct FireConst {
    float4x4 mat_WVP;
    float4x4 mat_FireUV;
    float4 colorTransformMul;
    float4 colorTransformAdd;
};

struct FireVertex {
    float2 position [[attribute(0)]];
    float2 uv [[attribute(1), function_constant(FIRE_VS_UV_INPUT)]];
    float4 diffuse [[attribute(2), function_constant(FIRE_VS_COLOR_INPUT)]];
};

// VS_FIRE_OUTPUT
struct FireOut {
    float4 position [[position]];
    float2 uv;       // TEXCOORD0 (FIRE_USE_TEX)
    float4 diffuse;  // TEXCOORD1 (FIRE_USE_COLOR)
};

// VS_FireBasicTex: positions with their own UVs (the glyph quads)
vertex FireOut VS_FireBasicTex(FireVertex in [[stage_in]], constant FireConst& c [[buffer(1)]]) {
    const float4 diffuse = FIRE_VS_COLOR_INPUT ? in.diffuse : float4(1.0);
    const float2 uv = FIRE_VS_UV_INPUT ? in.uv : float2(0.0);
    FireOut out;
    out.position = c.mat_WVP * float4(in.position, 0.0, 1.0);
    out.diffuse = FIRE_USE_COLOR ? diffuse * c.colorTransformMul : float4(1.0);
    out.uv = FIRE_USE_TEX ? float2(uv.x, 1.0 - uv.y) : float2(0.0);  // the textures are stored bottom-up
    return out;
}

// VS_FireBasicTexUVGen: the UVs from the positions through mat_FireUV (the bitmap fills)
vertex FireOut VS_FireBasicTexUVGen(FireVertex in [[stage_in]], constant FireConst& c [[buffer(1)]]) {
    const float4 diffuse = FIRE_VS_COLOR_INPUT ? in.diffuse : float4(1.0);
    FireOut out;
    out.position = c.mat_WVP * float4(in.position, 0.0, 1.0);
    out.diffuse = FIRE_USE_COLOR ? diffuse * c.colorTransformMul : float4(1.0);
    float2 uv = (c.mat_FireUV * float4(in.position, 0.0, 1.0)).xy;
    out.uv = FIRE_USE_TEX ? float2(uv.x, 1.0 - uv.y) : float2(0.0);
    return out;
}

// alphaBlendMultiply: a multiply blend's source, white where it's transparent
static half4 alphaBlendMultiply(half4 color) { return color * color.a + half4(1.0h - color.a); }

// PS_FireBasicTex
fragment half4 PS_FireBasicTex(FireOut in [[stage_in]], constant FireConst& c [[buffer(1)]],
                               texture2d<half> samp_Texture [[texture(0)]], sampler s [[sampler(0)]]) {
    half4 diffuseColor = FIRE_USE_COLOR ? half4(in.diffuse) : half4(1.0h);
    if (FIRE_USE_TEX) {
        half4 diffTex = samp_Texture.sample(s, in.uv);
        if (TEX_IN_BC4) {
            diffTex.a = diffTex.r;
            diffTex.rgb = 1.0h;
        }
        diffuseColor *= diffTex;
        diffuseColor = mix(diffuseColor, diffuseColor + half4(c.colorTransformAdd), diffTex.a);
    } else {
        diffuseColor += half4(c.colorTransformAdd);
    }
    if (FIRE_USE_MULT_ALPHABLEND) diffuseColor = alphaBlendMultiply(diffuseColor);
    return diffuseColor;
}
