// Shared declarations for every shader: frame and draw constants, lights, the vertex
// layout, the full-screen triangle's output, and small helpers.
//
// Hand-written Metal after the game's HLSL (Shaders/ in the game folder), not translated. The
// folders follow the game's: include/ (shared headers), core/, rabbids/, material/, lighting/
// and postprocess/, each file named after the .fx it follows. They're compiled into one
// library at build time (CMakeLists.txt).
//
// Units: the game stores lighting in RGB10A2 buffers divided by MAX_RGB10A2_RANGE (4); these
// shaders keep real (unpacked) values in half-float targets instead.
#pragma once

#include <metal_stdlib>
using namespace metal;

constant float kMaxRgb10a2Range = 4.0;  // postprocess/hdr.fxh MAX_RGB10A2_RANGE
constant float kBackgroundDepth = 10000.0;  // GBufferZRead where nothing opaque was drawn (FillHole on PC)
constant float3 kLumVector = float3(0.299, 0.587, 0.114);  // system/system.fxh LUM_VECTOR
constant float kSpecPowerScale = 100.0;  // UV1ParamsMap.g * 100 (basic.fx forward path)
constant float kBiasAlbedoFactor = 2.0;  // include/ReadGBuffer.fxh: the G-buffer holds albedo / 2

struct FrameUniforms {
    float4x4 viewProj;
    float4x4 invViewProj;
    float4 cameraPos;
    float4 ambient;    // rgb: ps_GlobalLighting.f4_Ambient
    float4 viewport;   // width, height, 1/width, 1/height
    float4 exposure;   // x: MIDDLE_GRAY / adapted luminance, y: white point
    float4 debug;      // x: section cut, drop geometry above this world Z (debug)
    float4 rimColor;   // ps_GlobalLighting.f4_rimColor
    float4 lighting;   // x: world light factor (lights with flag 8), y: environment light intensity
    float4 post;       // x: saturation (f4_SaturationParams.a), yz: f4_NoiseParams.xy, w: 1 = colour remap
    float4 noiseTransform;  // noise UV scale xy, offset zw
    float4 vignette;   // f4_VignettingParams: y, z alpha scale/offset, w strength (0 = off)
    float4 bloom;      // x: 1 = ENABLE_BLOOM, y: 1 = ENABLE_LENSFLARE, z: 1 = ENABLE_BLOOM_DEPTH_FOG
    float4 chromatic;  // chromaticAberrationParams: x green scale, y blue scale about the centre;
                       // z: 1 = in its own last pass; w: 1 = on
    float4 cameraForward;  // xyz: for view depth
    float4 fogCoef;    // bloomDepthFogParams.curveCoefDir
    float4 fogOffset;  // bloomDepthFogParams.curveOffset
    float4 fogParams;  // bloomDepthFogParams.params: saturation, bloom merge scale, density, strength
    float4 dof;        // x: 1 = ENABLE_DOF
    float4 fullscreen; // f4_FullscreenColorParams: rgba (a = 0: off)
    float4 aaWeights;  // xyz: normalised edge luminance weights, w: threshold
    float4 aaParams;   // x: direction step, y: z weight, z: 1 = show edges
    float4 worldFog;   // f4_FogColor: rgb (bytes / 255), w = log2(1 - density / 10000)
    float4 worldFogRange;  // x: 1 - max fog, y: 1 = fog on
    float4 remap[16];  // colour remap: 16 steps, rgb
    uint4 counts;      // x: lights, y: debug view (0 final, 1 precomputed only, 2 lights only, 3 albedo, 4 normals,
                       //   7 lens flare buffer, 8 lights per tile),
                       // z: the viewer torch's light index + 1 (0 = off)
    float4 time;       // x: the global time (Trans_VS_Global.f4_Ambient.w, TIME_Get), seconds
    float4 smog;       // PS_GlobalSmog3D.f4_SmogCurve: x density, y power; z: 1 = the smog buffer was drawn
                       // this frame; w: the smog volumes' thickness scale (PS_Smog3D.f4_Params.y, see smog.metal)
    float4 smogNearPlane;  // VS_Smog3D.f4_NearPlane: the camera's forward axis and -dot(it, a point just past the near plane)
    float4 fillColor;  // rgb: the background colour (settings +0x9C, FillHole 0x4BCA80), real units
    float4 refraction; // x: 1 = ENABLE_REFRACTION (the perturbation texture was drawn), y: 1 = REFRACTION_MASK
};

