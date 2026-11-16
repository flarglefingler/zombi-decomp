// SplashRabbids, after rabbids/SfxMat.fx: the general VFX material (water, rain sheets, fog
// cards, spider webs, light glows, particles). One vertex stage per geometry kind, FW_vs_Main for
// meshes (FW_vs_Main_Skinning for skinned ones) and FW_vs_Main_Particle for the particles' quads,
// feeding the techniques' pixel stages
// (each vertex stage also stands in for GM_vs_Main and BackBufferCopy_vs_Main, whose outputs are
// a part of FW_vs_Main's):
//   FW_ps_Main              tech_Forward: alpha, premultiplied, additive or One/One (pipeline
//                           state), or blend state 0 when it composites the refraction itself
//   FW_ps_OnlyRefract       tech_OnlyRefract
//   BackBufferCopy_ps_Main  tech_BackBufferCopy: the scene under the object into the copy target
//   GM_ps_Main              tech_GBuffer (blend mode 0)
// and tech_ZOnly's ZOnly_vs_Main / ZOnly_ps_Main for the spot shadow maps. The defines are
// feature bits (SfxUniforms.features.x), set by the renderer the way the key builders 0x503250 /
// 0x5017C0 set them. The game's SfxMat.fxh is empty: everything is here.
//
// Units: the scene target holds what the original has before PackColor (x 0.25 into RGB10A2),
// i.e. real units, so the shader's own pairs (precomputed lighting x 4, specular intensity x 4,
// cube intensity x 0.25, env attenuation x MAX_RGB10A2_RANGE) are kept as they are and PackColor
// is dropped. The output is clamped to what the packed target can hold.

#include "include/CommonReg.h"
#include "include/OpGeom.h"
#include "include/ReadGBuffer.h"
#include "include/forwardLighting.h"
#include "lighting/precompLighting.h"
#include "rabbids/smog.h"
#include "postprocess/hdr.h"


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
constant uint kSfxFogToBlack = 1u << 29;       // additive blend states 0x27 / 0x28: fog mode 1, the fog colour is black
constant uint kSfxPlanar1 = 1u << 30;          // USE_PLANAR1: mapper 0's UVs come from the object-space position
constant uint kSfxPlanar2 = 1u << 31;          // USE_PLANAR2: the refraction mappers' too
constant uint kSfxSmog = 1u;                   // features.w: USE_SMOG (the layer allows it; the smog pass keeps it in the mask)

