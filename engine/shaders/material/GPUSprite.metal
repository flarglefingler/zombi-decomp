// material/GPUSprite.fx, tech_Forward (PC cache file 21, technique 0): the GPU sprite packs'
// sprites (k3d/gpu_sprite/sprite_pack.h), the rain's surface splashes. The vertex stage moves each
// sprite from its birth (FW_vs_Main), the pixel stage colours it (FW_ps_Main). The defines are
// feature bits (GpuSpriteUniforms.features.x), set by the renderer as the draw setup 0x4FB890 sets
// them (render/metal/gpu_sprites.mm).
//
// The PC cache compiled the extrusion variants only with USE_ALPHABLEND, USE_EXTRUSION_BIT0 and
// optionally USE_SUB_SPRITE or USE_DEPTH_TRANSPARENCY (the four shipped GPUSprite layers), plus a
// no-extrusion mesh variant; the extrusion path here also has the .fx's PLANAR_Z and PLANAR axes,
// USE_TEX_ANIM, TEX_ANIM_IS_CLAMP and USE_ROTATION(_MOD), which no shipped layer selects. Not here:
// the no-extrusion (mesh) path, which no GPUSprite draw reaches (no mesh has a GPUSprite layer
// drawn), and DO_DIFFUSE_LIGHTING, which no shipped layer sets (docs/formats/gpu_sprite.md).
//
// Units: as SfxMat.metal, the scene target holds real units, so PackColor is dropped and the
// output clamped to what the packed target holds.

#include "include/CommonReg.h"
#include "include/ReadGBuffer.h"
#include "rabbids/smog.h"
#include "postprocess/hdr.h"

constant uint kGsDepthTransparency = 1u << 0;  // USE_DEPTH_TRANSPARENCY
constant uint kGsTexAnim = 1u << 1;            // USE_TEX_ANIM
constant uint kGsTexAnimClamp = 1u << 2;       // TEX_ANIM_IS_CLAMP
constant uint kGsSubSprite = 1u << 3;          // USE_SUB_SPRITE
constant uint kGsRotation = 1u << 4;           // USE_ROTATION
constant uint kGsRotationMod = 1u << 5;        // USE_ROTATION_MOD
constant uint kGsFog = 1u << 6;                // USE_FOG (the material allows it and the view has fog)
constant uint kGsFogToBlack = 1u << 7;         // the additive blend states 0x27 / 0x28: fog mode 1, black (0x5AFA10)
constant uint kGsSmog = 1u << 8;               // USE_SMOG (the layer's flag 1; the smog pass keeps it in the mask)

// The extrusion mode from USE_EXTRUSION_BIT0 / BIT1 (features.y)
constant uint kExtrusionConstAxis = 1;  // BIT0
constant uint kExtrusionPlanarZ = 2;    // BIT1
constant uint kExtrusionPlanar = 3;     // BIT0 | BIT1

// A sprite as the pack stores it (0x54 bytes, vertex format 0x20489's stream 0)
struct SpriteRecord {
    packed_float3 position;      // POSITION
    uint color;                  // COLOR0_C: D3DCOLOR, 0xAARRGGBB
    packed_float4 speedLife;     // TEXCOORD0 f4_SpeedTimeLenght: speed, 1 / life
    packed_float4 scaleRotAnim;  // TEXCOORD1 f4_ScaleRotAnim
    short2 symmetry;             // TEXCOORD2 f4_SymSubSpr.xy (SHORT4)
    ushort2 subSprite;           // TEXCOORD2 f4_SymSubSpr.zw
    packed_float4 dir1Time;      // TEXCOORD3 f4_Direction1Time: direction 1, birth
    packed_float3 dir2;          // TEXCOORD6 f4_Direction2
};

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

struct GpuSpriteOut {
    float4 position [[position, invariant]];
    float4 texCoords;     // f4_TexCoords: xy, zw the second anim frame
    float4 color;         // f4_Color
    float4 screenPos;     // f4_ScreenPos (computeScreenSpaceCoord)
    float animBlend;      // f4_vtxLightingBlend.w
};

// The extrusion corners, Internal/globalGeomSpriteExtrusion's SHORT2 (0x481F00), and the quads'
// indices 0 1 2, 0 2 3
constant float2 kCorners[4] = {float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, 1)};
constant uint kQuad[6] = {0, 1, 2, 0, 2, 3};

static inline float4 d3dColor(uint c) {
    return float4(float((c >> 16) & 0xFF), float((c >> 8) & 0xFF), float(c & 0xFF), float(c >> 24)) / 255.0;
}

