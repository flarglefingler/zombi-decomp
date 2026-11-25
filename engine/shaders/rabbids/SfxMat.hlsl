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

#include "include/CommonReg.hlsli"
#include "include/OpGeom.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "include/forwardLighting.hlsli"
#include "lighting/precompLighting.hlsli"
#include "rabbids/smog.hlsli"
#include "postprocess/hdr.hlsli"
#include "zd/core/select.hlsli"


static const uint kSfxAnimatedTexture = 1u << 0;   // USE_ANIMATED_TEXTURE
static const uint kSfxAnimatedBlend = 1u << 1;     // USE_ANIMATED_BLEND
static const uint kSfxAnimatedLines = 1u << 2;     // USE_ANIMATED_LINES
static const uint kSfxParticleTime = 1u << 3;      // USE_PARTICLE_TIME
static const uint kSfxUvTransform = 1u << 4;       // USE_UV_TRANSFORM
static const uint kSfxAlphaTest = 1u << 5;         // USE_ALPHATEST
static const uint kSfxDiffuseLighting = 1u << 6;   // DO_DIFFUSE_LIGHTING
static const uint kSfxSpecularLighting = 1u << 7;  // DO_SPECULAR_LIGHTING
static const uint kSfxBump = 1u << 8;              // USE_BUMP_TEXTURE
static const uint kSfxBc5 = 1u << 9;               // USE_NORMALMAP_BC5
static const uint kSfxEncoded = 1u << 10;          // USE_ENCODED
static const uint kSfxDepthTransparency = 1u << 11;  // USE_DEPTH_TRANSPARENCY
static const uint kSfxNearFade = 1u << 12;         // USE_NEAR_FADE
static const uint kSfxAngularFade = 1u << 13;      // USE_ANGULAR_FADE
static const uint kSfxLightingToAlpha = 1u << 14;  // USE_LIGHTING_TO_ALPHA
static const uint kSfxInstanceColor = 1u << 15;    // USE_INSTANCECOLOR
static const uint kSfxNoVertexRgb = 1u << 16;      // DONT_USE_VERTEX_COLOR_RGB
static const uint kSfxFog = 1u << 17;              // USE_FOG
static const uint kSfxRefraction1 = 1u << 18;      // USE_REFRACTION1
static const uint kSfxRefraction2 = 1u << 19;      // USE_REFRACTION2
static const uint kSfxRefractionAddAlpha = 1u << 20;  // USE_REFRACTIONADDALPHA
static const uint kSfxRefractionMask = 1u << 21;   // USE_REFRACTIONMASK
static const uint kSfxUv2Details = 1u << 22;       // USE_UV2DETAILS
static const uint kSfxNoiseX = 1u << 23;           // USE_GEOM_NOISE_X
static const uint kSfxNoiseY = 1u << 24;           // USE_GEOM_NOISE_Y
static const uint kSfxNoiseZ = 1u << 25;           // USE_GEOM_NOISE_Z
static const uint kSfxSpriteHalfNormal = 1u << 26; // SPRITE_LIGHTING_HALF_NORMAL
static const uint kSfxSpriteNoNormal = 1u << 27;   // SPRITE_LIGHTING_NO_NORMAL
static const uint kSfxBoxEnv = 1u << 28;           // BOX_ENV0/1 (lights in lightCounts.zw)
static const uint kSfxFogToBlack = 1u << 29;       // additive blend states 0x27 / 0x28: fog mode 1, the fog colour is black
static const uint kSfxPlanar1 = 1u << 30;          // USE_PLANAR1: mapper 0's UVs come from the object-space position
static const uint kSfxPlanar2 = 1u << 31;          // USE_PLANAR2: the refraction mappers' too
static const uint kSfxSmog = 1u;                   // features.w: USE_SMOG (the layer allows it; the smog pass keeps it in the mask)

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

// The draw's constants (buffer 2; CommonReg.hlsli's `draw` is not used by this library)
ConstantBuffer<SfxUniforms> u : SHADER_CBUFFER(2);

