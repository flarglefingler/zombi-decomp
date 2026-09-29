// SplashRabbids, after rabbids/SfxMat.fx: the general VFX material (water, rain sheets, fog
// cards, spider webs, light glows, particles). One vertex stage per geometry kind (meshes here,
// particles in material/particles.metal) feeding shared pixel stages:
//   fs_sfx_forward      tech_Forward: alpha, premultiplied, additive or One/One (pipeline state),
//                       or blend state 0 when it composites the refraction itself
//   fs_sfx_only_refract tech_OnlyRefract
//   fs_sfx_copy         tech_BackBufferCopy: the scene under the object into the copy target
//   fs_sfx_gbuffer      tech_GBuffer (blend mode 0)
// The defines are feature bits (SfxUniforms.features.x), set by the renderer the way the key
// builders 0x503250 / 0x5017C0 set them.
//
// Units: the scene target holds what the original has before PackColor (x 0.25 into RGB10A2),
// i.e. real units, so the shader's own pairs (precomputed lighting x 4, specular intensity x 4,
// cube intensity x 0.25, env attenuation x MAX_RGB10A2_RANGE) are kept as they are and PackColor
// is dropped. The output is clamped to what the packed target can hold.
//
// This header holds the feature bits, the constants and the shared vertex code; the pixel
// stages are in rabbids/sfxMat.metal, the particle vertex stage in material/particles.metal.
#pragma once

#include "include/common.h"

constant uint kSfxAnimatedTexture = 1u << 0;   // USE_ANIMATED_TEXTURE
constant uint kSfxAnimatedBlend = 1u << 1;     // USE_ANIMATED_BLEND
constant uint kSfxAnimatedLines = 1u << 2;     // USE_ANIMATED_LINES
constant uint kSfxParticleTime = 1u << 3;      // USE_PARTICLE_TIME
constant uint kSfxUvTransform = 1u << 4;       // USE_UV_TRANSFORM
constant uint kSfxAlphaTest = 1u << 5;         // USE_ALPHATEST
constant uint kSfxDiffuseLighting = 1u << 6;   // DO_DIFFUSE_LIGHTING
constant uint kSfxSpecularLighting = 1u << 7;  // DO_SPECULAR_LIGHTING
constant uint kSfxBump = 1u << 8;              // USE_BUMP_TEXTURE
constant uint kSfxBc5 = 1u << 9;               // USE_NORMALMAP_BC5
constant uint kSfxEncoded = 1u << 10;          // USE_ENCODED
constant uint kSfxDepthTransparency = 1u << 11;  // USE_DEPTH_TRANSPARENCY
constant uint kSfxNearFade = 1u << 12;         // USE_NEAR_FADE
constant uint kSfxAngularFade = 1u << 13;      // USE_ANGULAR_FADE
constant uint kSfxLightingToAlpha = 1u << 14;  // USE_LIGHTING_TO_ALPHA
constant uint kSfxInstanceColor = 1u << 15;    // USE_INSTANCECOLOR
constant uint kSfxNoVertexRgb = 1u << 16;      // DONT_USE_VERTEX_COLOR_RGB
constant uint kSfxFog = 1u << 17;              // USE_FOG
constant uint kSfxRefraction1 = 1u << 18;      // USE_REFRACTION1
constant uint kSfxRefraction2 = 1u << 19;      // USE_REFRACTION2
constant uint kSfxRefractionAddAlpha = 1u << 20;  // USE_REFRACTIONADDALPHA
constant uint kSfxRefractionMask = 1u << 21;   // USE_REFRACTIONMASK
constant uint kSfxUv2Details = 1u << 22;       // USE_UV2DETAILS
constant uint kSfxNoiseX = 1u << 23;           // USE_GEOM_NOISE_X
constant uint kSfxNoiseY = 1u << 24;           // USE_GEOM_NOISE_Y
constant uint kSfxNoiseZ = 1u << 25;           // USE_GEOM_NOISE_Z
constant uint kSfxSpriteHalfNormal = 1u << 26; // SPRITE_LIGHTING_HALF_NORMAL
constant uint kSfxSpriteNoNormal = 1u << 27;   // SPRITE_LIGHTING_NO_NORMAL
constant uint kSfxBoxEnv = 1u << 28;           // BOX_ENV0/1 (lights in lightCounts.zw)

