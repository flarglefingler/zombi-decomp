// Deferred lighting, after lighting/deferredLight.fx.
//
// The game draws one quad per light into a light buffer that the G-buffer pass seeded with
// the precomputed lighting; this pass does the same sum in one full-screen draw:
//     albedo * precomp + sum over lights of (diffuse attenuation * light colour * albedo)
// Lights with the "dynamic only" flag skip lightmapped pixels, like the game's
// EXCLUDE_LIGHTMAPPED_OBJECTS stencil pass. Each pixel only visits the lights that reach its
// 16x16 tile (lighting/lightCulling.metal), in the same order. Specular is Phong on the reflected view vector,
// with intensity and power from the G-buffer (UV1 params map).

#include "include/common.h"

// computeNormalAttenuation with DISABLE_NORMAL_ATTENUATION / NORMAL_ATTENUATION_INTENSITY
// picked the way the engine picks them (0x4AFD20): <= 0 disables, (0, 1) lerps.
static float normalAttenuation(float3 n, float3 l, float factor) {
    if (factor <= 0.0) return 1.0;
    float att = saturate(dot(n, l));
    return factor < 1.0 ? mix(1.0, att, factor) : att;
}

// The in-shader spot shadow (USE_SHADOW_FORWARD, include/Shadows.fxh f4_ComputeLightAmount with
// f_ShadowFilteringMediumDB, as in the PC cache's spot variants): four hardware-compared bilinear taps
// on a 2x2 texel grid shifted by the pixel's parity, f4_ShadowFetchConst = (2/S, 0, -1/S, 0) with S
// the map's size (0x4B39B0), averaged. The reference depth is the lookup's own: no bias in the
// compare. The map sits in the corner of its slice (renderShadowMaps); the taps clamp to it, as the
// original's clamp sampler does on its own texture.
static float shadowTap(depth2d_array<float> shadowMaps, sampler shadowSampler, uint slice, float2 texel,
                       float resolution, float depth) {
    const float2 uv = clamp(texel, 0.5, resolution - 0.5) / float2(shadowMaps.get_width(), shadowMaps.get_height());
    return shadowMaps.sample_compare(shadowSampler, uv, slice, depth);
}

// SHADOW_USE_DIST_ATTENUATION (flag 0x10) also widens the grid with the distance to the light:
// jitter += jitter x f4_LightPos.w (the spot shadow blur, +0x9C) x the lookup's w.
// USE_SHADOW_MASK (flag 0x400 with a first texture, 0x4B5060): the light's projected texture,
// sampled at the lookup's own UV with a bilinear clamp sampler (state 1, stage 9), multiplies the
// shadow by mask.r x 2 (neutral 0.5; PC cache blob 126650: avg x 0.5 x mask x 4 - 1, then the
// lerp by the fade). Only shadowed spots have it: it's part of the shadow term.
static float spotShadow(constant GpuLight& light, float3 worldPos, float2 pixel, depth2d_array<float> shadowMaps,
                        sampler shadowSampler, array<texture2d<float>, kMaxSpotMasks> spotMasks, sampler maskSampler) {
    const float resolution = light.normalAtt.y;
    if (resolution <= 0.0) return 1.0;  // no map this frame (its fade is 0)
    float4 p = light.shadowViewProj * float4(worldPos, 1.0);
    if (p.w <= 0.0) return 1.0;  // behind the light, outside the cone anyway
    const float3 ndc = p.xyz / p.w;
    const float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    const float2 texel = uv * resolution;
    const uint slice = light.misc.z - 1;
    // frac(VPOS * 0.5): D3D9's VPOS is the pixel's integer position
    const float2 f = fract(floor(pixel) * 0.5) * 2.0;
    float4 j = float4(f, f - 1.0);  // f_ComputeJitteringLow, in texels
    if (light.misc.y & kLightShadowDistAtt) j += j * p.w * light.position.w;
    float lit = shadowTap(shadowMaps, shadowSampler, slice, texel + j.zw, resolution, ndc.z);
    lit += shadowTap(shadowMaps, shadowSampler, slice, texel + j.zy, resolution, ndc.z);
    lit += shadowTap(shadowMaps, shadowSampler, slice, texel + j.xw, resolution, ndc.z);
    lit += shadowTap(shadowMaps, shadowSampler, slice, texel + j.xy, resolution, ndc.z);
    lit *= 0.25;
    const uint mask = uint(light.normalAtt.z);
    if (mask != 0) lit *= spotMasks[mask - 1].sample(maskSampler, uv).r * 2.0;
    return lit;
}

