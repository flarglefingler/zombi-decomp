// Deferred lighting, after lighting/deferredLight.fx, as lighting/deferredLight.metal has it (read its comments for the
// trace of every term). HLSL spike (README.md): the same sums in the same order.
#include "include/CommonReg.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "include/Shadows.hlsli"
#include "include/hdr.hlsli"

static const uint kMaxEnvMaps = 10;  // environment lights drawn per frame (the list 0x4B1980 builds)

// The view's sun (PS_Sun c0, c1 and how its quad is drawn)
struct SunLightConsts {
    float4 dir;    // f4_SunDir, world space; w: 1 = drawn
    float4 color;  // f4_Color
    uint4 flags;   // x: the light's flags (+0xA4); y: 1 = the stencil quad; z: 1 = LIGHT_EMIT_SHADOWS; w: 1 = subtractive
};

StructuredBuffer<uint> tileMasks : register(t4, space0);  // cs_cull_lights: per tile, a bit per light
ConstantBuffer<SunLightConsts> sun : register(b5, space0);

Texture2D<float4> albedoTex : register(t0, space1);
Texture2D<float4> normalTex : register(t1, space1);
Texture2D<float4> precompTex : register(t2, space1);
Texture2D<float> depthTex : register(t3, space1);
Texture2DArray<float> shadowMaps : register(t4, space1);
Texture2D<float4> lightParamsTex : register(t5, space1);
Texture2D<float4> occlusionTex : register(t6, space1);   // RenderTargetID_AOResult
Texture2D<float4> sunShadowMask : register(t7, space1);  // RenderTargetID_DS2LightingShadow
TextureCube<float4> envMaps[kMaxEnvMaps] : register(t8, space1);

SamplerState linearSampler : register(s0, space2);
SamplerComparisonState shadowSampler : register(s1, space2);
SamplerState clampSampler : register(s2, space2);

// computeNormalAttenuation with DISABLE_NORMAL_ATTENUATION / NORMAL_ATTENUATION_INTENSITY picked the way the engine
// picks them (0x4AFD20): <= 0 disables, (0, 1) lerps.
float normalAttenuation(float3 n, float3 l, float factor) {
    if (factor <= 0.0) return 1.0;
    float att = saturate(dot(n, l));
    return factor < 1.0 ? lerp(1.0, att, factor) : att;
}

