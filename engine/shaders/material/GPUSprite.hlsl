// material/GPUSprite.fx, tech_Forward (PC cache file 21, technique 0): the GPU sprite packs'
// sprites (K3D/GpuSprite/sprite_pack.h), the rain's surface splashes. The vertex stage moves each
// sprite from its birth (FW_vs_Main), the pixel stage colours it (FW_ps_Main). The defines are
// feature bits (GpuSpriteUniforms.features.x), set by the renderer as the draw setup 0x4FB890 sets
// them (Render/Metal/gpu_sprites.mm).
//
// The PC cache compiled the extrusion variants only with USE_ALPHABLEND, USE_EXTRUSION_BIT0 and
// optionally USE_SUB_SPRITE or USE_DEPTH_TRANSPARENCY (the four shipped GPUSprite layers), plus a
// no-extrusion mesh variant; the extrusion path here also has the .fx's PLANAR_Z and PLANAR axes,
// USE_TEX_ANIM, TEX_ANIM_IS_CLAMP and USE_ROTATION(_MOD), which no shipped layer selects. Not here:
// the no-extrusion (mesh) path, which no GPUSprite draw reaches (no mesh has a GPUSprite layer
// drawn), and DO_DIFFUSE_LIGHTING, which no shipped layer sets (docs/formats/gpu_sprite.md).
//
// Units: as rabbids/SfxMat.hlsl, the scene target holds real units, so PackColor is dropped and the
// output clamped to what the packed target holds.

#include "include/CommonReg.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "rabbids/smog.hlsli"
#include "postprocess/hdr.hlsli"
#include "zd/core/select.hlsli"

static const uint kGsDepthTransparency = 1u << 0;  // USE_DEPTH_TRANSPARENCY
static const uint kGsTexAnim = 1u << 1;            // USE_TEX_ANIM
static const uint kGsTexAnimClamp = 1u << 2;       // TEX_ANIM_IS_CLAMP
static const uint kGsSubSprite = 1u << 3;          // USE_SUB_SPRITE
static const uint kGsRotation = 1u << 4;           // USE_ROTATION
static const uint kGsRotationMod = 1u << 5;        // USE_ROTATION_MOD
static const uint kGsFog = 1u << 6;                // USE_FOG (the material allows it and the view has fog)
static const uint kGsFogToBlack = 1u << 7;         // the additive blend states 0x27 / 0x28: fog mode 1, black (0x5AFA10)
static const uint kGsSmog = 1u << 8;               // USE_SMOG (the layer's flag 1; the smog pass keeps it in the mask)

// The extrusion mode from USE_EXTRUSION_BIT0 / BIT1 (features.y)
static const uint kExtrusionConstAxis = 1;  // BIT0
static const uint kExtrusionPlanarZ = 2;    // BIT1
static const uint kExtrusionPlanar = 3;     // BIT0 | BIT1

// A sprite as the pack stores it (0x54 bytes, vertex format 0x20489's stream 0), read from a byte buffer at these offsets
// (the Metal source's packed struct):
//   +0x00 packed_float3 position      POSITION
//   +0x0C uint color                  COLOR0_C: D3DCOLOR, 0xAARRGGBB
//   +0x10 packed_float4 speedLife     TEXCOORD0 f4_SpeedTimeLenght: speed, 1 / life
//   +0x20 packed_float4 scaleRotAnim  TEXCOORD1 f4_ScaleRotAnim
//   +0x30 short2 symmetry             TEXCOORD2 f4_SymSubSpr.xy (SHORT4)
//   +0x34 ushort2 subSprite           TEXCOORD2 f4_SymSubSpr.zw
//   +0x38 packed_float4 dir1Time      TEXCOORD3 f4_Direction1Time: direction 1, birth
//   +0x48 packed_float3 dir2          TEXCOORD6 f4_Direction2
static const uint kSpriteRecordSize = 0x54;
ByteAddressBuffer sprites : SHADER_BUFFER(0);

struct GpuSpriteUniforms {
    float4x4 viewProj;  // VS_Object_param.m_matWorldViewProj (the pack's world is the identity)
    // VS_MatConst (c17)
    float4 fades;              // f4_Fades: x 1 / near fade, y the material clock, z the anim speed
    float4 extrusionDir1Anim;  // f4_ExtrusionDir1Anim: xyz axis 1, w 1 / (anim columns x rows)
    float4 extrusionDir2;      // f4_ExtrusionDir2
    float4 accelPosRot;        // f4_AccelPosRot: xyz acceleration, w rotation speed
    float4 subSprScale;        // f4_SubSprScale: xy the sub-sprite constants, zw the sprite scale
    float4 extCoefOp;          // f4_ExtCoefOp: xy mul, zw add
    float4 globalColor;        // f4_GlobalColor (unused by the shader)
    float4 cosSeries;          // f4_CosSeries
    float4 sinSeries;          // f4_SinSeries
    float4 animConst;          // f4_AnimConst
    float4 scaleSpeed;         // f4_ScaleSpeed
    float4 fadeInOut;          // f4_FadeInOut: xy mul, zw add
    // PS_MatConst (c5)
    float4 params[2];          // f4_Params: [1].z self-illumination, [1].w depth transparency factor
    float4 color;              // f4_Color
    float4 extraParam;         // VS_Object_param.f3_ExtraParam: x the pack's time
    uint4 features;            // x: kGs* bits, y: the extrusion mode
};