struct DrawUniforms {
    float4x4 model;
    float4 lmScale;    // PS_LMScale; w = 1 when the draw has a lightmap
    float4 lmOffset;   // PS_LMOffset
    float4 sh[4];      // PS_SHData c0..c3 (packed units)
    float4 params;     // x: 1 = USE_SH, y: alpha threshold, z: 1 = USE_UV1_PARAMS, w: unused
    float4 diffuseMultiplier;  // f4_Diffuse1Multiplier
    float4 rimParams;  // f4_RimParams: power, mul, normal tweening, spec cube intensity
    uint4 features;    // x: RGBAO mode (1 AO, 2 self-illumination, 3 both), y: RGBAO on the second UV set, z: USE_RIM,
                       // w: normal map (0 none, 1 RGB, 2 BC5)
    uint4 features2;   // x: 1 USE_RLI1 (the mesh has vertex colour 0), 2 USE_INSTANCECOLOR, 4 USE_INSTANCECOLOR2;
                       // y: decal textures (1 USE_DIFFUSE, 2 USE_SPECULAR), z: UNBIAS_ALBEDO, w: DXT1_DIFFUSE
    float4 instanceColor;  // VS_Object_param.f4_ExtraColor
    float4 extraParam;     // VS_Object_param.f3_ExtraParam
    float4 uvScale;    // xy: UV modifier scale (1 = none)
    // crackDirt.fx constants
    float4 decalDiffuse;   // f4_Diffuse
    float4 decalSpecular;  // f4_Specular: yz mask hardness (smoothstep edges), w noise UV scale
    float4 decalAlpha;     // f4_Alpha: w alpha
    float4 decalFade;      // f4_FadeNearFar_Env: fade = saturate(w * w * x + y) on clip w
    // Forward BasicRabbids (fs_forward)
    uint4 forward;         // x: BasicRabbids flags (+0x50): 4 USE_SMOG, 8 USE_FOG, 0x80 DO_DIFFUSE_LIGHTING,
                           //    0x100 DO_SPECULAR_LIGHTING, 0x400 BOX_ENV allowed; y: 1 = fog to black (additive)
    uint4 forwardLights[3];  // indices into the light buffer: forwardCounts.x omni, then forwardCounts.y spot
    uint4 forwardCounts;   // x omni, y spot, z box environment light 0 index + 1, w light 1 index + 1
};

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
struct GpuLight {
    float4 position;   // xyz; w: spot shadow blur (f4_LightPos.w)
    float4 color;      // rgb: colour * |intensity|; a: shadow distance fade
    float4 info;
    float4 direction;  // xyz: spot direction; w: shadow distance attenuation power
    float4 normalAtt;  // x: m_normalAttFactor, y: shadow map resolution (0: none), z: projected texture slot + 1
    uint4 misc;        // x: type (0 omni, 4 spot, 6-8 environment), y: flags, z: shadow slice / env map + 1, w: 1 = subtractive
    float4x4 shadowViewProj;
};

constant uint kMaxEnvMaps = 10;  // environment lights drawn per frame (the list 0x4B1980 builds)
constant uint kMaxSpotMasks = 8;  // projected textures of shadowed spots (USE_SHADOW_MASK)
constant uint kLightTileSize = 16;  // lighting/lightCulling.metal: pixels per light tile side

constant uint kLightScaleByWorldFactor = 0x8;
constant uint kLightShadowDistAtt = 0x10;
constant uint kLightNoSpecular = 0x80000;
constant uint kLightNoDiffuse = 0x1000000;
constant uint kLightDynamicOnly = 0x8000000;

// BasicRabbids flags (+0x50) the forward pass uses (DrawUniforms.forward.x)
constant uint kBasicSmog = 0x4;
constant uint kBasicFog = 0x8;
constant uint kBasicDiffuseLighting = 0x80;
constant uint kBasicSpecularLighting = 0x100;
constant uint kBasicBoxEnv = 0x400;

struct VertexIn {
    float3 position [[attribute(0)]];
    float3 normal   [[attribute(1)]];
    float2 uv0      [[attribute(2)]];
    float2 uv1      [[attribute(3)]];
    float4 tangent  [[attribute(4)]];  // xyz, w: binormal sign
    float4 color    [[attribute(5)]];  // vertex colour 0, 0..1
};

// Full-screen triangle.
struct QuadOut {
    float4 position [[position]];
    float2 uv;
};

// The fog's transmission at a view depth in metres (smog.fxh ComputeInvFogAmount):
// saturate(max(exp2(z * log2(1 - k/10000)), 1 - max fog)).
static inline float fogTransmission(constant FrameUniforms& frame, float viewZ) {
    return saturate(max(exp2(viewZ * frame.worldFog.w), frame.worldFogRange.x));
}