struct SfxUniforms {
    float4x4 model;
    // VS_MatConst (c17)
    float4 curves;          // f4_Curves: threshold, opacity, U and V translation (the material clock's curves)
    float4 anim;            // f4_Anim: columns * lines, 1 / columns, period, speed
    float4 noiseSpeed;      // f4_NoiseSpeed
    float4 noiseIntensity;  // f4_NoiseIntensity; w: lower clamp (0 or -100000)
    float4 noiseScale;      // f4_NoiseScale: scale / 2 pi; w: 1 = weighted by vertex red
    float4 animLines;       // f4_AnimLines: lines, 1 / lines, 1 / (columns * lines)
    float4 fades;           // f4_Fades: 1 / near fade distance, -max(angular fade, 1)
    float4 curveTables[12]; // f4_CurveThreshold, f4_CurveOpacity, f4_CurveTranslationU, V: 3 each (USE_PARTICLE_TIME)
    float4 uvMat[6];        // mat_UV1..3 (VS c47 + 2 * mapper), two rows each
    // PS_MatConst (c5)
    float4 params[2];       // f4_Params: [0] spec intensity, spec power, cube blur, cube intensity;
                            //            [1] 1 / columns, -1, self-illumination, depth transparency factor
    float4 color;           // f4_Color
    float4 refractParam;    // f4_refractParam: layer 2 blend, refraction intensity
    // instance
    float4 instanceColor;   // f4_ExtraColor
    float4 sh[4];           // PS_SHData
    float4 lmScale;         // w: 1 = USE_LIGHTMAP
    float4 lmOffset;
    uint4 features;         // x: kSfx* bits, y: 1 = USE_SH, z: 1 = the geometry has vertex colours
    uint4 lights[3];        // forward lights (indices into the light buffer): lightCounts.x omni, then lightCounts.y spot
    uint4 lightCounts;      // x omni, y spot, z env light 0 index + 1, w env light 1 index + 1
};

struct SfxVertexOut {
    float4 position [[position, invariant]];
    float4 texcoords;     // f4_TexCoords01: uv, second anim frame, blend weight
    float4 color;         // vertex colour (x 2, opacity, fades)
    float threshold;      // f4_TangentThreshold.w
    float4 refractUv;     // f4_RefractTexCoord
    float4 screenPos;     // computeScreenSpaceCoord: xy (* w), z clip z, w clip w
    float3 worldPos;
    float3 normal;        // world
    float3 tangent;
    float3 binormal;
    float3 vtxLighting;   // accumulated vertex light colour
    float3 lightDir;      // accumulated weighted light direction
    float2 envAtt;        // env light 0 / 1 attenuation x MAX_RGB10A2_RANGE
};

// What a vertex stage feeds the shared SfxMat vertex code.
struct SfxVertexIn {
    float3 position;   // object space
    float3 normal;
    float4 tangent;    // xyz, w: binormal sign
    float2 uv0, uv1;
    float4 color;      // raw COLOR0 (0..1)
    float lifetime;    // NORMAL.w: normalised particle age
};

// ComputeCurve: a 4-segment piecewise-linear curve (0x502560).
static inline float sfxCurve(constant SfxUniforms& u, uint first, float t) {
    float4 v = u.curveTables[first] * t + u.curveTables[first + 1];
    float3 c = t - u.curveTables[first + 2].xyz;
    if (c.y < 0.0) return c.x < 0.0 ? v.x : v.y;
    return c.z < 0.0 ? v.z : v.w;
}

// ComputeCos4: four cosines of angles in turns, as a polynomial.
static inline float4 cos4(float4 a) {
    const float4 k = float4(1.0, -19.7392 + 0.4, 64.9394 + 1.0, -85.4568 + 3.125);
    a = fract(a) - 0.5;
    float4 a2 = a * a, a4 = a2 * a2, a6 = a4 * a2;
    return k.x + a2 * k.y + a4 * k.z + a6 * k.w;
}

