// After lighting/precompLighting.fxh: the precomputed lighting a BasicRabbids draw writes to the
// G-buffer (or lights itself with, forward): its lightmap, or SH and the ambient.
#pragma once

#include "include/CommonReg.h"
#include "postprocess/hdr.h"

// GetPrecompLightingAndShadow, in real units.
static inline float3 precompLighting(constant DrawUniforms& draw, constant FrameUniforms& frame, float2 uv1, float3 n,
                              float ao, float3 selfIllum, texture2d<float> lightmap, sampler samp) {
    float3 precomp = 0.0;
    if (draw.lmScale.w > 0.0) {
        float4 lm = lightmap.sample(samp, uv1);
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
