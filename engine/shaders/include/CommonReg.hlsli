// After include/CommonReg.h (CommonReg.fxh): the frame and draw constants and the light buffer, the structs the
// renderer's FrameUniforms, DrawUniforms and GpuLight (Render/Metal/GpuTypes.h) fill. Field for field the same as
// the Metal header (which stays until the last Metal shader that includes it is converted; docs/engine.md, Shaders);
// read its comments. Only what the HLSL shaders read so far is declared as a resource.
#ifndef ZD_COMMON_REG_HLSLI
#define ZD_COMMON_REG_HLSLI

#include "system/system.hlsli"

static const uint kMaxOmniLightCount = 3;  // forwardLightingCount.h
static const uint kMaxSpotLightCount = 6;

struct FrameUniforms {
    float4x4 viewProj;
    float4x4 invViewProj;
    float4 cameraPos;
    float4 ambient;
    float4 viewport;   // width, height, 1/width, 1/height
    float4 exposure;
    float4 debug;      // x: section cut
    float4 rimColor;
    float4 lighting;   // x: world light factor, y: environment light intensity, z: the AO switch, w: its contrast
    float4 post;
    float4 noiseTransform;
    float4 vignette;
    float4 bloom;
    float4 chromatic;
    float4 cameraForward;
    float4 fogCoef;
    float4 fogOffset;
    float4 fogParams;
    float4 zoomBlur;
    float4 dof;
    float4 fullscreen;
    float4 aaWeights;
    float4 aaParams;
    float4 worldFog;
    float4 worldFogRange;
    float4 remap[16];
    uint4 counts;      // x: lights, y: debug view
    float4 time;
    float4 smog;
    float4 smogNearPlane;
    float4 fillColor;
    float4 refraction;
    float4 zBufferParam;
    float4 mask;
    float4 postExtra;
};

struct DrawUniforms {
    float4x4 model;
    float4x4 modelViewProj;
    float4 lmScale;
    float4 lmOffset;
    float4 sh[4];
    float4 params;
    float4 diffuseMultiplier;
    float4 rimParams;
    uint4 features;
    uint4 features2;
    float4 instanceColor;
    float4 extraParam;
    float4 uvScale;
    float4 materialUv[2];
    float4 decalDiffuse;
    float4 decalSpecular;
    float4 decalAlpha;
    float4 decalFade;
    uint4 forward;
    uint4 forwardLights[(kMaxOmniLightCount + kMaxSpotLightCount + 3) / 4];
    uint4 forwardCounts;
};

// One deferred light (GpuLight)
struct GpuLight {
    float4 position;
    float4 color;
    float4 info;
    float4 direction;
    float4 normalAtt;
    uint4 misc;
    float4x4 shadowViewProj;
};

static const uint kLightTileSize = 16;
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