// ComputeGeomNoise, in object space on the global clock.
static inline void geomNoise(constant SfxUniforms& u, float time, thread float3& pos, thread float4& color) {
    const uint f = u.features.x;
    if (!(f & (kSfxNoiseX | kSfxNoiseY | kSfxNoiseZ))) return;
    float3 delta = 0.0;
    float3 speed = u.noiseSpeed.xyz * time;
    const float4 sgn = float4(1, -1, 1, -1);
    if (f & kSfxNoiseX) {
        float4 a = pos.yyzz * u.noiseScale.x * float4(1, 1.57, 1.123, 1.123 * 1.57) + speed.x * sgn;
        delta.x = dot(cos4(a), u.noiseIntensity.x * float4(1, 0.75, 1, 0.75));
    }
    if (f & kSfxNoiseY) {
        float4 a = pos.zzxx * u.noiseScale.y * float4(1, 1.77, 0.9853, 0.9853 * 1.77) + speed.y * sgn;
        delta.y = dot(cos4(a), u.noiseIntensity.y * float4(1, 0.75, 1, 0.75));
    }
    if (f & kSfxNoiseZ) {
        float4 a = pos.xxyy * u.noiseScale.z * float4(1, 1.43, 1.175, 1.175 * 1.43) + speed.z * sgn;
        delta.z = dot(cos4(a), u.noiseIntensity.z * float4(1, 0.75, 1, 0.75));
    }
    delta *= mix(1.0, color.x, u.noiseScale.w);
    color.xyz = mix(color.xyz, 0.5, u.noiseScale.w);
    delta = max(delta, u.noiseIntensity.w);
    pos += delta;
}

// VS_ComputeVertexColor
static inline float4 sfxVertexColor(constant SfxUniforms& u, float4 c, float lifetime) {
    const uint f = u.features.x;
    float opacity = (f & kSfxParticleTime) ? sfxCurve(u, 3, lifetime) : u.curves.y;
    float4 color = (f & kSfxNoVertexRgb) ? float4(0.5, 0.5, 0.5, c.w) : c;
    color *= 2.0;
    color.w *= opacity;
    if (f & kSfxInstanceColor) color *= u.instanceColor;
    return color;
}

static inline float2 applyUvMatrix(constant SfxUniforms& u, uint mapper, float2 uv) {
    float4 src = float4(uv, 0.0, 1.0);
    return float2(dot(src, u.uvMat[mapper * 2]), dot(src, u.uvMat[mapper * 2 + 1]));
}

// VS_ComputeTexCoords
static inline float4 sfxTexCoords(constant SfxUniforms& u, float2 uvIn, float lifetime, float globalTime) {
    const uint f = u.features.x;
    float2 translate = (f & kSfxParticleTime) ? float2(sfxCurve(u, 6, lifetime), sfxCurve(u, 9, lifetime)) : u.curves.zw;
    if (f & kSfxUvTransform) uvIn = applyUvMatrix(u, 0, uvIn);
    float4 t = float4(uvIn + translate, 0.0, 0.0);
    if (f & kSfxAnimatedTexture) {
        float time = (f & kSfxParticleTime) ? min(lifetime * u.anim.w, 1.0 - u.animLines.z)
                                            : u.anim.w * (fract(globalTime / u.anim.z) * u.anim.z);  // myPositiveModulo
        t.x = (t.x + floor(time * u.anim.x)) * u.anim.y;
        if (f & kSfxAnimatedLines) {
            float y = 1.0 - t.y;
            t.y = 1.0 - (y + floor(time * u.animLines.x)) * u.animLines.y;
            if (f & kSfxAnimatedBlend) {
                t.z = 1.0 - (y + floor((time + u.animLines.z) * u.animLines.x)) * u.animLines.y;
                t.w = fract(time * u.anim.x);
            }
        } else if (f & kSfxAnimatedBlend) {
            t.z = t.x + u.anim.y;
            t.w = fract(time * u.anim.x);
        }
    }
    return t;
}

// A box environment light's attenuation at a point (ComputeEnvLighting, the same box maths as
// the deferred ps_Main_BoxEnv), with the view's environment intensity.
static inline float envAttenuation(constant GpuLight& light, float envIntensity, float3 p) {
    float3 d = (light.shadowViewProj * float4(p - light.position.xyz, 0.0)).xyz;
    float3 a = saturate((light.direction.xyz - abs(d)) / (light.direction.xyz - light.info.xyz));
    return min(min(a.x, a.y), a.z) * envIntensity;
}

// The forward light constants: the renderer's light colour (as the deferred pass uses it).
static inline float3 forwardLightColor(constant FrameUniforms& frame, constant GpuLight& l) {
    float3 c = l.color.rgb;
    if (l.misc.y & kLightScaleByWorldFactor) c *= frame.lighting.x;
    return l.misc.w ? -c : c;
}