// The environment lights, drawn before the others (0x4AEF60): box (6, 0x4B1490), spheric (7,
// 0x4B30E0) and infinite (8, 0x4B1AB0); ps_Main_BoxEnv, ps_Main_SphericEnv and ps_Main_InfiniEnv
// in the PC cache. Each looks a cubemap up along the normal (the diffuse, from the 8x8 level) and
// along the reflected view vector (the specular, at the G-buffer's blur), attenuated by the
// light's volume and the view's intensity (f4_ViewBoxCenter.w / f4_LightInfo.w: the world's
// +0xC0). The box and spheric lights bend the diffuse normal towards their centre by the twist.
// The shaders add the cubemap's values to the packed light buffer as they are (the maps hold
// light-buffer units), hence the scale to real units.
static float3 envLight(constant GpuLight& light, float envIntensity, float3 worldPos, float3 n, float3 reflected, float3 albedo,
                       float specIntensity, float cubeSpecIntensity, float cubeSpecBlur,
                       array<texturecube<float>, kMaxEnvMaps> envMaps, sampler samp) {
    if (light.misc.z == 0) return 0.0;  // no map this frame
    float att = envIntensity;
    float3 diffuseDir = n;
    if (light.misc.x == 6) {
        // saturate((far - |d|) / (far - near')) per box axis, the smallest
        float3 d = (light.shadowViewProj * float4(worldPos - light.position.xyz, 0.0)).xyz;
        float3 a = saturate((light.direction.xyz - abs(d)) / (light.direction.xyz - light.info.xyz));
        att *= min(min(a.x, a.y), a.z);
        diffuseDir = n + normalize(light.position.xyz - worldPos) * -light.normalAtt.x;
    } else if (light.misc.x == 7) {
        // saturate(d² x f4_LightInfo.x + f4_LightInfo.y): 1 inside near, 0 at far
        float3 l = light.position.xyz - worldPos;
        float d2 = dot(l, l);
        att *= saturate(d2 * light.info.x + light.info.y);
        diffuseDir = n + l * rsqrt(max(d2, 1e-12)) * -light.normalAtt.x;
    }
    if (att <= 0.0) return 0.0;
    texturecube<float> env = envMaps[light.misc.z - 1];
    float3 result = 0.0;
    if (!(light.misc.y & kLightNoDiffuse)) {
        result += env.sample(samp, diffuseDir, level(4.0)).rgb * att * albedo;
    }
    if (!(light.misc.y & kLightNoSpecular)) {
        result += env.sample(samp, reflected, level(cubeSpecBlur)).rgb * att * cubeSpecIntensity * specIntensity;
    }
    return result * kMaxRgb10a2Range;
}

