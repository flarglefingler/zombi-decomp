// After include/CommonReg.fxh (with vsConst.fxh and psConst.fxh, which it includes): the frame and draw constants, the light
// buffer and the vertex layout.
//
// FrameUniforms and DrawUniforms each gather several of the game's constant blocks (the fields
// name them: Trans_VS_Global, ps_GlobalLighting, PS_GlobalSmog3D, the post-process registers,
// VS_Object_param, PS_MatConst, PS_SHData, ...), in one buffer per frame and per draw, so they
// don't split into a vsConst and a psConst. The texture and sampler slots (samplerConst.fxh)
// are in each function's resources. Render/Constants/GpuTypes.h has the matching C++ structs: field for field the same as
// these (FrameUniforms, DrawUniforms and GpuLight), kept equal by hand; no C++ file includes this header.
#ifndef ZD_COMMON_REG_HLSLI
#define ZD_COMMON_REG_HLSLI

#include "system/system.hlsli"

static const uint kMaxOmniLightCount = 3;  // MaxOmniLightCount (include/forwardLightingCount.fxh)
static const uint kMaxSpotLightCount = 6;  // MaxSpotLightCount

struct FrameUniforms {
    float4x4 viewProj;
    float4x4 invViewProj;
    float4 cameraPos;
    float4 ambient;    // rgb: ps_GlobalLighting.f4_Ambient
    float4 viewport;   // width, height, 1/width, 1/height
    float4 exposure;   // x: MIDDLE_GRAY / adapted luminance, y: white point
    float4 debug;      // x: section cut, drop geometry above this world Z (debug)
    float4 rimColor;   // ps_GlobalLighting.f4_rimColor
    float4 lighting;   // x: world light factor (lights with flag 8), y: environment light intensity,
                       // z: the AO switch (view +0x2E68), w: its contrast (+0x2E6C)
    float4 post;       // x: saturation (f4_SaturationParams.a), yz: f4_NoiseParams.xy, w: 1 = colour remap
    float4 noiseTransform;  // noise UV scale xy, offset zw
    float4 vignette;   // f4_VignettingParams: x the blend factor between the two textures, y, z alpha scale/offset, w strength (0 = off)
    float4 bloom;      // x: 1 = ENABLE_BLOOM, y: 1 = ENABLE_LENSFLARE, z: 1 = ENABLE_BLOOM_DEPTH_FOG
    float4 chromatic;  // chromaticAberrationParams: x green scale, y blue scale about the centre;
                       // z: 1 = in its own last pass; w: 1 = on
    float4 cameraForward;  // xyz: for view depth
    float4 fogCoef;    // bloomDepthFogParams.curveCoefDir
    float4 fogOffset;  // bloomDepthFogParams.curveOffset
    float4 fogParams;  // bloomDepthFogParams.params: saturation, bloom merge scale, density, strength
    float4 zoomBlur;   // x: ENABLE_ZOOMBLUR
    float4 dof;        // x: 1 = ENABLE_DOF
    float4 fullscreen; // f4_FullscreenColorParams: rgba (a = 0: off)
    float4 aaWeights;  // xyz: normalised edge luminance weights, w: threshold
    float4 aaParams;   // x: direction step, y: z weight, z: 1 = show edges
    float4 worldFog;   // f4_FogColor: rgb (bytes / 255), w = log2(1 - density / 10000)
    float4 worldFogRange;  // x: 1 - max fog, y: 1 = fog on
    float4 remap[16];  // colour remap: 16 steps, rgb
    uint4 counts;      // x: lights, y: debug view (0 final, 1 precomputed only, 2 lights only, 3 albedo, 4 normals,
                       //   7 lens flare buffer, 8 lights per tile),
                       // z: unused
    float4 time;       // x: the global time (Trans_VS_Global.f4_Ambient.w, TIME_Get), seconds
    float4 smog;       // PS_GlobalSmog3D.f4_SmogCurve: x density, y power; z: 1 = the smog buffer was drawn
                       // this frame; w: the smog volumes' thickness scale (PS_Smog3D.f4_Params.y, see smog.hlsl)
    float4 smogNearPlane;  // VS_Smog3D.f4_NearPlane: the camera's forward axis and -dot(it, a point just past the near plane)
    float4 fillColor;  // rgb: the background colour (settings +0x9C, FillHole 0x4BCA80), real units
    float4 refraction; // x: 1 = ENABLE_REFRACTION (the perturbation texture was drawn), y: 1 = REFRACTION_MASK
    float4 zBufferParam;  // ps_ZBufferParam.f4_NearFarParam: view depth = x / (depth - y) (ReadGBuffer.hlsli linearZ)
    float4 mask;       // the PostProcessMask's readers: x COLOREMAP_USE_MASK (the remap and the desaturation read r),
                       // y BOXBLUR_USE_MASK (g), z FULLSCREENCOLOR_USE_MASK (b); w: 1 = the fullscreen colour is left out
    float4 postExtra;  // x: ENABLE_VIGNETTING_BLEND (samp_VignettingPrevious is read), y: ENABLE_REMANENCE (samp_Remanence)
};