// The position is invariant (ISOLATE: every vertex stage's is, zd_spirv_to_msl), as the Metal source's was.
struct SfxVertexOut {
    float4 position : SV_Position;
    float4 texcoords : TEXCOORD0;    // f4_TexCoords01: uv, second anim frame, blend weight
    float4 color : TEXCOORD1;        // vertex colour (x 2, opacity, fades)
    float threshold : TEXCOORD2;     // f4_TangentThreshold.w
    float4 refractUv : TEXCOORD3;    // f4_RefractTexCoord
    float4 screenPos : TEXCOORD4;    // computeScreenSpaceCoord: xy (* w), z clip z, w clip w
    float3 worldPos : TEXCOORD5;
    float3 normal : TEXCOORD6;       // world
    float3 tangent : TEXCOORD7;
    float3 binormal : TEXCOORD8;
    float3 vtxLighting : TEXCOORD9;  // accumulated vertex light colour
    float3 lightDir : TEXCOORD10;    // accumulated weighted light direction
    float2 envAtt : TEXCOORD11;      // env light 0 / 1 attenuation x MAX_RGB10A2_RANGE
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
float sfxCurve(uint first, float t) {
    const float4 v = u.curveTables[first] * t + u.curveTables[first + 1];
    const float3 c = t - u.curveTables[first + 2].xyz;
    if (c.y < 0.0) return c.x < 0.0 ? v.x : v.y;
    return c.z < 0.0 ? v.z : v.w;
}

// ComputeCos4: four cosines of angles in turns, as a polynomial.
float4 cos4(float4 a) {
    // -19.7392 + 0.4, 64.9394 + 1.0, -85.4568 + 3.125 as the Metal source's float arithmetic folded them (its unsuffixed literals
    // are float; glslang folds in double, which gives -19.3391991 for the first)
    const float4 k = float4(1.0, -19.339201, 65.9393997, -82.3318024);
    a = frac(a) - 0.5;
    const float4 a2 = a * a, a4 = a2 * a2, a6 = a4 * a2;
    return k.x + a2 * k.y + a4 * k.z + a6 * k.w;
}

// ComputeGeomNoise's frequency ratios of the four cosines, the last one the product of the two before it (1.123 * 1.57, 0.9853 * 1.77,
// 1.175 * 1.43) as the Metal source's float arithmetic folded it: its unsuffixed literals are float, glslang folds in double
static const float4 kNoiseXRatios = float4(1, 1.57, 1.123, 1.76311004);
static const float4 kNoiseYRatios = float4(1, 1.77, 0.9853, 1.743981);
static const float4 kNoiseZRatios = float4(1, 1.43, 1.175, 1.68024993);

// ComputeGeomNoise, in object space on the global clock.
void geomNoise(float time, inout float3 pos, inout float4 color) {
    const uint f = u.features.x;
    if (!(f & (kSfxNoiseX | kSfxNoiseY | kSfxNoiseZ))) return;
    float3 delta = 0.0;
    const float3 speed = u.noiseSpeed.xyz * time;
    const float4 sgn = float4(1, -1, 1, -1);
    if (f & kSfxNoiseX) {
        const float4 a = pos.yyzz * u.noiseScale.x * kNoiseXRatios + speed.x * sgn;
        delta.x = dot(cos4(a), u.noiseIntensity.x * float4(1, 0.75, 1, 0.75));
    }
    if (f & kSfxNoiseY) {
        const float4 a = pos.zzxx * u.noiseScale.y * kNoiseYRatios + speed.y * sgn;
        delta.y = dot(cos4(a), u.noiseIntensity.y * float4(1, 0.75, 1, 0.75));
    }
    if (f & kSfxNoiseZ) {
        const float4 a = pos.xxyy * u.noiseScale.z * kNoiseZRatios + speed.z * sgn;
        delta.z = dot(cos4(a), u.noiseIntensity.z * float4(1, 0.75, 1, 0.75));
    }
    delta *= lerp(1.0, color.x, u.noiseScale.w);
    color.xyz = lerp(color.xyz, float3(0.5, 0.5, 0.5), u.noiseScale.w);
    delta = max(delta, u.noiseIntensity.www);
    pos += delta;
}

// VS_ComputeVertexColor
float4 sfxVertexColor(float4 c, float lifetime) {
    const uint f = u.features.x;
    const float opacity = (f & kSfxParticleTime) ? sfxCurve(3, lifetime) : u.curves.y;
    float4 color = scalarSelect((f & kSfxNoVertexRgb) != 0, float4(0.5, 0.5, 0.5, c.w), c);
    color *= 2.0;
    color.w *= opacity;
    if (f & kSfxInstanceColor) color *= u.instanceColor;
    return color;
}

// ComputeSourceUV then mat_UVn: the source is (u, v, 0, 1), or (x, y, z, 1) the object-space
// position for a planar mapper (USE_PLANAR1 / USE_PLANAR2), whose matrix holds the projection.
float2 applyUvMatrix(uint mapper, float2 uv, bool planar, float3 pos) {
    const float4 src = scalarSelect(planar, float4(pos, 1.0), float4(uv, 0.0, 1.0));
    return float2(dot(src, u.uvMat[mapper * 2]), dot(src, u.uvMat[mapper * 2 + 1]));
}

// VS_ComputeTexCoords
float4 sfxTexCoords(float2 uvIn, float3 pos, float lifetime, float globalTime) {
    const uint f = u.features.x;
    const float2 translate = scalarSelect((f & kSfxParticleTime) != 0, float2(sfxCurve(6, lifetime), sfxCurve(9, lifetime)), u.curves.zw);
    if (f & kSfxUvTransform) uvIn = applyUvMatrix(0, uvIn, (f & kSfxPlanar1) != 0, pos);
    float4 t = float4(uvIn + translate, 0.0, 0.0);
    if (f & kSfxAnimatedTexture) {
        const float time = (f & kSfxParticleTime) ? min(lifetime * u.anim.w, 1.0 - u.animLines.z)
                                                  : u.anim.w * (frac(globalTime / u.anim.z) * u.anim.z);  // myPositiveModulo
        t.x = (t.x + floor(time * u.anim.x)) * u.anim.y;
        if (f & kSfxAnimatedLines) {
            const float y = 1.0 - t.y;
            t.y = 1.0 - (y + floor(time * u.animLines.x)) * u.animLines.y;
            if (f & kSfxAnimatedBlend) {
                t.z = 1.0 - (y + floor((time + u.animLines.z) * u.animLines.x)) * u.animLines.y;
                t.w = frac(time * u.anim.x);
            }
        } else if (f & kSfxAnimatedBlend) {
            t.z = t.x + u.anim.y;
            t.w = frac(time * u.anim.x);
        }
    }
    return t;
}

// FW_vs_Main's body, for both geometry kinds (and the part of it that GM_vs_Main and
// BackBufferCopy_vs_Main have).
SfxVertexOut sfxVertex(SfxVertexIn input) {
    const uint f = u.features.x;
    const float globalTime = frame.time.x;
    float3 pos = input.position;
    float4 color1 = scalarSelect(u.features.z != 0, input.color, float4(0.5, 0.5, 0.5, 0.5));
    geomNoise(globalTime, pos, color1);
    const float4 world = mul(u.model, float4(pos, 1.0));
    SfxVertexOut result;
    result.position = mul(u.modelViewProj, float4(pos, 1.0));
    result.worldPos = world.xyz;
    // f4_ProjToTex without D3D9's half-texel offset
    result.screenPos = float4(result.position.x * 0.5 + result.position.w * 0.5,
                              result.position.y * -0.5 + result.position.w * 0.5, result.position.z, result.position.w);
    result.color = sfxVertexColor(color1, input.lifetime);
    const float2 uvSrc = scalarSelect((f & kSfxUv2Details) != 0, input.uv1, input.uv0);
    result.texcoords = sfxTexCoords(uvSrc, pos, input.lifetime, globalTime);
    result.threshold = (f & kSfxParticleTime) ? sfxCurve(0, input.lifetime) : u.curves.x;

    // The vertex tangent, even for a planar mapper 0 with a normal map: ComputeSourceUV1AndTangent
    // writes VS_UVConst.f4_Tangent (the gizmo's first column, 0x5A4BC0) into the tangent, but
    // VS_ComputeTexCoords gets BO_vs_Input by value, so the write never leaves it (no shipped
    // planar mapper 0 has a normal map, and the PC cache has no such variant).
    const float3 n = normalize(mul(u.model, float4(input.normal, 0.0)).xyz);
    result.normal = n;
    float3 t = mul(u.model, float4(input.tangent.xyz, 0.0)).xyz;
    t = scalarSelect(length(t) > 0.0, normalize(t), float3(1, 0, 0));
    result.tangent = t;
    result.binormal = normalize(cross(t, n) * input.tangent.w);
    const float3 viewDir = world.xyz - frame.cameraPos.xyz;

    // ComputeAccumulateLighting / ComputeAccumulateLightingWithoutNrm (sprites without normal)
    result.vtxLighting = 0.0;
    result.lightDir = scalarSelect((f & kSfxSpriteNoNormal) != 0, float3(0, 0, 0.0001), n * 0.0001);
    if (f & (kSfxDiffuseLighting | kSfxSpecularLighting)) {
        accumulateLighting(u.lights, u.lightCounts.x, u.lightCounts.y, world.xyz, n, !(f & kSfxSpriteNoNormal),
                           result.vtxLighting, result.lightDir);
        if (f & kSfxLightingToAlpha) result.color.a *= dot(result.vtxLighting, float3(1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0));
    }

    // computeRefractionVS: the refraction UVs come from the untransformed UVs (or, with
    // USE_PLANAR2, the position, for both refraction mappers).
    if (f & kSfxUvTransform) {
        result.refractUv.xy = applyUvMatrix(1, uvSrc, (f & kSfxPlanar2) != 0, pos);
        result.refractUv.zw = scalarSelect((f & kSfxRefraction2) != 0, applyUvMatrix(2, uvSrc, (f & kSfxPlanar2) != 0, pos), float2(0.0, 0.0));
    } else {
        result.refractUv = float4(uvSrc, uvSrc);
    }

    if (f & kSfxNearFade) result.color.a *= saturate(result.position.w * u.fades.x);
    if (f & kSfxAngularFade) result.color.a *= saturate(abs(dot(normalize(viewDir), n) * u.fades.y));

    // ComputeEnvLighting, x MAX_RGB10A2_RANGE
    result.envAtt = 0.0;
    if (f & kSfxBoxEnv) {
        if (u.lightCounts.z) result.envAtt.x = envAttenuation(lights[u.lightCounts.z - 1], world.xyz);
        if (u.lightCounts.w) result.envAtt.y = envAttenuation(lights[u.lightCounts.w - 1], world.xyz);
        result.envAtt *= kMaxRgb10a2Range;
    }
    return result;
}

// FW_vs_Main for meshes.
SfxVertexOut FW_vs_Main(VertexIn input) {
    SfxVertexIn v;
    v.position = input.position;
    v.normal = input.normal;
    v.tangent = input.tangent;
    v.uv0 = input.uv0;
    v.uv1 = input.uv1;
    v.color = input.color;
    v.lifetime = 0.0;  // meshes have no particle age in NORMAL.w
    return sfxVertex(v);
}

// FW_vs_Main with USE_GEOM1, for the skinned meshes of run-time objects (a material animation
// instance's layers on a zombie's outfit, Render/Metal/VisualItems.mm): the position, normal and
// tangent through the blend of the vertex's bones (include/OpGeom.hlsli), then FW_vs_Main as it is. The PC
// cache's skinned forward variants do the same (e.g. VS key 0x01240200014800AE, the putrefaction's
// define set: OpGeomPos on the decompressed position, then VS_Object_param; 0x01240200020860AE, lit:
// the skinned normal normalised, then through the world matrix and normalised again).
SfxVertexOut FW_vs_Main_Skinning(SkinnedVertexIn input) {
    float4 skin[3];
    skinningMat(input.geom0, input.geom1, skin);
    SfxVertexIn v;
    v.position = opGeomPos(input.position, skin);
    v.normal = opGeomDirection(input.normal, skin);
    v.tangent = float4(opGeomDirection(input.tangent.xyz, skin), input.tangent.w);
    v.uv0 = input.uv0;
    v.uv1 = input.uv1;
    v.color = input.color;
    v.lifetime = 0.0;
    return sfxVertex(v);
}

// FW_vs_Main for the particles: the quads the CPU builds each frame (Particles/ParticleSystem.cpp), shaded
// like any SplashRabbids draw with the particle's normalised age in NORMAL.w for
// USE_PARTICLE_TIME (BO_vs_Input.f4_Normal). Positions are already in the world (SfxUniforms.model
// is the identity).
struct ParticleVertexIn {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float2 uv : TEXCOORD0;
    [[vk::location(2)]] float3 normal : NORMAL;
    [[vk::location(3)]] float life : TEXCOORD1;
    [[vk::location(4)]] float4 color : COLOR0;  // bytes, normalised
};

SfxVertexOut FW_vs_Main_Particle(ParticleVertexIn input) {
    SfxVertexIn v;
    v.position = input.position;
    v.normal = input.normal;
    v.tangent = float4(1.0, 0.0, 0.0, 1.0);
    v.uv0 = input.uv;
    v.uv1 = input.uv;
    v.color = input.color;
    v.lifetime = input.life;
    return sfxVertex(v);
}

// The textures (the slots of the draw's setup) and its two samplers
Texture2D<float4> diffuseTex : SHADER_TEXTURE(0);
Texture2D<float4> normalMapTex : SHADER_TEXTURE(1);
Texture2D<float4> encodedTex : SHADER_TEXTURE(2);
Texture2D<float4> refract1Tex : SHADER_TEXTURE(3);
Texture2D<float4> refract2Tex : SHADER_TEXTURE(4);
Texture2D<float4> copyTex : SHADER_TEXTURE(5);  // samp_BackBufferCopy: the copy target (or the scene, for tech_BackBufferCopy)
Texture2D<float4> lightmapTex : SHADER_TEXTURE(6);
Texture2D<float> sceneDepth : SHADER_TEXTURE(7);
TextureCube<float4> env0Tex : SHADER_TEXTURE(8);
TextureCube<float4> env1Tex : SHADER_TEXTURE(9);
Texture2D<float4> smogBufferTex : SHADER_TEXTURE(12);  // samp_SmogBuffer
SamplerState samp : SHADER_SAMPLER(0);
SamplerState copySamp : SHADER_SAMPLER(1);

// PS_ComputeAlbedo
float4 sfxAlbedo(SfxVertexOut input) {
    const uint f = u.features.x;
    float4 tex = diffuseTex.Sample(samp, input.texcoords.xy);
    if (f & kSfxAnimatedBlend) {
        const float2 uv2 = scalarSelect((f & kSfxAnimatedLines) != 0, float2(input.texcoords.x + u.params[1].x, input.texcoords.z),
                                        input.texcoords.zy);
        tex = lerp(tex, diffuseTex.Sample(samp, uv2), input.texcoords.w);
    }
    const float4 c = input.color * tex;
    if ((f & kSfxAlphaTest) && c.a - input.threshold < 0.0) discard;
    return c * u.color;
}

// GetBumpNormal (the normal map follows the diffuse UVs, animation included)
float3 sfxBumpNormal(SfxVertexOut input, out float3 mapped) {
    const uint f = u.features.x;
    float4 tex = normalMapTex.Sample(samp, input.texcoords.xy);
    if (f & kSfxAnimatedBlend) {
        const float2 uv2 = scalarSelect((f & kSfxAnimatedLines) != 0, float2(input.texcoords.x + u.params[1].x, input.texcoords.z),
                                        input.texcoords.zy);
        tex = lerp(tex, normalMapTex.Sample(samp, uv2), input.texcoords.w);
    }
    float3 m;
    if (f & kSfxBc5) {
        m.xy = tex.xy * 2.0 - 1.0;
        m.z = sqrt(max(1.0 + dot(m.xy, -m.xy), 0.0));
    } else {
        m = tex.xyz * 2.0 - 1.0;
    }
    mapped = m;
    return normalize(m.x * input.tangent + m.y * input.binormal + m.z * input.normal);
}

// GetPrecompLightingAndShadow for SfxMat: the lightmap is sampled at the diffuse UVs (the
// shader passes f4_TexCoords01; known-bugs.md), with the lightmap's own clamped sampler
// (kLightmapSampler, lighting/precompLighting.hlsli), SH on the world normal otherwise. Real units.
float3 sfxPrecomp(float2 uv, float3 n, float selfIllum) {
    float3 precomp = 0.0;
    if (u.lmScale.w > 0.0) {
        precomp = lightmapTex.Sample(kLightmapSampler, uv).rgb * u.lmScale.rgb + u.lmOffset.rgb;
    } else {
        if (u.features.y) precomp = saturate(u.sh[0].rgb + n.x * u.sh[1].rgb + n.y * u.sh[2].rgb + n.z * u.sh[3].rgb);
        precomp += frame.ambient.rgb / kMaxRgb10a2Range;
    }
    return (precomp + selfIllum) * kMaxRgb10a2Range;
}

// computeRefractColorPS: the scene behind, shifted by the refraction layers where the shifted
// lookup stays inside the copied region (alpha 1).
float3 sfxRefractColor(SfxVertexOut input, float alpha, float2 screenUv) {
    const uint f = u.features.x;
    float4 r = refract1Tex.Sample(samp, input.refractUv.xy);
    if (f & kSfxRefraction2) r = lerp(r, refract2Tex.Sample(samp, input.refractUv.zw), u.refractParam.x);
    r.xy = r.xy * 2.0 - 1.0;
    if (f & kSfxRefractionMask) r.a *= alpha;
    // The Metal source adds `shift` as a statement of its own; here the lookup's add fuses with this product (glslang
    // substitutes a local into its use, and nothing stops the GPU compiler from fusing it): a last bit of the UV
    // (shader-rewrite.md, Result of step 5)
    const float2 shift = r.xy * r.a * u.refractParam.y;

    const float4 base = copyTex.Sample(copySamp, screenUv);
    float4 shifted = copyTex.Sample(copySamp, screenUv + shift);
    shifted.w = shifted.w >= 1.0 ? 1.0 : 0.0;
    return lerp(base.xyz, shifted.xyz, shifted.w);
}

// What the RGB10A2 target can hold: 0..4 in real units, alpha 0..1.
float4 packedRange(float4 c) {
    return float4(clamp(c.rgb, 0.0, kMaxRgb10a2Range), saturate(c.a));
}

// FW_ps_Main
float4 FW_ps_Main(SfxVertexOut input) : SV_Target0 {
    if (input.worldPos.z > frame.debug.x) discard;
    const uint f = u.features.x;
    float4 color = sfxAlbedo(input);
    const float2 screenUv = input.screenPos.xy / input.screenPos.w;
    const float z = input.screenPos.w;

    float specIntensity = u.params[0].x, specPower = u.params[0].y, cubeBlur = u.params[0].z;
    const float cubeIntensity = u.params[0].w;
    if (f & kSfxEncoded) {
        const float4 e = encodedTex.Sample(samp, input.texcoords.xy);
        specIntensity = e.x;
        specPower = e.y;
        cubeBlur = e.z;
    }
    const float selfIllum = u.params[1].z;

    if (f & (kSfxDiffuseLighting | kSfxSpecularLighting)) {
        float3 mapped = float3(0, 0, 1);
        float3 n = input.normal;
        if (f & kSfxBump) n = sfxBumpNormal(input, mapped);
        n = normalize(n);
        const float3 vertexLighting = input.vtxLighting;
        const float3 lightDir = normalize(input.lightDir);
        float3 pixelLighting = sfxPrecomp(input.texcoords.xy, n, selfIllum);
        float3 specLight = 0.0;
        if (f & kSfxSpriteHalfNormal) {
            if (f & kSfxDiffuseLighting) pixelLighting += vertexLighting;
        } else {
            if (f & kSfxDiffuseLighting) pixelLighting += dot(n, lightDir) * vertexLighting;
            if (f & kSfxSpecularLighting) {
                const float3 r = reflect(normalize(input.worldPos - frame.cameraPos.xyz), n);
                specLight = pow(saturate(dot(lightDir, r)), specPower) * vertexLighting;
                if (f & kSfxBoxEnv) {
                    specLight += env0Tex.SampleLevel(samp, r, cubeBlur * 4.0).rgb * input.envAtt.x * cubeIntensity;
                    specLight += env1Tex.SampleLevel(samp, r, cubeBlur * 4.0).rgb * input.envAtt.y * cubeIntensity;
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
    const float3 fogColor = scalarSelect((f & kSfxFogToBlack) != 0, float3(0.0, 0.0, 0.0), frame.worldFog.rgb);
    if ((f & kSfxFog) && frame.worldFogRange.y > 0.0) {
        color.rgb = lerp(fogColor, color.rgb, fogTransmission(z));
    }
    if (u.features.w & kSfxSmog) {
        color.rgb = applySmog(color.rgb, fogColor, z, uint2(input.position.xy), smogBufferTex);
    }

    if (f & kSfxDepthTransparency) {
        // GBufferZRead: the opaque scene's view depth (10000 where there's no geometry), against the
        // un-divided clip z
        const uint2 px = uint2(input.position.xy);
        const float d = sceneDepth.Load(int3(px, 0));
        const float opaque = d < 1.0 ? linearZ(d) : kBackgroundDepth;
        color.a *= saturate((opaque - input.screenPos.z) * u.params[1].w);
    }

    if (f & kSfxRefraction1) {
        const float3 base = sfxRefractColor(input, color.a, screenUv);
        color.rgb = scalarSelect((f & kSfxRefractionAddAlpha) != 0, base + color.rgb * color.a, lerp(base, color.rgb, color.a));
    }
    return packedRange(color);
}

// FW_ps_OnlyRefract: the refracted scene only, alpha 1.
float4 FW_ps_OnlyRefract(SfxVertexOut input) : SV_Target0 {
    if (input.worldPos.z > frame.debug.x) discard;
    const float4 color = sfxAlbedo(input);
    const float2 screenUv = input.screenPos.xy / input.screenPos.w;
    return packedRange(float4(sfxRefractColor(input, color.a, screenUv), 1.0));
}

// BackBufferCopy_ps_Main: the scene under the object, alpha 1, into the copy target.
float4 BackBufferCopy_ps_Main(SfxVertexOut input) : SV_Target0 {
    return float4(copyTex.Sample(copySamp, input.screenPos.xy / input.screenPos.w).rgb, 1.0);
}

// GM_ps_Main (blend mode 0): the usual G-buffer write, like basic.fx's (albedo / 2, dynamic).
GBufferOut GM_ps_Main(SfxVertexOut input) {
    if (input.worldPos.z > frame.debug.x) discard;
    const uint f = u.features.x;
    float3 mapped = float3(0, 0, 1);
    float3 n;
    if (f & kSfxBump) n = sfxBumpNormal(input, mapped);
    else n = normalize(input.normal);
    const float4 albedo = sfxAlbedo(input);
    float4 spec = float4(u.params[0].xyz, u.params[0].w);  // intensity, power / 100, cube blur, cube intensity
    if (f & kSfxEncoded) spec.xyz = encodedTex.Sample(samp, input.texcoords.xy).xyz;
    GBufferOut result;
    result.albedo = float4(albedo.rgb / kBiasAlbedoFactor, 1.0);  // gbuffer.dynamic = 1
    result.normal = float4(n, 0.0);
    result.precomp = float4(sfxPrecomp(input.texcoords.xy, n, u.params[1].z), 1.0);
    result.lightParams = float4(spec.x, spec.y, spec.w, spec.z);
    return result;
}

// Spot shadow maps (0x5A6580 -> 0x5A8A00), ZOnly_vs_Main / ZOnly_ps_Main. A G-buffer layer with
// alpha test or vertex noise (pass mask 0x10000000, 0x5034B0) draws with its own shader, tech_ZOnly
// with SHADOW_MAP (PC cache: VS ...030008 / ...070008, PS 0x108 / 0x8): the noise moves the
// vertices as in the scene, the UVs take only the curves' scroll, and the alpha test clips diffuse
// alpha x vertex alpha x 2 x opacity against the threshold. Any other alpha-tested SplashRabbids
// caster (a forward layer) draws with shadowMap.fx tech_ShadowMapDB and USE_MASK (+
// USE_UV_TRANSFORM with the layer's UV transform): the diffuse alpha alone against the threshold
// (0x500D50, 0x5AFAF0: PS c0.x); mode 1 here stands in for it, as it needs the layer's constants.
// Both move the casters away from the light like lighting/shadowMap.hlsl.
struct SfxShadowUniforms {
    float4x4 lightViewProj;
    float4 light;   // xyz: the light's position, w: how far casters move away from it, relative
    uint4 mode;     // x: 0 the layer's own shader, 1 tech_ShadowMapDB; y: 1 = alpha test
    float4 time;    // x: the global clock (Trans_VS_Global.f4_Ambient.w), for the noise
    float4 ortho;   // the sun's cascades: xyz the light's direction, w: 1 = ortho (lighting/shadowMap.hlsl)
    float4 cameraZ; // the player's camera view-depth row
    float4 bias;    // x the least push, w per metre of view depth
};

// The spot shadow draws' constants (buffer 1, where the other draws have the frame's)
ConstantBuffer<SfxShadowUniforms> shadowUniforms : SHADER_CBUFFER(1);

// Not invariant, as the Metal source's was: a shadow map is its own depth (noinvariant in Shaders.cmake).
struct SfxShadowOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float alpha : TEXCOORD1;
    float threshold : TEXCOORD2;
};

SfxShadowOut ZOnly_vs_Main(VertexIn input) {
    const bool own = shadowUniforms.mode.x == 0;
    float3 pos = input.position;
    float4 color = scalarSelect(u.features.z != 0, input.color, float4(0.5, 0.5, 0.5, 0.5));
    if (own) geomNoise(shadowUniforms.time.x, pos, color);
    float3 world = mul(u.model, float4(pos, 1.0)).xyz;
    if (shadowUniforms.ortho.w != 0.0) {
        world += shadowUniforms.ortho.xyz *
                 max(shadowUniforms.bias.x, abs(dot(world, shadowUniforms.cameraZ.xyz) + shadowUniforms.cameraZ.w) * shadowUniforms.bias.w);
    } else {
        world += (world - shadowUniforms.light.xyz) * shadowUniforms.light.w;
    }
    SfxShadowOut result;
    result.position = mul(shadowUniforms.lightViewProj, float4(world, 1.0));
    if (own) {
        result.uv = input.uv0 + u.curves.zw;
        result.alpha = color.w * 2.0 * u.curves.y;
    } else {
        result.uv = scalarSelect((u.features.x & kSfxUvTransform) != 0, applyUvMatrix(0, input.uv0, false, pos), input.uv0);
        result.alpha = 1.0;
    }
    result.threshold = u.curves.x;
    return result;
}

void ZOnly_ps_Main(SfxShadowOut input) {
    if (shadowUniforms.mode.y != 0 && diffuseTex.Sample(samp, input.uv).a * input.alpha < input.threshold) discard;
}