// The environment lights, drawn before the others (0x4AEF60): box (6), spheric (7) and infinite (8)
float3 envLight(GpuLight light, float envIntensity, float3 worldPos, float3 n, float3 reflected, float3 albedo,
                float specIntensity, float cubeSpecIntensity, float cubeSpecBlur) {
    if (light.misc.z == 0) return 0.0;  // no map this frame
    float att = envIntensity;
    float3 diffuseDir = n;
    if (light.misc.x == 6) {
        // saturate((far - |d|) / (far - near')) per box axis, the smallest
        float3 d = mul(light.shadowViewProj, float4(worldPos - light.position.xyz, 0.0)).xyz;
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
    const uint map = light.misc.z - 1;
    float3 result = 0.0;
    if (!(light.misc.y & kLightNoDiffuse)) {
        result += envMaps[map].SampleLevel(linearSampler, diffuseDir, 4.0).rgb * att * albedo;
    }
    if (!(light.misc.y & kLightNoSpecular)) {
        result += envMaps[map].SampleLevel(linearSampler, reflected, cubeSpecBlur).rgb * att * cubeSpecIntensity * specIntensity;
    }
    return result * kMaxRgb10a2Range;
}

// ambientOcclusion.fx ps_Main_AmbientApply: the light buffer is multiplied by (1 - o)^2 x contrast + (1 - contrast)
float ambientApply(float occlusion, float contrast) {
    const float clearAmount = 1.0 - occlusion;
    return clearAmount * clearAmount * contrast + (1.0 - contrast);
}

// ps_Main_SunLight2D: N.L diffuse and the reflected view vector's specular, without distance, cone or normal
// attenuation, times the shadow mask
float3 sunLight(float3 n, float3 reflected, float3 albedo, float specIntensity, float specPower, float lightFactor,
                float shadow) {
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

// Every light in one pass (ps_Main_OmniLighting2D, ps_Main_SpotLighting2D with the spots' shadows, and the environment
// lights), over tech_MulConst's albedo x precomputed lighting. The position and uv are what core/utils's vs_Copy
// writes.
float4 ps_Main_Lighting2D(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    uint2 px = uint2(position.xy);
    float depth = depthTex.Load(int3(px, 0));
    if (depth >= 1.0) return float4(frame.fillColor.rgb, 0.0);  // FillHole: the settings' background colour

    float4 albedo = albedoTex.Load(int3(px, 0));
    albedo.rgb *= kBiasAlbedoFactor;
    float3 n = normalize(normalTex.Load(int3(px, 0)).xyz);  // decals blend normals
    float3 precomp = precompTex.Load(int3(px, 0)).rgb;
    float4 lightParams = lightParamsTex.Load(int3(px, 0));
    float specIntensity = lightParams.x;
    float specPower = lightParams.y * kSpecPowerScale;
    float cubeSpecIntensity = lightParams.z;
    float cubeSpecBlur = lightParams.w * 4.0;  // ps_lightParamUnscale.w: the environment maps have 5 mips
    bool dynamicPixel = albedo.a > 0.5;

    float2 ndcXY = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float4 wp = mul(frame.invViewProj, float4(ndcXY, depth, 1.0));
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
    if (debugView == 5)
        return float4(float(frame.counts.x) / 64.0, lights[0].color.g, frac(length(worldPos - lights[0].position.xyz) / 10.0), 1.0);
    float3 color = debugView == 2 ? 0.0 : albedo.rgb * precomp;
    if (debugView == 1) return float4(color, 1.0);
    const uint words = (frame.counts.x + 31) / 32;
    const uint tilesAcross = (uint(frame.viewport.x) + kLightTileSize - 1) / kLightTileSize;
    const uint tileBase = ((px.y / kLightTileSize) * tilesAcross + px.x / kLightTileSize) * words;
    if (debugView == 8) {  // lights per tile: green up to 8, yellow to 16, red to 32
        uint count = 0;
        for (uint w = 0; w < words; w++) count += countbits(tileMasks[tileBase + w]);
        float t = float(count);
        return float4(saturate((t - 8.0) / 8.0), saturate(t / 8.0) * (1.0 - saturate((t - 16.0) / 16.0)), 0.0, 1.0);
    }
    // The AO switch (view +0x2E68, frame.lighting.z): the lights after the apply are summed apart
    const bool ambientOcclusion = frame.lighting.z > 0.0;
    float3 afterAmbient = 0.0;
    for (uint w = 0; w < words; w++) {
        for (uint bits = tileMasks[tileBase + w]; bits != 0;) {
            const uint i = w * 32 + firstbitlow(bits);
            bits &= bits - 1;
            GpuLight light = lights[i];
            if ((light.misc.y & kLightDynamicOnly) && !dynamicPixel) continue;
            if (light.misc.x >= 6 && light.misc.x <= 8) {
                color += envLight(light, frame.lighting.y, worldPos, n, reflected, albedo.rgb, specIntensity,
                                  cubeSpecIntensity, cubeSpecBlur);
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
                    float shadow = spotShadow(light, worldPos, uv, shadowMaps, shadowSampler, clampSampler);
                    float fade = light.color.a;
                    if (light.misc.y & kLightShadowDistAtt) fade *= pow(distAtt, light.direction.w);
                    att *= lerp(1.0, shadow, fade);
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
        const float3 s = sunLight(n, reflected, albedo.rgb, specIntensity, specPower, frame.lighting.x,
                                  sun.flags.z != 0 ? sunShadowMask.Load(int3(px, 0)).r : 1.0);
        if (ambientOcclusion) afterAmbient += s;
        else color += s;
    }
    if (ambientOcclusion) {
        color = color * ambientApply(occlusionTex.Sample(clampSampler, uv).r, frame.lighting.w) + afterAmbient;
    }
    return float4(max(color, 0.0), 1.0);
}