struct DrawUniforms {
    float4x4 model;
    float4x4 modelViewProj;  // VS_Object_param.m_matWorldViewProj: the model and the view's projection x view,
                             // combined on the CPU (Render/Scene/Scene.cpp worldViewProj), for the position
    float4 lmScale;    // PS_LMScale; w = 1 when the draw has a lightmap
    float4 lmOffset;   // PS_LMOffset
    float4 sh[4];      // PS_SHData c0..c3 (packed units)
    float4 params;     // x: 1 = USE_SH, y: alpha threshold, z: 1 = USE_UV1_PARAMS, w: 1 - the viewport's MaxZ
                       // the draw takes (draw mask 0x100: the first-person arms), 0 for the full range
    float4 diffuseMultiplier;  // f4_Diffuse1Multiplier
    float4 rimParams;  // f4_RimParams: power, mul, normal tweening, spec cube intensity
    uint4 features;    // x: RGBAO mode (1 AO, 2 self-illumination, 3 both), y: RGBAO on the second UV set, z: USE_RIM,
                       // w: normal map (0 none, 1 RGB, 2 BC5)
    uint4 features2;   // x: 1 USE_RLI1 (the mesh has vertex colour 0), 2 USE_INSTANCECOLOR, 4 USE_INSTANCECOLOR2;
                       // y: decal textures (1 USE_DIFFUSE, 2 USE_SPECULAR), z: UNBIAS_ALBEDO, w: DXT1_DIFFUSE
    float4 instanceColor;  // VS_Object_param.f4_ExtraColor
    float4 extraParam;     // VS_Object_param.f3_ExtraParam
    float4 uvScale;    // xy: UV modifier scale (1 = none)
    float4 materialUv[2];  // BasicOpaque mat_UV1: texture UV or planar position rows (0x5A4BC0)
    // crackDirt.fx constants
    float4 decalDiffuse;   // f4_Diffuse
    float4 decalSpecular;  // f4_Specular: yz mask hardness (smoothstep edges), w noise UV scale
    float4 decalAlpha;     // f4_Alpha: w alpha
    float4 decalFade;      // f4_FadeNearFar_Env: fade = saturate(w * w * x + y) on clip w
    // Forward BasicRabbids (rabbids/basic.hlsl FW_ps_Main)
    uint4 forward;         // x: BasicRabbids flags (+0x50, kBasic* below): 4 USE_SMOG, 8 USE_FOG,
                           //    0x80 DO_DIFFUSE_LIGHTING, 0x100 DO_SPECULAR_LIGHTING, 0x400 BOX_ENV allowed;
                           // y: 1 = fog to black (additive)
    // indices into the light buffer: forwardCounts.x omni, then forwardCounts.y spot
    uint4 forwardLights[(kMaxOmniLightCount + kMaxSpotLightCount + 3) / 4];
    uint4 forwardCounts;   // x omni, y spot, z box environment light 0 index + 1, w light 1 index + 1
};

// BasicRabbids flags (+0x50) the forward pass uses (DrawUniforms.forward.x)
static const uint kBasicSmog = 0x4;
static const uint kBasicFog = 0x8;
static const uint kBasicAlphaTest = 0x40;  // USE_ALPHATEST (forward draws; the G-buffer has its own entry)
static const uint kBasicDxt1Alpha = 0x40000000u;  // DXT1_ALPHATEST: ours, in the forward flags (the class has no such bit)
static const uint kBasicDiffuseLighting = 0x80;
static const uint kBasicSpecularLighting = 0x100;
static const uint kBasicBoxEnv = 0x400;

// One deferred light. Constants follow PS_SphericLightConsts / PS_ConicLightConsts /
// PS_BoxEnvConsts / PS_SphericEnv / PS_InfiniEnv, in world space instead of view space.
//   omni, spot: info = f4_LightInfo (xy distance, zw angular attenuation)
//   box environment (6): info.xyz = inner half-extents (t_Near, clamped), direction.xyz = outer
//     half-extents (t_Far), normalAtt.x = diffuse twist, shadowViewProj = world -> box space
//     rotation
//   spheric environment (7): info.xy = f4_LightInfo.xy (attenuation on the squared distance),
//     normalAtt.x = diffuse twist
//   infinite environment (8): no attenuation
//   environment lights: misc.z = this frame's environment map slot + 1 (0: not drawn this frame)
// The forward draws index the same buffer (include/forwardLighting.hlsli) for their STRUCT_OMNI /
// STRUCT_SPOT (vsConst.fxh).
struct GpuLight {
    float4 position;   // xyz; w: spot shadow blur (f4_LightPos.w)
    float4 color;      // rgb: colour * |intensity|; a: shadow distance fade
    float4 info;
    float4 direction;  // xyz: spot direction; w: shadow distance attenuation power
    float4 normalAtt;  // x: m_normalAttFactor, y: shadow map resolution (0: none), z: projected texture slot + 1
    uint4 misc;        // x: type (0 omni, 4 spot, 6-8 environment), y: flags, z: shadow slice / env map + 1, w: 1 = subtractive
    float4x4 shadowViewProj;
};

static const uint kLightTileSize = 16;  // zd/lighting/lightCulling.hlsl: pixels per light tile side (ours)

static const uint kLightScaleByWorldFactor = 0x8;
static const uint kLightShadowDistAtt = 0x10;
static const uint kLightNoSpecular = 0x80000;
static const uint kLightNoDiffuse = 0x1000000;
static const uint kLightDynamicOnly = 0x8000000;

// The meshes' vertices (k3d::Vertex): attribute N is the vertex descriptor's attribute N
struct VertexIn {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv0 : TEXCOORD0;
    [[vk::location(3)]] float2 uv1 : TEXCOORD1;
    [[vk::location(4)]] float4 tangent : TANGENT;  // xyz, w: binormal sign
    [[vk::location(5)]] float4 color : COLOR0;     // vertex colour 0, 0..1
};

// The frame's and the draw's constants: buffer(1) and buffer(2) of every draw
ConstantBuffer<FrameUniforms> frame : SHADER_CBUFFER(1);
ConstantBuffer<DrawUniforms> draw : SHADER_CBUFFER(2);
// The light buffer: buffer(3) of the lighting pass and of the forward draws
StructuredBuffer<GpuLight> lights : SHADER_BUFFER(3);

#endif