ConstantBuffer<GpuSpriteUniforms> u : SHADER_CBUFFER(2);

struct GpuSpriteOut {
    float4 position : SV_Position;  // ISOLATE (every vertex stage's position is invariant: zd_spirv_to_msl)
    float4 texCoords : TEXCOORD0;   // f4_TexCoords: xy, zw the second anim frame
    float4 color : TEXCOORD1;       // f4_Color
    float4 screenPos : TEXCOORD2;   // f4_ScreenPos (computeScreenSpaceCoord)
    float animBlend : TEXCOORD3;    // f4_vtxLightingBlend.w
};

// The extrusion corners, Internal/globalGeomSpriteExtrusion's SHORT2 (0x481F00), and the quads'
// indices 0 1 2, 0 2 3
static const float2 kCorners[4] = {float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, 1)};
static const uint kQuad[6] = {0, 1, 2, 0, 2, 3};

float4 d3dColor(uint c) {
    return float4(float((c >> 16) & 0xFF), float((c >> 8) & 0xFF), float(c & 0xFF), float(c >> 24)) / 255.0;
}

// VS_ComputeTexCoords for the extrusion path
float4 texCoordsOf(float2 coef, float4 symSub, float anim, float time, out float blend) {
    const uint f = u.features.x;
    float4 tc;
    tc.xy = coef * float2(0.5, 0.5) * symSub.xy + float2(0.5, 0.5);
    tc.zw = 0.0;
    if (f & kGsTexAnim) {
        float animPos = time * u.fades.z + anim;
        float2 animPos2 = float2(animPos, animPos + u.extrusionDir1Anim.w);
        if (f & kGsTexAnimClamp) animPos2 = min(animPos2, 1.0001 - u.extrusionDir1Anim.w);
        const float2 m = frac(animPos2) * u.animConst.y;
        const float2 t = frac(m);
        const float2 m2 = t * u.animConst.x;
        const float2 t2 = frac(m2);
        float2 uv1 = float2(m2.x - t2.x, m.x - t.x);
        float2 uv2 = float2(m2.y - t2.y, m.y - t.y);
        if (f & kGsSubSprite) {
            uv1 = uv1 * u.subSprScale.xy + symSub.zw;
            uv2 = uv2 * u.subSprScale.xy + symSub.zw;
        }
        tc.zw = (uv2 + tc.xy) * u.animConst.zw;
        tc.xy = (uv1 + tc.xy) * u.animConst.zw;
        blend = t2.x;
        tc.yw = 1.0 - tc.yw;  // "Sucking LyN v coordinate inversion"
    } else {
        if (f & kGsSubSprite) tc.xy = (tc.xy + symSub.zw) * u.subSprScale.xy;
        blend = 0.0;
    }
    return tc;
}

