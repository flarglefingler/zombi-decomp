#include "system/system.hlsli"

// Ours, not the game's (a ZD_VR build, docs/after-finishing/vr.md): what is drawn over an eye's finished picture (EyeOverlay):
// the panel of the 2D layers and the screen in the hand, the two controllers and the pointing laser. Premultiplied colours.
cbuffer Overlay : SHADER_CBUFFER(1) {
    float4x4 viewProjection;
    float4x4 place;
    float4 eye;
    float4 from;  // the laser's ends; the panel's half width and half height, and 1 for an opaque one, 2 for a scope
    float4 to;    // w: the ribbon's width; or a part of the panel, its corner and its size: left out of it, or shown alone (3)
};

// 32 bytes a vertex: the position, the normal, the uv
ByteAddressBuffer vertices : SHADER_BUFFER(0);
static const uint kVertexBytes = 32;

Texture2D<float4> image : SHADER_TEXTURE(0);
SamplerState imageSampler : SHADER_SAMPLER(0);

struct OverlayOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float3 toEye : TEXCOORD2;
};

OverlayOut vs_Controller(uint id : SV_VertexID) {
    const uint offset = id * kVertexBytes;
    const float4 world = mul(place, float4(asfloat(vertices.Load3(offset)), 1.0));
    OverlayOut o;
    o.position = mul(viewProjection, world);
    o.uv = asfloat(vertices.Load2(offset + 24));
    o.normal = mul(place, float4(asfloat(vertices.Load3(offset + 12)), 0.0)).xyz;
    o.toEye = eye.xyz - world.xyz;
    return o;
}

// Half transparent, with light of its own: it is seen in the dark, its outline the most
float4 ps_Controller(OverlayOut input) : SV_Target0 {
    const float facing = saturate(dot(normalize(input.normal), normalize(input.toEye)));
    const float3 base = image.Sample(imageSampler, input.uv).rgb * (0.35 + 0.4 * facing);
    const float edge = pow(1.0 - facing, 2.5);
    const float alpha = 0.5 + 0.25 * edge;
    return float4((base + float3(0.25, 0.4, 0.45) * edge) * alpha, alpha);
}

OverlayOut vs_Panel(uint id : SV_VertexID) {
    const float2 corner = float2(id & 1, id >> 1);
    const float4 at = float4((corner.x * 2.0 - 1.0) * from.x, 0.0, (1.0 - corner.y * 2.0) * from.y, 1.0);
    OverlayOut o;
    o.position = mul(viewProjection, mul(place, at));
    o.uv = corner;
    o.normal = o.toEye = float3(0.0, 0.0, 0.0);
    return o;
}

float4 ps_Panel(OverlayOut input) : SV_Target0 {
    const float2 uv = input.uv;
    if (from.z == 3.0) return image.Sample(imageSampler, to.xy + uv * to.zw);
    if (from.z == 0.0) return all(uv > to.xy) && all(uv < to.xy + to.zw) ? 0.0 : image.Sample(imageSampler, uv);
    // The scanner's screen is far smaller in the eye than its image: sixteen samples a pixel of a mipmap four times too large
    // keep its small print sharper than one of the right size
    const float2 x = ddx(uv), y = ddy(uv);
    float3 sum = float3(0.0, 0.0, 0.0);
    for (int i = 0; i < 16; ++i) {
        const float2 at = (float2(i & 3, i >> 2) - 1.5) * 0.25;
        sum += image.SampleGrad(imageSampler, uv + x * at.x + y * at.y, x * 0.25, y * 0.25).rgb;
    }
    // And sharpened by what is around it, as the stream and the lenses soften it
    const float3 here = sum / 16.0;
    const float3 around = image.SampleGrad(imageSampler, uv, x * 2.0, y * 2.0).rgb;
    const float3 sharp = saturate(here + (here - around) * 0.8);
    if (from.z == 1.0) return float4(sharp, 1.0);
    // The scope: a disc, through which the weapon's own glass still shines a little
    const float r = length(uv * 2.0 - 1.0);
    const float disc = 1.0 - smoothstep(1.0 - 2.0 * fwidth(r), 1.0, r);
    return float4(sharp * disc, 0.9 * disc);
}

OverlayOut vs_Laser(uint id : SV_VertexID) {
    const float along = float(id >> 1), side = float(id & 1) * 2.0 - 1.0;
    const float3 at = lerp(from.xyz, to.xyz, along);
    const float3 across = normalize(cross(to.xyz - from.xyz, eye.xyz - at));
    OverlayOut o;
    o.position = mul(viewProjection, float4(at + across * side * to.w * 0.5, 1.0));
    o.uv = float2(side, along);
    o.normal = o.toEye = float3(0.0, 0.0, 0.0);
    return o;
}

float4 ps_Laser(OverlayOut input) : SV_Target0 {
    const float alpha = 0.6 * (1.0 - 0.8 * input.uv.y) * (1.0 - 0.6 * abs(input.uv.x));
    return float4(float3(0.55, 0.9, 1.0) * alpha, alpha);
}