// VS_ComputeTexCoords for the extrusion path
static inline float4 texCoordsOf(constant GpuSpriteUniforms& u, float2 coef, float4 symSub, float anim,
                                 float time, thread float& blend) {
    const uint f = u.features.x;
    float4 tc;
    tc.xy = coef * float2(0.5, 0.5) * symSub.xy + float2(0.5, 0.5);
    tc.zw = 0.0;
    if (f & kGsTexAnim) {
        float animPos = time * u.fades.z + anim;
        float2 animPos2 = float2(animPos, animPos + u.extrusionDir1Anim.w);
        if (f & kGsTexAnimClamp) animPos2 = min(animPos2, 1.0001 - u.extrusionDir1Anim.w);
        const float2 m = fract(animPos2) * u.animConst.y;
        const float2 t = fract(m);
        const float2 m2 = t * u.animConst.x;
        const float2 t2 = fract(m2);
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

vertex GpuSpriteOut FW_vs_Main(const device SpriteRecord* sprites [[buffer(0)]],
                               constant FrameUniforms& frame [[buffer(1)]],
                               constant GpuSpriteUniforms& u [[buffer(2)]],
                               uint vid [[vertex_id]]) {
    const SpriteRecord s = sprites[vid / 6];
    const float2 corner = kCorners[kQuad[vid % 6]];  // f2_ExtrusionCoef
    const uint f = u.features.x;
    const float4 speedLife = float4(s.speedLife);
    const float4 scaleRotAnim = float4(s.scaleRotAnim);
    const float4 dir1Time = float4(s.dir1Time);
    const float4 symSub = float4(float2(s.symmetry), float2(s.subSprite));

    // GET_INSTANCE_EXTRAPARAM: the pack's time, against the sprite's birth
    float time = u.extraParam.x;
    time -= dir1Time.w;
    const float normTime = saturate(time * speedLife.w);

    GpuSpriteOut out;
    out.color = d3dColor(s.color);
    const float2 fade = saturate(normTime * u.fadeInOut.xy + u.fadeInOut.zw);
    out.color.w *= fade.x * fade.y;

    float3 worldPos = float3(s.position);
    const float3 speed = speedLife.xyz + u.accelPosRot.xyz * time;
    worldPos += speed * time;

    float2 coef = corner * u.extCoefOp.xy + u.extCoefOp.zw;
    float2 scale = scaleRotAnim.xy * u.subSprScale.zw;
    scale = max(scale + u.scaleSpeed.xy * time, 0.0);
    coef *= scale;

    if (f & kGsRotation) {
        float angle = (f & kGsRotationMod) ? scaleRotAnim.z * u.accelPosRot.w * time
                                           : scaleRotAnim.z + u.accelPosRot.w * time;
        angle = fract(angle) - 0.5;
        float4 cosWeight;
        cosWeight.x = 1.0;
        cosWeight.y = angle * angle;
        cosWeight.z = cosWeight.y * cosWeight.y;
        cosWeight.w = cosWeight.z * cosWeight.y;
        const float4 sinWeight = cosWeight * angle;
        const float c = dot(cosWeight, u.cosSeries);
        const float sn = dot(sinWeight, u.sinSeries);
        const float2 tmp = coef;
        coef = tmp.xx * float2(c, -sn) + tmp.yy * float2(sn, c);
    }

    // A sprite whose alpha is zero is drawn with no size
    if (out.color.a == 0.0) coef = 0.0;

    float3 axis1, axis2;
    if (u.features.y == kExtrusionPlanarZ) {
        axis1 = dir1Time.xyz;
        axis2 = float3(dir1Time.y, -dir1Time.x, 0.0);
    } else if (u.features.y == kExtrusionPlanar) {
        axis1 = dir1Time.xyz;
        axis2 = float3(s.dir2);
    } else {  // EXTRUSION_CONST_AXIS
        axis1 = u.extrusionDir1Anim.xyz;
        axis2 = u.extrusionDir2.xyz;
    }
    worldPos += coef.x * axis1 + coef.y * axis2;

    out.position = u.viewProj * float4(worldPos, 1.0);
    // computeScreenSpaceCoord: f4_ProjToTex without D3D9's half-texel offset
    out.screenPos = float4(out.position.x * 0.5 + out.position.w * 0.5, out.position.y * -0.5 + out.position.w * 0.5,
                           out.position.z, out.position.w);
    out.texCoords = texCoordsOf(u, corner, symSub, scaleRotAnim.w, normTime, out.animBlend);
    out.color.a *= saturate(out.position.w * u.fades.x);
    return out;
}

fragment float4 FW_ps_Main(GpuSpriteOut in [[stage_in]],
                           constant FrameUniforms& frame [[buffer(1)]],
                           constant GpuSpriteUniforms& u [[buffer(2)]],
                           texture2d<float> diffuse [[texture(0)]],
                           depth2d<float> sceneDepth [[texture(7)]],
                           texture2d<float> smogBuffer [[texture(12)]],  // samp_SmogBuffer
                           sampler s [[sampler(0)]]) {
    const uint f = u.features.x;
    const float4 vertexColor = in.color * 2.0;
    float4 diffuseMap = diffuse.sample(s, in.texCoords.xy);
    if (f & kGsTexAnim) diffuseMap = mix(diffuseMap, diffuse.sample(s, in.texCoords.zw), in.animBlend);
    float4 color = vertexColor * diffuseMap * u.color;
    const float z = in.screenPos.w;
    // Without DO_DIFFUSE_LIGHTING: times the self-illumination
    color.rgb *= u.params[1].z;
    // ComputeForwardFogAndSmog: USE_FOG, then USE_SMOG (the smog colour is the fog colour register)
    const float3 fogColor = (f & kGsFogToBlack) ? float3(0.0) : frame.worldFog.rgb;
    if ((f & kGsFog) && frame.worldFogRange.y > 0.0) {
        color.rgb = mix(fogColor, color.rgb, fogTransmission(frame, z));
    }
    if (f & kGsSmog) {
        color.rgb = applySmog(frame, color.rgb, fogColor, z, uint2(in.position.xy), smogBuffer);
    }
    if (f & kGsDepthTransparency) {
        // GBufferZRead: the opaque scene's view depth (10000 where there's no geometry), against the
        // un-divided clip z
        const uint2 px = uint2(in.position.xy);
        const float d = sceneDepth.read(px);
        const float opaque = d < 1.0 ? linearZ(frame, d) : kBackgroundDepth;
        color.a *= saturate((opaque - in.screenPos.z) * u.params[1].w);
    }
    // PackColor: what the RGB10A2 target can hold
    return float4(clamp(color.rgb, 0.0, kMaxRgb10a2Range), saturate(color.a));
}
