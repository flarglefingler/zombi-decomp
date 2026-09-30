// Volumetric light shafts, after lighting/lightShaft.fx: the NO_SHAPE, NO_MODUL variant (PC cache
// blobs 57570 / 58546), the shape one (1323118), the modulation one (845070 / 847714) and both
// (474970 / 474366). A spot light with flags 0x240 (shadows and shaft) and a
// shadow map draws K3D_ShaftVisual (0x4C6190): 20 + 20 planes through its apex and 40 cross
// sections, scaled over its cone (0x5063D0). Each slice adds its colour where the shadow map
// lets the light through, screen-blended into a quarter-size target (0x4C8510); the target is
// blurred (0x4C80D0) and screen-blended onto the scene after the transparent draws (0x4C7FA0).

#include "include/common.h"

struct ShaftUniforms {
    float4x4 world;      // slice mesh -> world
    float4x4 lightProj;  // world -> the light's shadow map
    float4 lightPos;     // f4_WorldLightPosDir: the spot's position; w: its shadow map's resolution
    float4 distFade;     // -1 / (far' - near), far' / (far' - near)
    float4 color;        // PS f4_Color: colour x luminance x |multiplier| x fade x intensity x 0.05
    float4 modParam;     // f4_ModParam: x shaft clock x speed modulator, y scale modulator x 4
    uint4 misc;          // x: shadow map slice, y: 1 with a shape texture, z: 1 with a modulation texture
};

struct ShaftIn {
    float3 position [[attribute(0)]];
    float3 normal [[attribute(1)]];
    float2 uv0 [[attribute(2)]];   // the slice's pattern plus its random walk (0x4C6190)
    float2 uv1 [[attribute(3)]];   // the slice's scroll direction
};

struct ShaftOut {
    float4 position [[position]];
    float4 lightClip;
    float att;
    float2 modCoord;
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
    // f2_ModCoord (blob 845070: mul r0.xy, c24.x, v3; mad o3.xy, v2, c24.y, r0)
    out.modCoord = in.uv0 * u.modParam.y + in.uv1 * u.modParam.x;
    return out;
}

// PS: shadow x attenuation x colour, behind nothing opaque (the reduced depth buffer of
// 0x4C82F0: one full-size depth sample per quarter-size pixel). The shadow is one hardware-compared
// bilinear tap (fFetchShadowMapLod) at the slice's own depth, without a bias. The mesh reaches past
// the shadow map's frustum (1.05 x bigAlpha against bigAlpha, and the pyramid's corners): there the
// original's clamp sampler repeats the map's edge, which the clamp to the map's corner of the slice
// reproduces (renderShadowMaps).
fragment float4 fs_shaft(ShaftOut in [[stage_in]],
                         constant ShaftUniforms& u [[buffer(2)]],
                         depth2d<float> sceneDepth [[texture(0)]],
                         depth2d_array<float> shadowMaps [[texture(1)]],
                         texture2d<float> shape [[texture(2)]],
                         texture2d<float> modulation [[texture(3)]],
                         sampler shadowSampler [[sampler(0)]],
                         sampler shapeSampler [[sampler(1)]],
                         sampler modSampler [[sampler(2)]]) {
    const uint2 size = uint2(sceneDepth.get_width(), sceneDepth.get_height());
    const uint2 px = min(uint2(in.position.xy) * 4 + 2, size - 1);
    if (in.position.z > sceneDepth.read(px)) discard_fragment();
    const float resolution = u.lightPos.w;
    float shadow = 1.0;
    if (in.lightClip.w > 0.0 && resolution > 0.0) {
        const float3 ndc = in.lightClip.xyz / in.lightClip.w;
        const float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
        const float2 texel = clamp(uv * resolution, 0.5, resolution - 0.5);
        shadow = shadowMaps.sample_compare(shadowSampler, texel / float2(shadowMaps.get_width(), shadowMaps.get_height()),
                                           u.misc.x, ndc.z);
        // Shape variant (PC cache blob 1323118): x tex2Dproj(samp_Attenuation, f4_ShapePos).x, the
        // texture projected over the light's frustum (mat_ShapeProj = world x the shadow camera x
        // the 0.5 / -0.5 texture matrix, 0x4C8510). Its sampler state is the texture's own; clamp here.
        if (u.misc.y) shadow *= shape.sample(shapeSampler, uv).r;
    }
    // Modulation variant (blob 847714): x tex2D(samp_ShaftMod, f2_ModCoord).x. Its sampler state is
    // the texture's own (0x4ACCB0); wrap here, as the coordinates scroll without bound.
    if (u.misc.z) shadow *= modulation.sample(modSampler, in.modCoord).r;
    return shadow * in.att * u.color;
}

// The blur (0x4C80D0): the mean of 3 taps at 0 and +-1.5 texels, horizontally then vertically.
// The vertical pass steps 1.5 / width, not 1.5 / height (known-bugs.md #17).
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
