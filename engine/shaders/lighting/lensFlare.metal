// After lighting/lensFlare.fx: the occlusion queries and the flares' sprites (postprocess.md, Lens
// flares).

#include "include/CommonReg.h"
#include "lighting/lensFlare.h"

// Lens flares (drawn by 0xC13C60 into a half-size buffer). One quad per flare element
// (lighting/lensFlare.h). Visibility comes from an occlusion query on the flare's box, as in the
// original, eased each frame by zd/lighting/lensFlare.metal's cs_flare_visibility.
struct FlareQuery {
    float4 box[8];      // corners, world space
    uint flare;
};

// ps_Input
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

vertex float4 VS_3D(uint vid [[vertex_id]],
                    constant FrameUniforms& frame [[buffer(1)]],
                    constant FlareQuery& q [[buffer(2)]]) {
    return frame.viewProj * q.box[kBoxTriangles[vid]];
}

[[early_fragment_tests]] fragment void PS_LensFlare_OcclQuery(constant FlareQuery& q [[buffer(2)]],
                                                              device atomic_uint* hits [[buffer(3)]]) {
    atomic_store_explicit(&hits[q.flare], 1u, memory_order_relaxed);
}

// VS_Main (tech_LensFlare_Render)
vertex FlareOut VS_Main(uint vid [[vertex_id]],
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

// PS_LensFlare_Render
fragment float4 PS_LensFlare_Render(FlareOut in [[stage_in]],
                                    constant FlareElement& e [[buffer(2)]],
                                    texture2d<float> sprite [[texture(1)]],
                                    texture2d<float> dirt [[texture(2)]],
                                    sampler samp [[sampler(0)]]) {
    float4 color = sprite.sample(samp, in.uv);
    if (e.dirt.x > 0.0) {  // USE_DIRT_TEXTURE
        float4 d = dirt.sample(samp, in.dirtUV);
        if (e.dirt.y > 0.0) d.rgb *= e.dirt.z;  // restored (zd/lighting/lensFlare.metal cs_restore_lens_dirt): stretch it
        color *= d;
    }
    color *= e.color;
    color.a *= in.visibility;
    return color;
}
