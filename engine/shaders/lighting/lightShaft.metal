// Volumetric light shafts, after lighting/lightShaft.fx (the NO_SHAPE, NO_MODUL variant: no
// shipped shaft light has textures). A spot light with flags 0x240 (shadows and shaft) and a
// shadow map draws K3D_ShaftVisual (0x4C6190): 20 + 20 planes through its apex and 40 cross
// sections, scaled over its cone (0x5063D0). Each slice adds its colour where the shadow map
// lets the light through, screen-blended into a quarter-size target (0x4C8510); the target is
// blurred (0x4C80D0) and screen-blended onto the scene after the transparent draws (0x4C7FA0).

#include "include/common.h"

struct ShaftUniforms {
    float4x4 world;      // slice mesh -> world
    float4x4 lightProj;  // world -> the light's shadow map
    float4 lightPos;     // f4_WorldLightPosDir: the spot's position
    float4 distFade;     // -1 / (far' - near), far' / (far' - near)
    float4 color;        // PS f4_Color: colour x luminance x |multiplier| x fade x intensity x 0.05
    uint4 misc;          // x: shadow map slice
};

struct ShaftIn {
    float3 position [[attribute(0)]];
    float3 normal [[attribute(1)]];
};

struct ShaftOut {
    float4 position [[position]];
    float4 lightClip;
    float att;
};

// VS: the slice's facing (|N . V|) times the light's distance attenuation.
vertex ShaftOut vs_shaft(ShaftIn in [[stage_in]],
                         constant FrameUniforms& frame [[buffer(1)]],
                         constant ShaftUniforms& u [[buffer(2)]]) {
    const float4 world = u.world * float4(in.position, 1.0);
    ShaftOut out;
    out.position = frame.viewProj * world;
    out.lightClip = u.lightProj * world;
    // The normals go through the inverse transpose (mat_WIT: 0x4C8510 inverts the world matrix
    // with 0xB69630). The mesh is scaled unevenly (wider along the axis than across), and with
    // orthogonal axes M^-T n = M (n / |column|^2).
    const float3 s2 = float3(length_squared(u.world[0].xyz), length_squared(u.world[1].xyz), length_squared(u.world[2].xyz));
    const float3 n = normalize((u.world * float4(in.normal / s2, 0.0)).xyz);
    out.att = abs(dot(n, normalize(frame.cameraPos.xyz - world.xyz)));
    out.att *= saturate(distance(world.xyz, u.lightPos.xyz) * u.distFade.x + u.distFade.y);
    return out;
}

// PS: shadow x attenuation x colour, behind nothing opaque (the reduced depth buffer of
// 0x4C82F0: one full-size depth sample per quarter-size pixel).
fragment float4 fs_shaft(ShaftOut in [[stage_in]],
                         constant ShaftUniforms& u [[buffer(2)]],
                         depth2d<float> sceneDepth [[texture(0)]],
                         depth2d_array<float> shadowMaps [[texture(1)]],
                         sampler shadowSampler [[sampler(0)]]) {
    const uint2 size = uint2(sceneDepth.get_width(), sceneDepth.get_height());
    const uint2 px = min(uint2(in.position.xy) * 4 + 2, size - 1);
    if (in.position.z > sceneDepth.read(px)) discard_fragment();
    float shadow = 1.0;
    if (in.lightClip.w > 0.0) {
        const float3 ndc = in.lightClip.xyz / in.lightClip.w;
        const float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
        if (all(uv >= 0.0) && all(uv <= 1.0)) shadow = shadowMaps.sample_compare(shadowSampler, uv, u.misc.x, ndc.z - 0.0005);
    }
    return shadow * in.att * u.color;
}

// The blur (0x4C80D0): the mean of 3 taps at 0 and +-1.5 texels, horizontally then vertically.
fragment float4 fs_shaft_blur(QuadOut in [[stage_in]],
                              constant float2& step [[buffer(0)]],
                              texture2d<float> shaft [[texture(0)]],
                              sampler s [[sampler(0)]]) {
    return (shaft.sample(s, in.uv - step) + shaft.sample(s, in.uv) + shaft.sample(s, in.uv + step)) / 3.0;
}

// The composite, the last transparent draw: the shaft buffer x 0.25 screen-blended onto the packed
// scene (blend 0x10: INVDESTCOLOR / ONE), i.e. in real units scene + shaft x (1 - scene / 4).
fragment float4 fs_shaft_composite(QuadOut in [[stage_in]],
                                   float4 scene [[color(0)]],
                                   texture2d<float> shaft [[texture(0)]],
                                   sampler s [[sampler(0)]]) {
    const float3 add = shaft.sample(s, in.uv).rgb;
    return float4(scene.rgb + add * (1.0 - scene.rgb / kMaxRgb10a2Range), scene.a);
}
