// Deferred lighting, after lighting/deferredLight.fx.
//
// The game draws one quad per light into a light buffer that the G-buffer pass seeded with
// the precomputed lighting; this pass does the same sum in one full-screen draw:
//     albedo * precomp + sum over lights of (diffuse attenuation * light colour * albedo)
// Lights with the "dynamic only" flag skip lightmapped pixels, like the game's
// EXCLUDE_LIGHTMAPPED_OBJECTS stencil pass. Each pixel only visits the lights that reach its
// 16x16 tile (zd/lighting/lightCulling.metal), in the same order; the view's sun (sunLight), a
// full-screen quad, reaches every pixel. Specular is Phong on the reflected view vector,
// with intensity and power from the G-buffer (UV1 params map).

#include "include/CommonReg.h"
#include "include/ReadGBuffer.h"
#include "include/Shadows.h"
#include "postprocess/hdr.h"

constant uint kMaxEnvMaps = 10;  // environment lights drawn per frame (the list 0x4B1980 builds)

// computeNormalAttenuation with DISABLE_NORMAL_ATTENUATION / NORMAL_ATTENUATION_INTENSITY
// picked the way the engine picks them (0x4AFD20): <= 0 disables, (0, 1) lerps.
static float normalAttenuation(float3 n, float3 l, float factor) {
    if (factor <= 0.0) return 1.0;
    float att = saturate(dot(n, l));
    return factor < 1.0 ? mix(1.0, att, factor) : att;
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

// ambientOcclusion.fx ps_Main_AmbientApply (tech_AmbientApply, 0x51A570; PC cache file 9,
// technique 8): the light buffer is multiplied by (1 - o)^2 x contrast + (1 - contrast). The
// game draws it after the albedo x precomputed lighting and the environment lights and before
// the other lights (0x4AEF60: 0x4AF3F9, ahead of the light loop at 0x4AF46F).
static float ambientApply(float occlusion, float contrast) {
    const float clear = 1.0 - occlusion;
    return clear * clear * contrast + (1.0 - contrast);
}

// The view's sun (0x4AEF60 draws a type-9 light only when it's the view's, DAT_00D93F54 +0x2E90,
// with 0x4B0330): PS_Sun (c0, c1) and how its quad is drawn.
struct SunLightConsts {
    float4 dir;    // f4_SunDir: the light's Y axis (render light +0x30), here in world space; w: 1 = drawn
    float4 color;  // f4_Color: colour x |multiplier| (x the world light factor with flag 8)
    uint4 flags;   // x: the light's flags (+0xA4); y: 1 = the stencil quad (0x4B0710): only pixels facing it;
                   // z: 1 = LIGHT_EMIT_SHADOWS (the shadow mask); w: 1 = subtractive (blend 6)
};

// ps_Main_SunLight2D (tech_SunLight2D; PC cache file 10, technique 3: USE_DIFFUSE, USE_SPECULAR
// and USE_SELFILLUM by the light's flags, LIGHT_EMIT_SHADOWS with its shadow): N.L diffuse and the
// reflected view vector's specular, without distance, cone or normal attenuation, times the
// shadow mask (samp_ShadowAttenuation, the view's RenderTargetID_DS2LightingShadow). With the
// stencil quad (0x4B0710: no +0x3E0 and the light's view-space z below -0.7071, i.e. the camera
// looks towards it) only the pixels tech_SunStencil kept (clip(N.-L)) are lit.
static float3 sunLight(constant SunLightConsts& sun, float3 n, float3 reflected, float3 albedo, float specIntensity,
                       float specPower, float lightFactor, float shadow) {
    const float3 l = -sun.dir.xyz;
    const float nl = dot(n, l);
    if (sun.flags.y != 0 && nl < 0.0) return 0.0;
    float3 lightColor = sun.color.rgb;
    if (sun.flags.x & kLightScaleByWorldFactor) lightColor *= lightFactor;
    if (sun.flags.z != 0) lightColor *= shadow;
    float3 result = 0.0;
    if (!(sun.flags.x & kLightNoDiffuse)) result += saturate(nl) * lightColor * albedo;
    if (!(sun.flags.x & kLightNoSpecular))
        result += pow(saturate(dot(l, reflected)), max(specPower, 1e-3)) * lightColor * specIntensity;
    return sun.flags.w != 0 ? -result : result;
}

// Every light in one pass: ps_Main_OmniLighting2D and ps_Main_SpotLighting2D (tech_OmniLighting2D,
// tech_SpotLighting2D) with the spots' shadows (include/Shadows.h), and the environment lights'
// ps_Main_BoxEnv, ps_Main_SphericEnv and ps_Main_InfiniEnv (envLight), over tech_MulConst's
// albedo x precomputed lighting (lighting.md). Their vs_Main_Quad is core/utils.metal's vs_Copy.
fragment float4 ps_Main_Lighting2D(QuadOut in [[stage_in]],
                                   constant FrameUniforms& frame [[buffer(1)]],
                                   constant GpuLight* lights [[buffer(3)]],
                                   constant uint* tileMasks [[buffer(4)]],  // cs_cull_lights: per tile, a bit per light
                                   constant SunLightConsts& sun [[buffer(5)]],
                                   texture2d<float> albedoTex [[texture(0)]],
                                   texture2d<float> normalTex [[texture(1)]],
                                   texture2d<float> precompTex [[texture(2)]],
                                   depth2d<float> depthTex [[texture(3)]],
                                   depth2d_array<float> shadowMaps [[texture(4)]],
                                   texture2d<float> lightParamsTex [[texture(5)]],
                                   texture2d<float> occlusionTex [[texture(6)]],  // RenderTargetID_AOResult
                                   texture2d<float> sunShadowMask [[texture(7)]],  // RenderTargetID_DS2LightingShadow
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
    if (debugView == 11) return float4(dynamicPixel ? 1.0 : 0.0, 0.0, 0.0, 1.0);  // USE_SH / dynamic-only light mask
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
    // The AO switch (view +0x2E68, frame.lighting.z): the lights after the apply are summed apart
    const bool ambientOcclusion = frame.lighting.z > 0.0;
    float3 afterAmbient = 0.0;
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
            if (ambientOcclusion) {
                afterAmbient += light.misc.w ? -contribution : contribution;
            } else {
                color += light.misc.w ? -contribution : contribution;
            }
        }
    }
    if (sun.dir.w > 0.0) {  // the view's sun, one of the light list's quads (after the AO apply)
        const float3 s = sunLight(sun, n, reflected, albedo.rgb, specIntensity, specPower, frame.lighting.x,
                                  sun.flags.z != 0 ? sunShadowMask.read(px).r : 1.0);
        if (ambientOcclusion) afterAmbient += s;
        else color += s;
    }
    if (ambientOcclusion) {
        color = color * ambientApply(occlusionTex.sample(clampSampler, in.uv).r, frame.lighting.w) + afterAmbient;
    }
    return float4(max(color, 0.0), 1.0);
}
