// SplashRabbids pixel stages and the mesh vertex stage, after rabbids/SfxMat.fx (see
// include/sfxMat.h).

#include "include/gbuffer.h"
#include "include/sfxMat.h"

vertex SfxVertexOut vs_sfx(VertexIn in [[stage_in]],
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
// shader passes f4_TexCoords01; known-bugs.md), SH on the world normal otherwise. Real units.
static float3 sfxPrecomp(constant SfxUniforms& u, constant FrameUniforms& frame, float2 uv, float3 n, float selfIllum,
                         texture2d<float> lightmap, sampler s) {
    float3 precomp = 0.0;
    if (u.lmScale.w > 0.0) {
        precomp = lightmap.sample(s, uv).rgb * u.lmScale.rgb + u.lmOffset.rgb;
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
fragment float4 fs_sfx_forward(SfxVertexOut in [[stage_in]],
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
        float3 pixelLighting = sfxPrecomp(u, frame, in.texcoords.xy, n, selfIllum, lightmap, s);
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

    // ComputeForwardFogAndSmog (fog only; smog volumes aren't drawn)
    // The blend state's fog mode picks the fog colour (0x5AFA10): black for the additive states
    if ((f & kSfxFog) && frame.worldFogRange.y > 0.0) {
        const float3 fogColor = (f & kSfxFogToBlack) ? float3(0.0) : frame.worldFog.rgb;
        color.rgb = mix(fogColor, color.rgb, fogTransmission(frame, z));
    }

    if (f & kSfxDepthTransparency) {
        // GBufferZRead: the opaque scene's view depth (10000 where there's no geometry), against the
        // un-divided clip z
        uint2 px = uint2(in.position.xy);
        float d = sceneDepth.read(px);
        float opaque = kBackgroundDepth;
        if (d < 1.0) {
            float2 ndc = float2(screenUv.x * 2.0 - 1.0, 1.0 - screenUv.y * 2.0);
            float4 wp = frame.invViewProj * float4(ndc, d, 1.0);
            opaque = dot(wp.xyz / wp.w - frame.cameraPos.xyz, frame.cameraForward.xyz);
        }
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
fragment float4 fs_sfx_only_refract(SfxVertexOut in [[stage_in]],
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
fragment float4 fs_sfx_copy(SfxVertexOut in [[stage_in]],
                            texture2d<float> scene [[texture(5)]],
                            sampler copySampler [[sampler(1)]]) {
    return float4(scene.sample(copySampler, in.screenPos.xy / in.screenPos.w).rgb, 1.0);
}

// GM_ps_Main (blend mode 0): the usual G-buffer write, like basic.fx's (albedo / 2, dynamic).
fragment GBufferOut fs_sfx_gbuffer(SfxVertexOut in [[stage_in]],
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
    out.precomp = float4(sfxPrecomp(u, frame, in.texcoords.xy, n, u.params[1].z, lightmap, s), 1.0);
    out.lightParams = float4(spec.x, spec.y, spec.w, spec.z);
    return out;
}

// Spot shadow maps (0x5A6580 -> 0x5A8A00). A G-buffer layer with alpha test or vertex noise (pass
// mask 0x10000000, 0x5034B0) draws with its own shader, tech_ZOnly with SHADOW_MAP (PC cache: VS
// ...030008 / ...070008, PS 0x108 / 0x8): the noise moves the vertices as in the scene, the UVs take
// only the curves' scroll, and the alpha test clips diffuse alpha x vertex alpha x 2 x opacity
// against the threshold. Any other alpha-tested SplashRabbids caster (a forward layer) draws with
// shadowMap.fx tech_ShadowMapDB and USE_MASK (+ USE_UV_TRANSFORM with the layer's UV transform):
// the diffuse alpha alone against the threshold (0x500D50, 0x5AFAF0: PS c0.x). Both move the
// casters away from the light like shadowMap.metal.
struct SfxShadowUniforms {
    float4x4 lightViewProj;
    float4 light;   // xyz: the light's position, w: how far casters move away from it, relative
    uint4 mode;     // x: 0 the layer's own shader, 1 tech_ShadowMapDB; y: 1 = alpha test
    float4 time;    // x: the global clock (Trans_VS_Global.f4_Ambient.w), for the noise
};

struct SfxShadowOut {
    float4 position [[position]];
    float2 uv;
    float alpha;
    float threshold;
};

vertex SfxShadowOut vs_sfx_shadow(VertexIn in [[stage_in]],
                                  constant SfxShadowUniforms& s [[buffer(1)]],
                                  constant SfxUniforms& u [[buffer(2)]]) {
    const bool own = s.mode.x == 0;
    float3 pos = in.position;
    float4 color = u.features.z ? in.color : float4(0.5);
    if (own) geomNoise(u, s.time.x, pos, color);
    float3 world = (u.model * float4(pos, 1.0)).xyz;
    world += (world - s.light.xyz) * s.light.w;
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

fragment void fs_sfx_shadow(SfxShadowOut in [[stage_in]],
                            constant SfxShadowUniforms& s [[buffer(1)]],
                            texture2d<float> diffuse [[texture(0)]],
                            sampler samp [[sampler(0)]]) {
    if (s.mode.y != 0 && diffuse.sample(samp, in.uv).a * in.alpha < in.threshold) discard_fragment();
}
