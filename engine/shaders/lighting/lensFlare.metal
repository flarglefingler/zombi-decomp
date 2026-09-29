// lighting/lensFlare.fx: the occlusion queries, each flare's eased visibility, and its sprites
// (postprocess.md, Lens flares).

#include "include/common.h"

// Lens flares (lighting/lensFlare.fx, drawn by 0xC13C60 into a half-size buffer). One quad per
// flare element; the CPU works out its centre, size, rotation and colour like the original.
// Visibility comes from an occlusion query on the flare's box, as in the original.
struct FlareElement {
    float4 centerHalf;  // xy: centre (screen uv, y up); z: half width before the screen aspect; w: half height
    float4 rotation;    // x cos, y sin; z: 1 = UVs flipped (flag 1, left half); w: screen width / height
    float4 color;       // PS_LensFlareParams.color
    float4 dirt;        // x: 1 = USE_DIRT_TEXTURE; y: 1 = restore the PC's crushed dirt (raw texture), z: its scale
    uint flare;         // index into the visibility buffer
};

struct FlareVisibilityIn {
    float fade;         // distance fades (flare flags 2 and 4)
    float smoothing;    // +0x3C
    float intensity;    // +0x4C
    uint first;         // flag 0x40: take the new value at once
    uint flare;
};

struct FlareQuery {
    float4 box[8];      // corners, world space
    uint flare;
};

struct FlareOut {
    float4 position [[position]];
    float2 uv;
    float2 dirtUV;
    float visibility;
};

// The occlusion query (tech_LensFlare_OcclQuery): the flare's box, drawn with the depth test
// against the scene and no writes. Any fragment that survives marks the flare visible.
constant uchar kBoxTriangles[36] = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                    2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};

vertex float4 vs_flare_query(uint vid [[vertex_id]],
                             constant FrameUniforms& frame [[buffer(1)]],
                             constant FlareQuery& q [[buffer(2)]]) {
    return frame.viewProj * q.box[kBoxTriangles[vid]];
}

[[early_fragment_tests]] fragment void fs_flare_query(constant FlareQuery& q [[buffer(2)]],
                                                      device atomic_uint* hits [[buffer(3)]]) {
    atomic_store_explicit(&hits[q.flare], 1u, memory_order_relaxed);
}

// 0xC13C60: v = ((query * fades - v) * smoothing + v) * intensity, or query * fades * intensity
// on the first frame. The intensity is applied to the stored value every frame, as in the
// original, so a flare below full intensity settles lower than its first frame.
kernel void cs_flare_visibility(constant FlareVisibilityIn& in [[buffer(2)]],
                                device float* state [[buffer(3)]],
                                device const uint* hits [[buffer(4)]]) {
    float target = (hits[in.flare] != 0 ? 1.0 : 0.0) * in.fade;
    float v = state[in.flare];
    state[in.flare] = in.first != 0 ? target * in.intensity : ((target - v) * in.smoothing + v) * in.intensity;
}

vertex FlareOut vs_flare(uint vid [[vertex_id]],
                         constant FlareElement& e [[buffer(2)]],
                         device const float* visibility [[buffer(3)]]) {
    float2 q = float2((vid & 1) ? 1.0 : -1.0, (vid & 2) ? 1.0 : -1.0);
    float2 p = q * e.centerHalf.zw;
    float2 r = float2(p.x * e.rotation.x + p.y * e.rotation.y, -p.x * e.rotation.y + p.y * e.rotation.x);
    r.x /= e.rotation.w;
    float2 uv = e.centerHalf.xy + r;
    FlareOut out;
    out.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    float2 t = q * 0.5 + 0.5;
    out.uv = e.rotation.z > 0.0 ? float2(1.0 - t.x, t.y) : float2(t.x, 1.0 - t.y);
    out.dirtUV = uv;  // screen position with y up, as the original samples it (so the image is flipped)
    out.visibility = visibility[e.flare];
    // The original skips elements whose alpha with the visibility is under 1/255 (the CPU
    // only knows the alpha): the quad collapses to a point and draws nothing.
    if (e.color.a * out.visibility < 1.0 / 255.0) out.position = float4(0.0, 0.0, 0.0, 1.0);
    return out;
}

// deviations.md #3, once per dirt texture: read it as stored (the PC decodes it as sRGB, which
// leaves at most 0.7%); fs_flare stretches its 0..20/255 to the full range. Its faint haze only
// has a few levels, so a 16-tap blur over about 6 texels smooths the steps.
kernel void cs_restore_lens_dirt(texture2d<float> dirt [[texture(0)]],
                                 texture2d<float, access::write> restored [[texture(1)]],
                                 sampler samp [[sampler(0)]],
                                 uint2 gid [[thread_position_in_grid]]) {
    const uint2 size = uint2(restored.get_width(), restored.get_height());
    if (any(gid >= size)) return;
    const float2 texel = 1.0 / float2(size);
    const float2 uv = (float2(gid) + 0.5) * texel;
    float4 raw = 0.0;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            raw += dirt.sample(samp, uv + (float2(x, y) - 1.5) * texel * 1.5, level(0.0));
    raw /= 16.0;
    // DXT1 keeps green at 6 bits and red and blue at 5, so the texture's faint haze (1-2/255)
    // only survived in green. Below about 6/255 the colour isn't trustworthy: those texels
    // become grey at their brightest channel.
    float level = max(raw.r, max(raw.g, raw.b));
    float trust = saturate((level * 255.0 - 2.0) / 4.0);
    raw.rgb = mix(float3(level), raw.rgb, trust);
    restored.write(raw, gid);
}

fragment float4 fs_flare(FlareOut in [[stage_in]],
                         constant FlareElement& e [[buffer(2)]],
                         texture2d<float> sprite [[texture(1)]],
                         texture2d<float> dirt [[texture(2)]],
                         sampler samp [[sampler(0)]]) {
    float4 color = sprite.sample(samp, in.uv);
    if (e.dirt.x > 0.0) {  // USE_DIRT_TEXTURE
        float4 d = dirt.sample(samp, in.dirtUV);
        if (e.dirt.y > 0.0) d.rgb *= e.dirt.z;  // restored (cs_restore_lens_dirt): stretch it
        color *= d;
    }
    color *= e.color;
    color.a *= in.visibility;
    return color;
}
