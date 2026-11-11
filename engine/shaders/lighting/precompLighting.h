// After lighting/precompLighting.fxh: the precomputed lighting a BasicRabbids draw writes to the
// G-buffer (or lights itself with, forward): its lightmap, or SH and the ambient.
#pragma once

#include "include/CommonReg.h"
#include "postprocess/hdr.h"

// The lightmap's sampler (stage 9): every instance binds its lightmap with the manager's sampler
// state at +0x141C (`0x5297C0`: `0x5ADFC0(9, lightmap, mgr+0x141C)`, built by `0x4823C0`), whose
// addressing is clamp on U, V and W (state key {filter 4, 0, 0, 0}; address code 0 is D3D clamp,
// `0x5BDA90`), not the wrap its `.tex` carries (every `_LM.tex` says wrap). A lookup outside the
// lightmap's 0..1 (a SplashRabbids layer reads it at its diffuse UVs, known-bugs.md #10) takes the
// edge texel. The filter here stays the engine's one (bilinear, mips, anisotropy 8): the original's
// state is bilinear with the nearest mip, which isn't mirrored for any texture.
constexpr sampler kLightmapSampler(coord::normalized, address::clamp_to_edge, filter::linear, mip_filter::linear,
                                   max_anisotropy(8));

// GetPrecompLightingAndShadow, in real units.
static inline float3 precompLighting(constant DrawUniforms& draw, constant FrameUniforms& frame, float2 uv1, float3 n,
                              float ao, float3 selfIllum, texture2d<float> lightmap) {
    float3 precomp = 0.0;
    if (draw.lmScale.w > 0.0) {
        float4 lm = lightmap.sample(kLightmapSampler, uv1);
        precomp = lm.rgb * draw.lmScale.rgb + draw.lmOffset.rgb;  // lightmaps include the ambient term
    } else {
        if (draw.params.x > 0.0) {
            precomp = draw.sh[0].rgb + n.x * draw.sh[1].rgb + n.y * draw.sh[2].rgb + n.z * draw.sh[3].rgb;
            precomp = saturate(precomp);
        }
        precomp += frame.ambient.rgb / kMaxRgb10a2Range;
        precomp *= ao;
    }
    precomp += selfIllum;
    return precomp * kMaxRgb10a2Range;
}