struct SfxUniforms {
    float4x4 model;
    float4x4 modelViewProj;  // VS_Object_param.m_matWorldViewProj (see DrawUniforms)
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
    uint4 features;         // x: kSfx* bits, y: 1 = USE_SH, z: 1 = the geometry has vertex colours, w: kSfxSmog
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

// ComputeSourceUV then mat_UVn: the source is (u, v, 0, 1), or (x, y, z, 1) the object-space
// position for a planar mapper (USE_PLANAR1 / USE_PLANAR2), whose matrix holds the projection.
static inline float2 applyUvMatrix(constant SfxUniforms& u, uint mapper, float2 uv, bool planar, float3 pos) {
    float4 src = planar ? float4(pos, 1.0) : float4(uv, 0.0, 1.0);
    return float2(dot(src, u.uvMat[mapper * 2]), dot(src, u.uvMat[mapper * 2 + 1]));
}

// VS_ComputeTexCoords
static inline float4 sfxTexCoords(constant SfxUniforms& u, float2 uvIn, float3 pos, float lifetime, float globalTime) {
    const uint f = u.features.x;
    float2 translate = (f & kSfxParticleTime) ? float2(sfxCurve(u, 6, lifetime), sfxCurve(u, 9, lifetime)) : u.curves.zw;
    if (f & kSfxUvTransform) uvIn = applyUvMatrix(u, 0, uvIn, f & kSfxPlanar1, pos);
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

// FW_vs_Main's body, for both geometry kinds (and the part of it that GM_vs_Main and
// BackBufferCopy_vs_Main have).
static inline SfxVertexOut sfxVertex(SfxVertexIn in, constant FrameUniforms& frame, constant SfxUniforms& u,
                              constant GpuLight* lights) {
    const uint f = u.features.x;
    const float globalTime = frame.time.x;
    float3 pos = in.position;
    float4 color1 = u.features.z ? in.color : float4(0.5);
    geomNoise(u, globalTime, pos, color1);
    float4 world = u.model * float4(pos, 1.0);
    SfxVertexOut out;
    out.position = u.modelViewProj * float4(pos, 1.0);
    out.worldPos = world.xyz;
    // f4_ProjToTex without D3D9's half-texel offset
    out.screenPos = float4(out.position.x * 0.5 + out.position.w * 0.5, out.position.y * -0.5 + out.position.w * 0.5,
                           out.position.z, out.position.w);
    out.color = sfxVertexColor(u, color1, in.lifetime);
    float2 uvSrc = (f & kSfxUv2Details) ? in.uv1 : in.uv0;
    out.texcoords = sfxTexCoords(u, uvSrc, pos, in.lifetime, globalTime);
    out.threshold = (f & kSfxParticleTime) ? sfxCurve(u, 0, in.lifetime) : u.curves.x;

    // The vertex tangent, even for a planar mapper 0 with a normal map: ComputeSourceUV1AndTangent
    // writes VS_UVConst.f4_Tangent (the gizmo's first column, 0x5A4BC0) into the tangent, but
    // VS_ComputeTexCoords gets BO_vs_Input by value, so the write never leaves it (no shipped
    // planar mapper 0 has a normal map, and the PC cache has no such variant).
    float3 n = normalize((u.model * float4(in.normal, 0.0)).xyz);
    out.normal = n;
    float3 t = (u.model * float4(in.tangent.xyz, 0.0)).xyz;
    t = length(t) > 0.0 ? normalize(t) : float3(1, 0, 0);
    out.tangent = t;
    out.binormal = normalize(cross(t, n) * in.tangent.w);
    float3 viewDir = world.xyz - frame.cameraPos.xyz;

    // ComputeAccumulateLighting / ComputeAccumulateLightingWithoutNrm (sprites without normal)
    out.vtxLighting = 0.0;
    out.lightDir = (f & kSfxSpriteNoNormal) ? float3(0, 0, 0.0001) : n * 0.0001;
    if (f & (kSfxDiffuseLighting | kSfxSpecularLighting)) {
        accumulateLighting(frame, lights, u.lights, u.lightCounts.x, u.lightCounts.y, world.xyz, n,
                           !(f & kSfxSpriteNoNormal), out.vtxLighting, out.lightDir);
        if (f & kSfxLightingToAlpha) out.color.a *= dot(out.vtxLighting, float3(1.0 / 3.0));
    }

    // computeRefractionVS: the refraction UVs come from the untransformed UVs (or, with
    // USE_PLANAR2, the position, for both refraction mappers).
    if (f & kSfxUvTransform) {
        out.refractUv.xy = applyUvMatrix(u, 1, uvSrc, f & kSfxPlanar2, pos);
        out.refractUv.zw = (f & kSfxRefraction2) ? applyUvMatrix(u, 2, uvSrc, f & kSfxPlanar2, pos) : float2(0.0);
    } else {
        out.refractUv = float4(uvSrc, uvSrc);
    }

    if (f & kSfxNearFade) out.color.a *= saturate(out.position.w * u.fades.x);
    if (f & kSfxAngularFade) out.color.a *= saturate(abs(dot(normalize(viewDir), n) * u.fades.y));

    // ComputeEnvLighting, x MAX_RGB10A2_RANGE
    out.envAtt = 0.0;
    if (f & kSfxBoxEnv) {
        if (u.lightCounts.z) out.envAtt.x = envAttenuation(lights[u.lightCounts.z - 1], world.xyz);
        if (u.lightCounts.w) out.envAtt.y = envAttenuation(lights[u.lightCounts.w - 1], world.xyz);
        out.envAtt *= kMaxRgb10a2Range;
    }
    return out;
}

// FW_vs_Main for meshes.
vertex SfxVertexOut FW_vs_Main(VertexIn in [[stage_in]],
                               constant FrameUniforms& frame [[buffer(1)]],
                               constant SfxUniforms& u [[buffer(2)]],
                               constant GpuLight* lights [[buffer(3)]]) {
    SfxVertexIn v;
    v.position = in.position;
    v.normal = in.normal;
    v.tangent = in.tangent;
    v.uv0 = in.uv0;
    v.uv1 = in.uv1;
    v.color = in.color;
    v.lifetime = 0.0;  // meshes have no particle age in NORMAL.w
    return sfxVertex(v, frame, u, lights);
}

// FW_vs_Main with USE_GEOM1, for the skinned meshes of run-time objects (a material animation
// instance's layers on a zombie's outfit, Render/Metal/VisualItems.mm): the position, normal and
// tangent through the blend of the vertex's bones (include/OpGeom.h), then FW_vs_Main as it is. The PC
// cache's skinned forward variants do the same (e.g. VS key 0x01240200014800AE, the putrefaction's
// define set: OpGeomPos on the decompressed position, then VS_Object_param; 0x01240200020860AE, lit:
// the skinned normal normalised, then through the world matrix and normalised again).
vertex SfxVertexOut FW_vs_Main_Skinning(SkinnedVertexIn in [[stage_in]],
                                        constant FrameUniforms& frame [[buffer(1)]],
                                        constant SfxUniforms& u [[buffer(2)]],
                                        constant GpuLight* lights [[buffer(3)]],
                                        constant float4* palette [[buffer(kSkinPaletteBuffer)]]) {
    float4 skin[3];
    skinningMat(palette, in.geom0, in.geom1, skin);
    SfxVertexIn v;
    v.position = opGeomPos(in.position, skin);
    v.normal = opGeomDirection(in.normal, skin);
    v.tangent = float4(opGeomDirection(in.tangent.xyz, skin), in.tangent.w);
    v.uv0 = in.uv0;
    v.uv1 = in.uv1;
    v.color = in.color;
    v.lifetime = 0.0;
    return sfxVertex(v, frame, u, lights);
}

// FW_vs_Main for the particles: the quads the CPU builds each frame (Particles/ParticleSystem.cpp), shaded
// like any SplashRabbids draw with the particle's normalised age in NORMAL.w for
// USE_PARTICLE_TIME (BO_vs_Input.f4_Normal). Positions are already in the world (SfxUniforms.model
// is the identity).
struct ParticleVertexIn {
    float3 position [[attribute(0)]];
    float2 uv       [[attribute(1)]];
    float3 normal   [[attribute(2)]];
    float life      [[attribute(3)]];
    float4 color    [[attribute(4)]];  // bytes, normalised
};

vertex SfxVertexOut FW_vs_Main_Particle(ParticleVertexIn in [[stage_in]],
                                        constant FrameUniforms& frame [[buffer(1)]],
                                        constant SfxUniforms& u [[buffer(2)]],
                                        constant GpuLight* lights [[buffer(3)]]) {
    SfxVertexIn v;
    v.position = in.position;
    v.normal = in.normal;
    v.tangent = float4(1.0, 0.0, 0.0, 1.0);
    v.uv0 = in.uv;
    v.uv1 = in.uv;
    v.color = in.color;
    v.lifetime = in.life;
    return sfxVertex(v, frame, u, lights);
}

struct SfxTextures {
    texture2d<float> diffuse;
    texture2d<float> normalMap;
    texture2d<float> encoded;
    texture2d<float> refract1;
    texture2d<float> refract2;
    texture2d<float> copy;      // samp_BackBufferCopy: the copy target (or the scene, for tech_BackBufferCopy)
    texture2d<float> lightmap;
};

// PS_ComputeAlbedo
static float4 sfxAlbedo(constant SfxUniforms& u, SfxVertexOut in, texture2d<float> diffuse, sampler s) {
    const uint f = u.features.x;
    float4 tex = diffuse.sample(s, in.texcoords.xy);
    if (f & kSfxAnimatedBlend) {
        float2 uv2 = (f & kSfxAnimatedLines) ? float2(in.texcoords.x + u.params[1].x, in.texcoords.z) : in.texcoords.zy;
        tex = mix(tex, diffuse.sample(s, uv2), in.texcoords.w);
    }
    float4 c = in.color * tex;
    if ((f & kSfxAlphaTest) && c.a - in.threshold < 0.0) discard_fragment();
    return c * u.color;
}

// GetBumpNormal (the normal map follows the diffuse UVs, animation included)
static float3 sfxBumpNormal(constant SfxUniforms& u, SfxVertexOut in, texture2d<float> normalMap, sampler s,
                            thread float3& mapped) {
    const uint f = u.features.x;
    float4 tex = normalMap.sample(s, in.texcoords.xy);
    if (f & kSfxAnimatedBlend) {
        float2 uv2 = (f & kSfxAnimatedLines) ? float2(in.texcoords.x + u.params[1].x, in.texcoords.z) : in.texcoords.zy;
        tex = mix(tex, normalMap.sample(s, uv2), in.texcoords.w);
    }
    float3 m;
    if (f & kSfxBc5) {
        m.xy = tex.xy * 2.0 - 1.0;
        m.z = sqrt(max(1.0 + dot(m.xy, -m.xy), 0.0));
    } else {
        m = tex.xyz * 2.0 - 1.0;
    }
    mapped = m;
    return normalize(m.x * in.tangent + m.y * in.binormal + m.z * in.normal);
}

// GetPrecompLightingAndShadow for SfxMat: the lightmap is sampled at the diffuse UVs (the
// shader passes f4_TexCoords01; known-bugs.md), with the lightmap's own clamped sampler
// (kLightmapSampler, lighting/precompLighting.h), SH on the world normal otherwise. Real units.
static float3 sfxPrecomp(constant SfxUniforms& u, constant FrameUniforms& frame, float2 uv, float3 n, float selfIllum,
                         texture2d<float> lightmap) {
    float3 precomp = 0.0;
    if (u.lmScale.w > 0.0) {
        precomp = lightmap.sample(kLightmapSampler, uv).rgb * u.lmScale.rgb + u.lmOffset.rgb;
    } else {
        if (u.features.y) precomp = saturate(u.sh[0].rgb + n.x * u.sh[1].rgb + n.y * u.sh[2].rgb + n.z * u.sh[3].rgb);
        precomp += frame.ambient.rgb / kMaxRgb10a2Range;
    }
    return (precomp + selfIllum) * kMaxRgb10a2Range;
}

// computeRefractColorPS: the scene behind, shifted by the refraction layers where the shifted
// lookup stays inside the copied region (alpha 1).
static float3 sfxRefractColor(constant SfxUniforms& u, SfxVertexOut in, float alpha, float2 screenUv, SfxTextures t,
                              sampler s, sampler copySampler) {
    const uint f = u.features.x;
    float4 r = t.refract1.sample(s, in.refractUv.xy);
    if (f & kSfxRefraction2) r = mix(r, t.refract2.sample(s, in.refractUv.zw), u.refractParam.x);
    r.xy = r.xy * 2.0 - 1.0;
    if (f & kSfxRefractionMask) r.a *= alpha;
    float2 shift = r.xy * r.a * u.refractParam.y;

    float4 base = t.copy.sample(copySampler, screenUv);
    float4 shifted = t.copy.sample(copySampler, screenUv + shift);
    shifted.w = shifted.w >= 1.0 ? 1.0 : 0.0;
    return mix(base.xyz, shifted.xyz, shifted.w);
}

// What the RGB10A2 target can hold: 0..4 in real units, alpha 0..1.
static float4 packedRange(float4 c) {
    return float4(clamp(c.rgb, 0.0, kMaxRgb10a2Range), saturate(c.a));
}

// FW_ps_Main
fragment float4 FW_ps_Main(SfxVertexOut in [[stage_in]],
                           constant FrameUniforms& frame [[buffer(1)]],
                           constant SfxUniforms& u [[buffer(2)]],
                           texture2d<float> diffuse [[texture(0)]],
                           texture2d<float> normalMap [[texture(1)]],
                           texture2d<float> encoded [[texture(2)]],
                           texture2d<float> refract1 [[texture(3)]],
                           texture2d<float> refract2 [[texture(4)]],
                           texture2d<float> copy [[texture(5)]],
                           texture2d<float> lightmap [[texture(6)]],
                           depth2d<float> sceneDepth [[texture(7)]],
                           texturecube<float> env0 [[texture(8)]],
                           texturecube<float> env1 [[texture(9)]],
                           texture2d<float> smogBuffer [[texture(12)]],  // samp_SmogBuffer
                           sampler s [[sampler(0)]],
                           sampler copySampler [[sampler(1)]]) {
    if (in.worldPos.z > frame.debug.x) discard_fragment();
    const uint f = u.features.x;
    float4 color = sfxAlbedo(u, in, diffuse, s);
    const float2 screenUv = in.screenPos.xy / in.screenPos.w;
    const float z = in.screenPos.w;

    float specIntensity = u.params[0].x, specPower = u.params[0].y, cubeBlur = u.params[0].z;
    const float cubeIntensity = u.params[0].w;
    if (f & kSfxEncoded) {
        float4 e = encoded.sample(s, in.texcoords.xy);
        specIntensity = e.x;
        specPower = e.y;
        cubeBlur = e.z;
    }
    const float selfIllum = u.params[1].z;

    if (f & (kSfxDiffuseLighting | kSfxSpecularLighting)) {
        float3 mapped = float3(0, 0, 1);
        float3 n = (f & kSfxBump) ? sfxBumpNormal(u, in, normalMap, s, mapped) : in.normal;
        n = normalize(n);
        float3 vertexLighting = in.vtxLighting;
        float3 lightDir = normalize(in.lightDir);
        float3 pixelLighting = sfxPrecomp(u, frame, in.texcoords.xy, n, selfIllum, lightmap);
        float3 specLight = 0.0;
        if (f & kSfxSpriteHalfNormal) {
            if (f & kSfxDiffuseLighting) pixelLighting += vertexLighting;
        } else {
            if (f & kSfxDiffuseLighting) pixelLighting += dot(n, lightDir) * vertexLighting;
            if (f & kSfxSpecularLighting) {
                float3 r = reflect(normalize(in.worldPos - frame.cameraPos.xyz), n);
                specLight = pow(saturate(dot(lightDir, r)), specPower) * vertexLighting;
                if (f & kSfxBoxEnv) {
                    specLight += env0.sample(s, r, level(cubeBlur * 4.0)).rgb * in.envAtt.x * cubeIntensity;
                    specLight += env1.sample(s, r, level(cubeBlur * 4.0)).rgb * in.envAtt.y * cubeIntensity;
                }
            }
        }
        if (f & kSfxDiffuseLighting) color.rgb *= pixelLighting;
        if (!(f & kSfxSpriteHalfNormal) && (f & kSfxSpecularLighting)) color.rgb += specIntensity * specLight;
    } else {
        color.rgb *= selfIllum;
    }

    // ComputeForwardFogAndSmog: USE_FOG, then USE_SMOG
    // The blend state's fog mode picks the fog colour (0x5AFA10): black for the additive states (the
    // smog colour is the same register)
    const float3 fogColor = (f & kSfxFogToBlack) ? float3(0.0) : frame.worldFog.rgb;
    if ((f & kSfxFog) && frame.worldFogRange.y > 0.0) {
        color.rgb = mix(fogColor, color.rgb, fogTransmission(frame, z));
    }
    if (u.features.w & kSfxSmog) {
        color.rgb = applySmog(frame, color.rgb, fogColor, z, uint2(in.position.xy), smogBuffer);
    }

    if (f & kSfxDepthTransparency) {
        // GBufferZRead: the opaque scene's view depth (10000 where there's no geometry), against the
        // un-divided clip z
        uint2 px = uint2(in.position.xy);
        float d = sceneDepth.read(px);
        const float opaque = d < 1.0 ? linearZ(frame, d) : kBackgroundDepth;
        color.a *= saturate((opaque - in.screenPos.z) * u.params[1].w);
    }

    if (f & kSfxRefraction1) {
        SfxTextures t{diffuse, normalMap, encoded, refract1, refract2, copy, lightmap};
        float3 base = sfxRefractColor(u, in, color.a, screenUv, t, s, copySampler);
        color.rgb = (f & kSfxRefractionAddAlpha) ? base + color.rgb * color.a : mix(base, color.rgb, color.a);
    }
    return packedRange(color);
}

// FW_ps_OnlyRefract: the refracted scene only, alpha 1.
fragment float4 FW_ps_OnlyRefract(SfxVertexOut in [[stage_in]],
                                  constant FrameUniforms& frame [[buffer(1)]],
                                  constant SfxUniforms& u [[buffer(2)]],
                                  texture2d<float> diffuse [[texture(0)]],
                                  texture2d<float> refract1 [[texture(3)]],
                                  texture2d<float> refract2 [[texture(4)]],
                                  texture2d<float> copy [[texture(5)]],
                                  sampler s [[sampler(0)]],
                                  sampler copySampler [[sampler(1)]]) {
    if (in.worldPos.z > frame.debug.x) discard_fragment();
    float4 color = sfxAlbedo(u, in, diffuse, s);
    const float2 screenUv = in.screenPos.xy / in.screenPos.w;
    SfxTextures t{diffuse, diffuse, diffuse, refract1, refract2, copy, diffuse};
    return packedRange(float4(sfxRefractColor(u, in, color.a, screenUv, t, s, copySampler), 1.0));
}

// BackBufferCopy_ps_Main: the scene under the object, alpha 1, into the copy target.
fragment float4 BackBufferCopy_ps_Main(SfxVertexOut in [[stage_in]],
                                       texture2d<float> scene [[texture(5)]],
                                       sampler copySampler [[sampler(1)]]) {
    return float4(scene.sample(copySampler, in.screenPos.xy / in.screenPos.w).rgb, 1.0);
}

// GM_ps_Main (blend mode 0): the usual G-buffer write, like basic.fx's (albedo / 2, dynamic).
fragment GBufferOut GM_ps_Main(SfxVertexOut in [[stage_in]],
                               constant FrameUniforms& frame [[buffer(1)]],
                               constant SfxUniforms& u [[buffer(2)]],
                               texture2d<float> diffuse [[texture(0)]],
                               texture2d<float> normalMap [[texture(1)]],
                               texture2d<float> encoded [[texture(2)]],
                               texture2d<float> lightmap [[texture(6)]],
                               sampler s [[sampler(0)]]) {
    if (in.worldPos.z > frame.debug.x) discard_fragment();
    const uint f = u.features.x;
    float3 mapped = float3(0, 0, 1);
    float3 n = (f & kSfxBump) ? sfxBumpNormal(u, in, normalMap, s, mapped) : normalize(in.normal);
    float4 albedo = sfxAlbedo(u, in, diffuse, s);
    float4 spec = float4(u.params[0].xyz, u.params[0].w);  // intensity, power / 100, cube blur, cube intensity
    if (f & kSfxEncoded) spec.xyz = encoded.sample(s, in.texcoords.xy).xyz;
    GBufferOut out;
    out.albedo = float4(albedo.rgb / kBiasAlbedoFactor, 1.0);  // gbuffer.dynamic = 1
    out.normal = float4(n, 0.0);
    out.precomp = float4(sfxPrecomp(u, frame, in.texcoords.xy, n, u.params[1].z, lightmap), 1.0);
    out.lightParams = float4(spec.x, spec.y, spec.w, spec.z);
    return out;
}

// Spot shadow maps (0x5A6580 -> 0x5A8A00), ZOnly_vs_Main / ZOnly_ps_Main. A G-buffer layer with
// alpha test or vertex noise (pass mask 0x10000000, 0x5034B0) draws with its own shader, tech_ZOnly
// with SHADOW_MAP (PC cache: VS ...030008 / ...070008, PS 0x108 / 0x8): the noise moves the
// vertices as in the scene, the UVs take only the curves' scroll, and the alpha test clips diffuse
// alpha x vertex alpha x 2 x opacity against the threshold. Any other alpha-tested SplashRabbids
// caster (a forward layer) draws with shadowMap.fx tech_ShadowMapDB and USE_MASK (+
// USE_UV_TRANSFORM with the layer's UV transform): the diffuse alpha alone against the threshold
// (0x500D50, 0x5AFAF0: PS c0.x); mode 1 here stands in for it, as it needs the layer's constants.
// Both move the casters away from the light like lighting/shadowMap.metal.
struct SfxShadowUniforms {
    float4x4 lightViewProj;
    float4 light;   // xyz: the light's position, w: how far casters move away from it, relative
    uint4 mode;     // x: 0 the layer's own shader, 1 tech_ShadowMapDB; y: 1 = alpha test
    float4 time;    // x: the global clock (Trans_VS_Global.f4_Ambient.w), for the noise
    float4 ortho;   // the sun's cascades: xyz the light's direction, w: 1 = ortho (lighting/shadowMap.metal)
    float4 cameraZ; // the player's camera view-depth row
    float4 bias;    // x the least push, w per metre of view depth
};

struct SfxShadowOut {
    float4 position [[position]];
    float2 uv;
    float alpha;
    float threshold;
};

vertex SfxShadowOut ZOnly_vs_Main(VertexIn in [[stage_in]],
                                  constant SfxShadowUniforms& s [[buffer(1)]],
                                  constant SfxUniforms& u [[buffer(2)]]) {
    const bool own = s.mode.x == 0;
    float3 pos = in.position;
    float4 color = u.features.z ? in.color : float4(0.5);
    if (own) geomNoise(u, s.time.x, pos, color);
    float3 world = (u.model * float4(pos, 1.0)).xyz;
    if (s.ortho.w != 0.0) {
        world += s.ortho.xyz * max(s.bias.x, abs(dot(world, s.cameraZ.xyz) + s.cameraZ.w) * s.bias.w);
    } else {
        world += (world - s.light.xyz) * s.light.w;
    }
    SfxShadowOut out;
    out.position = s.lightViewProj * float4(world, 1.0);
    if (own) {
        out.uv = in.uv0 + u.curves.zw;
        out.alpha = color.w * 2.0 * u.curves.y;
    } else {
        out.uv = (u.features.x & kSfxUvTransform) ? applyUvMatrix(u, 0, in.uv0, false, pos) : in.uv0;
        out.alpha = 1.0;
    }
    out.threshold = u.curves.x;
    return out;
}

fragment void ZOnly_ps_Main(SfxShadowOut in [[stage_in]],
                            constant SfxShadowUniforms& s [[buffer(1)]],
                            texture2d<float> diffuse [[texture(0)]],
                            sampler samp [[sampler(0)]]) {
    if (s.mode.y != 0 && diffuse.sample(samp, in.uv).a * in.alpha < in.threshold) discard_fragment();
}