GpuSpriteOut FW_vs_Main(uint vid : SV_VertexID) {
    const uint record = (vid / 6) * kSpriteRecordSize;
    const float2 corner = kCorners[kQuad[vid % 6]];  // f2_ExtrusionCoef
    const uint f = u.features.x;
    const float3 position = asfloat(sprites.Load3(record));
    const uint packedColor = sprites.Load(record + 0x0C);
    const float4 speedLife = asfloat(sprites.Load4(record + 0x10));
    const float4 scaleRotAnim = asfloat(sprites.Load4(record + 0x20));
    const uint symmetry = sprites.Load(record + 0x30);
    const uint subSprite = sprites.Load(record + 0x34);
    const float4 dir1Time = asfloat(sprites.Load4(record + 0x38));
    // short2 and ushort2 to float
    const float4 symSub = float4(float(int(symmetry << 16) >> 16), float(int(symmetry) >> 16), float(subSprite & 0xFFFF),
                                 float(subSprite >> 16));

    // GET_INSTANCE_EXTRAPARAM: the pack's time, against the sprite's birth
    float time = u.extraParam.x;
    time -= dir1Time.w;
    const float normTime = saturate(time * speedLife.w);

    GpuSpriteOut result;
    result.color = d3dColor(packedColor);
    const float2 fade = saturate(normTime * u.fadeInOut.xy + u.fadeInOut.zw);
    result.color.w *= fade.x * fade.y;

    // The sums of products below feed the position, whose last bit decides the depth test between a layer's draws, so they are
    // written with `mad` where the Metal source's one-statement expressions were compiled to a fused multiply-add (which
    // product is fused too: shader-rewrite.md, 2.3 item 1; glslang and SPIRV-Cross split them over several statements, which
    // Metal does not fuse).
    float3 worldPos = position;
    const float3 speed = mad(u.accelPosRot.xyz, time, speedLife.xyz);
    worldPos = mad(speed, time, worldPos);

    float2 coef = corner * u.extCoefOp.xy + u.extCoefOp.zw;
    float2 scale = scaleRotAnim.xy * u.subSprScale.zw;
    scale = max(mad(u.scaleSpeed.xy, time, scale), 0.0);
    coef *= scale;

    if (f & kGsRotation) {
        float angle = (f & kGsRotationMod) ? scaleRotAnim.z * u.accelPosRot.w * time
                                           : mad(u.accelPosRot.w, time, scaleRotAnim.z);
        angle = frac(angle) - 0.5;
        float4 cosWeight;
        cosWeight.x = 1.0;
        cosWeight.y = angle * angle;
        cosWeight.z = cosWeight.y * cosWeight.y;
        cosWeight.w = cosWeight.z * cosWeight.y;
        const float4 sinWeight = cosWeight * angle;
        const float c = dot(cosWeight, u.cosSeries);
        const float sn = dot(sinWeight, u.sinSeries);
        const float2 tmp = coef;
        coef = mad(tmp.xx, float2(c, -sn), tmp.yy * float2(sn, c));
    }

    // A sprite whose alpha is zero is drawn with no size
    if (result.color.a == 0.0) coef = 0.0;

    float3 axis1, axis2;
    if (u.features.y == kExtrusionPlanarZ) {
        axis1 = dir1Time.xyz;
        axis2 = float3(dir1Time.y, -dir1Time.x, 0.0);
    } else if (u.features.y == kExtrusionPlanar) {
        axis1 = dir1Time.xyz;
        axis2 = asfloat(sprites.Load3(record + 0x48));
    } else {  // EXTRUSION_CONST_AXIS
        axis1 = u.extrusionDir1Anim.xyz;
        axis2 = u.extrusionDir2.xyz;
    }
    worldPos += mad(coef.xxx, axis1, coef.y * axis2);

    result.position = mul(u.viewProj, float4(worldPos, 1.0));
    // computeScreenSpaceCoord: f4_ProjToTex without D3D9's half-texel offset
    result.screenPos = float4(result.position.x * 0.5 + result.position.w * 0.5,
                              result.position.y * -0.5 + result.position.w * 0.5, result.position.z, result.position.w);
    result.texCoords = texCoordsOf(corner, symSub, scaleRotAnim.w, normTime, result.animBlend);
    result.color.a *= saturate(result.position.w * u.fades.x);
    return result;
}

Texture2D<float4> diffuse : SHADER_TEXTURE(0);
Texture2D<float> sceneDepth : SHADER_TEXTURE(7);
Texture2D<float4> smogBufferTex : SHADER_TEXTURE(12);  // samp_SmogBuffer
SamplerState samp : SHADER_SAMPLER(0);

float4 FW_ps_Main(GpuSpriteOut input) : SV_Target0 {
    const uint f = u.features.x;
    const float4 vertexColor = input.color * 2.0;
    float4 diffuseMap = diffuse.Sample(samp, input.texCoords.xy);
    if (f & kGsTexAnim) diffuseMap = lerp(diffuseMap, diffuse.Sample(samp, input.texCoords.zw), input.animBlend);
    float4 color = vertexColor * diffuseMap * u.color;
    const float z = input.screenPos.w;
    // Without DO_DIFFUSE_LIGHTING: times the self-illumination
    color.rgb *= u.params[1].z;
    // ComputeForwardFogAndSmog: USE_FOG, then USE_SMOG (the smog colour is the fog colour register)
    const float3 fogColor = scalarSelect((f & kGsFogToBlack) != 0, float3(0.0, 0.0, 0.0), frame.worldFog.rgb);
    if ((f & kGsFog) && frame.worldFogRange.y > 0.0) {
        color.rgb = lerp(fogColor, color.rgb, fogTransmission(z));
    }
    if (f & kGsSmog) {
        color.rgb = applySmog(color.rgb, fogColor, z, uint2(input.position.xy), smogBufferTex);
    }
    if (f & kGsDepthTransparency) {
        // GBufferZRead: the opaque scene's view depth (10000 where there's no geometry), against the
        // un-divided clip z
        const uint2 px = uint2(input.position.xy);
        const float d = sceneDepth.Load(int3(px, 0));
        const float opaque = d < 1.0 ? linearZ(d) : kBackgroundDepth;
        color.a *= saturate((opaque - input.screenPos.z) * u.params[1].w);
    }
    // PackColor: what the RGB10A2 target can hold
    return float4(clamp(color.rgb, 0.0, kMaxRgb10a2Range), saturate(color.a));
}