// FW_vs_Main (and the common part of the other vertex shaders).
static inline SfxVertexOut sfxVertex(SfxVertexIn in, constant FrameUniforms& frame, constant SfxUniforms& u,
                              constant GpuLight* lights) {
    const uint f = u.features.x;
    const float globalTime = frame.time.x;
    float3 pos = in.position;
    float4 color1 = u.features.z ? in.color : float4(0.5);
    geomNoise(u, globalTime, pos, color1);
    float4 world = u.model * float4(pos, 1.0);
    SfxVertexOut out;
    out.position = frame.viewProj * world;
    out.worldPos = world.xyz;
    // f4_ProjToTex without D3D9's half-texel offset
    out.screenPos = float4(out.position.x * 0.5 + out.position.w * 0.5, out.position.y * -0.5 + out.position.w * 0.5,
                           out.position.z, out.position.w);
    out.color = sfxVertexColor(u, color1, in.lifetime);
    float2 uvSrc = (f & kSfxUv2Details) ? in.uv1 : in.uv0;
    out.texcoords = sfxTexCoords(u, uvSrc, in.lifetime, globalTime);
    out.threshold = (f & kSfxParticleTime) ? sfxCurve(u, 0, in.lifetime) : u.curves.x;

    float3 n = normalize((u.model * float4(in.normal, 0.0)).xyz);
    out.normal = n;
    float3 t = (u.model * float4(in.tangent.xyz, 0.0)).xyz;
    t = length(t) > 0.0 ? normalize(t) : float3(1, 0, 0);
    out.tangent = t;
    out.binormal = normalize(cross(t, n) * in.tangent.w);
    float3 viewDir = world.xyz - frame.cameraPos.xyz;

    // ComputeAccumulateLighting (forwardLighting.fxh): half-Lambert omni and spot lights.
    out.vtxLighting = 0.0;
    out.lightDir = (f & kSfxSpriteNoNormal) ? float3(0, 0, 0.0001) : n * 0.0001;
    if (f & (kSfxDiffuseLighting | kSfxSpecularLighting)) {
        const uint total = u.lightCounts.x + u.lightCounts.y;
        for (uint i = 0; i < total; i++) {
            constant GpuLight& l = lights[u.lights[i / 4][i % 4]];
            float3 dir = l.position.xyz - world.xyz;
            float dist = length(dir);
            dir /= max(dist, 1e-5);
            float att = (f & kSfxSpriteNoNormal) ? 1.0 : dot(n, dir) * 0.5 + 0.5;
            if (i >= u.lightCounts.x) {  // spot
                float cone = saturate(dot(dir, -l.direction.xyz) * l.info.z + l.info.w);
                att = (f & kSfxSpriteNoNormal) ? cone : att * cone;
            }
            att *= saturate(dist * l.info.x + l.info.y);
            out.vtxLighting += forwardLightColor(frame, l) * att;
            out.lightDir += dir * att;
        }
        if (f & kSfxLightingToAlpha) out.color.a *= dot(out.vtxLighting, float3(1.0 / 3.0));
    }

    // computeRefractionVS: the refraction UVs come from the untransformed UVs.
    if (f & kSfxUvTransform) {
        out.refractUv.xy = applyUvMatrix(u, 1, uvSrc);
        out.refractUv.zw = (f & kSfxRefraction2) ? applyUvMatrix(u, 2, uvSrc) : float2(0.0);
    } else {
        out.refractUv = float4(uvSrc, uvSrc);
    }

    if (f & kSfxNearFade) out.color.a *= saturate(out.position.w * u.fades.x);
    if (f & kSfxAngularFade) out.color.a *= saturate(abs(dot(normalize(viewDir), n) * u.fades.y));

    // ComputeEnvLighting, x MAX_RGB10A2_RANGE
    out.envAtt = 0.0;
    if (f & kSfxBoxEnv) {
        if (u.lightCounts.z) out.envAtt.x = envAttenuation(lights[u.lightCounts.z - 1], frame.lighting.y, world.xyz);
        if (u.lightCounts.w) out.envAtt.y = envAttenuation(lights[u.lightCounts.w - 1], frame.lighting.y, world.xyz);
        out.envAtt *= kMaxRgb10a2Range;
    }
    return out;
}