fragment float4 fs_lighting(QuadOut in [[stage_in]],
                            constant FrameUniforms& frame [[buffer(1)]],
                            constant GpuLight* lights [[buffer(3)]],
                            constant uint* tileMasks [[buffer(4)]],  // cs_cull_lights: per tile, a bit per light
                            texture2d<float> albedoTex [[texture(0)]],
                            texture2d<float> normalTex [[texture(1)]],
                            texture2d<float> precompTex [[texture(2)]],
                            depth2d<float> depthTex [[texture(3)]],
                            depth2d_array<float> shadowMaps [[texture(4)]],
                            texture2d<float> lightParamsTex [[texture(5)]],
                            texture2d<float> torchCookie [[texture(6)]],
                            array<texturecube<float>, kMaxEnvMaps> envMaps [[texture(8)]],
                            array<texture2d<float>, kMaxSpotMasks> spotMasks [[texture(18)]],
                            sampler linearSampler [[sampler(0)]],
                            sampler shadowSampler [[sampler(1)]],
                            sampler clampSampler [[sampler(2)]]) {
    uint2 px = uint2(in.position.xy);
    float depth = depthTex.read(px);
    if (depth >= 1.0) return float4(frame.fillColor.rgb, 0.0);  // FillHole: the settings' background colour

    float4 albedo = albedoTex.read(px);
    albedo.rgb *= kBiasAlbedoFactor;
    float3 n = normalize(normalTex.read(px).xyz);  // decals blend normals
    float3 precomp = precompTex.read(px).rgb;
    float4 lightParams = lightParamsTex.read(px);
    float specIntensity = lightParams.x;
    float specPower = lightParams.y * kSpecPowerScale;
    float cubeSpecIntensity = lightParams.z;
    float cubeSpecBlur = lightParams.w * 4.0;  // ps_lightParamUnscale.w: the environment maps have 5 mips
    bool dynamicPixel = albedo.a > 0.5;

    float2 ndcXY = float2(in.uv.x * 2.0 - 1.0, 1.0 - in.uv.y * 2.0);
    float4 wp = frame.invViewProj * float4(ndcXY, depth, 1.0);
    float3 worldPos = wp.xyz / wp.w;
    float3 reflected = reflect(normalize(worldPos - frame.cameraPos.xyz), n);

    uint debugView = frame.counts.y;
    if (debugView == 3) return float4(albedo.rgb, 1.0);
    if (debugView == 4) return float4(n * 0.5 + 0.5, 1.0);
    if (debugView == 6) {
        float m = 0.0, a = 0.0;
        for (uint i = 0; i < frame.counts.x; i++) {
            float d = length(lights[i].position.xyz - worldPos);
            m = max(m, saturate(d * lights[i].info.x + lights[i].info.y));
            a = max(a, float(lights[i].misc.y & 0xFF) / 255.0);
        }
        return float4(m, a, 0.0, 1.0);
    }
    if (debugView == 5) return float4(float(frame.counts.x) / 64.0, lights[0].color.g, fract(length(worldPos - lights[0].position.xyz) / 10.0), 1.0);
    float3 color = debugView == 2 ? 0.0 : albedo.rgb * precomp;
    if (debugView == 1) return float4(color, 1.0);
    const uint words = (frame.counts.x + 31) / 32;
    const uint tilesAcross = (uint(frame.viewport.x) + kLightTileSize - 1) / kLightTileSize;
    constant uint* tileMask = tileMasks + ((px.y / kLightTileSize) * tilesAcross + px.x / kLightTileSize) * words;
    if (debugView == 8) {  // lights per tile: green up to 8, yellow to 16, red to 32
        uint n = 0;
        for (uint w = 0; w < words; w++) n += popcount(tileMask[w]);
        float t = float(n);
        return float4(saturate((t - 8.0) / 8.0), saturate(t / 8.0) * (1.0 - saturate((t - 16.0) / 16.0)), 0.0, 1.0);
    }
    for (uint w = 0; w < words; w++) {
        for (uint bits = tileMask[w]; bits != 0;) {
            const uint i = w * 32 + ctz(bits);
            bits &= bits - 1;
            constant GpuLight& light = lights[i];
            if ((light.misc.y & kLightDynamicOnly) && !dynamicPixel) continue;
            if (light.misc.x >= 6 && light.misc.x <= 8) {
                color += envLight(light, frame.lighting.y, worldPos, n, reflected, albedo.rgb, specIntensity, cubeSpecIntensity,
                                  cubeSpecBlur, envMaps, linearSampler);
                continue;
            }
            bool useDiffuse = !(light.misc.y & kLightNoDiffuse);
            bool useSpecular = !(light.misc.y & kLightNoSpecular) && specIntensity > 0.0;
            if (!useDiffuse && !useSpecular) continue;

            float3 l = light.position.xyz - worldPos;
            float dist = length(l);
            l /= max(dist, 1e-5);
            float distAtt = saturate(dist * light.info.x + light.info.y);
            float att = distAtt;
            if (light.misc.x == 4) {
                att *= saturate(dot(l, -light.direction.xyz) * light.info.z + light.info.w);
                if (i + 1 == frame.counts.z && att > 0.0) {
                    // Viewer torch (temporary): its FlashLight_DA cookie, applied like a spot's
                    // shadow mask (mask.r * 2, deferredLight.fx USE_SHADOW_MASK).
                    float4 p = light.shadowViewProj * float4(worldPos, 1.0);
                    float2 uv = p.xy / p.w * float2(0.5, -0.5) + 0.5;
                    att *= torchCookie.sample(linearSampler, uv).r * 2.0;
                }
                if (light.misc.z != 0 && att > 0.0) {
                    float shadow = spotShadow(light, worldPos, in.position.xy, shadowMaps, shadowSampler, spotMasks, clampSampler);
                    float fade = light.color.a;
                    if (light.misc.y & kLightShadowDistAtt) fade *= pow(distAtt, light.direction.w);
                    att *= mix(1.0, shadow, fade);
                }
            }
            if (att <= 0.0) continue;
            // ComputeLightingOutput
            float3 lightColor = att * light.color.rgb;
            if (light.misc.y & kLightScaleByWorldFactor) lightColor *= frame.lighting.x;
            float3 contribution = 0.0;
            if (useDiffuse) contribution += normalAttenuation(n, l, light.normalAtt.x) * lightColor * albedo.rgb;
            if (useSpecular) {
                float spec = pow(saturate(dot(l, reflected)), max(specPower, 1e-3));
                contribution += spec * lightColor * specIntensity;
            }
            color += light.misc.w ? -contribution : contribution;
        }
    }
    return float4(max(color, 0.0), 1.0);
}
