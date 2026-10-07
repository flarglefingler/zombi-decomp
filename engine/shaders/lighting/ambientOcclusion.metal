// lighting/ambientOcclusion.fx: the dormant PC screen-space AO path. The world settings'
// group 0x8 switch decides whether the host draws these passes; there is no always-on AO.
#include "include/ReadGBuffer.h"

struct AoUniforms {
    float4 projection;     // inverse projection x/y scale, AO target's inverse width/height
    float4 viewRows[3];   // world normal -> positive-z view space
    float4 offsetFactor;  // ps_AOParam.f4_OffsetFactor
    float4 parameters;    // ps_AOParam.f4_Param
    float4 blur;          // ps_BlurParam.f4_Threshold, pixel shift in zw
    float4 contrast;      // ps_CopyParam.f4_Constrast
    float4 sampleOffset[32];
};

// ps_Main_ComputePosFromZ (tech_ComputePosFromZ). The original reconstructs positive-z view
// position from the G-buffer's linear Z; Metal's depth target supplies that same Z here.
fragment float4 ps_Main_ComputePosFromZ(QuadOut in [[stage_in]],
                                        constant FrameUniforms& frame [[buffer(1)]],
                                        constant AoUniforms& ao [[buffer(2)]],
                                        depth2d<float> depth [[texture(0)]]) {
    float z = viewDepth(frame, depth, in.uv);
    float2 ndc = in.uv * float2(2.0, -2.0) + float2(-1.0, 1.0);
    return float4(ndc * ao.projection.xy * z, z, z);
}

// ps_AmbientOcclSample and ps_Main_AmbientOcclusion16. 0x51A6B0 chooses the 16-tap
// technique, which still scales by 2/32, rather than the compiled 32-tap variant.
// The PC shader's jitter branch is commented out; each sample uses the same pattern.
fragment float ps_Main_AmbientOcclusion16(QuadOut in [[stage_in]],
                                       constant FrameUniforms& frame [[buffer(1)]],
                                       constant AoUniforms& ao [[buffer(2)]],
                                       texture2d<float> position [[texture(0)]],
                                       texture2d<float> normal [[texture(1)]],
                                       depth2d<float> depth [[texture(2)]],
                                       sampler samp [[sampler(0)]]) {
    // The PC's centre Z comes from GBufferNormalAndZRead at full resolution; the AOPos
    // texture supplies only the neighbouring positions. Metal's corrected depth is its Z.
    const float z = viewDepth(frame, depth, in.uv);
    if (z >= 2.0 / 0.07) return 0.0;  // f_ZClip is zero beyond this distance.
    const float3 worldNormal = normal.sample(samp, in.uv).xyz;
    if (dot(worldNormal, worldNormal) < 1e-6) return 0.0;
    const float3 n = float3(dot(ao.viewRows[0].xyz, worldNormal),
                            dot(ao.viewRows[1].xyz, worldNormal),
                            dot(ao.viewRows[2].xyz, worldNormal));
    const float2 ndc = in.uv * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float3 viewPos = float3(ndc * ao.projection.xy * z, z) + n * (0.05 * z * 0.25);
    const float zClip = saturate(2.0 - z * 0.07);
    float2 scale = min(ao.offsetFactor.xy / z, float2(0.75));
    const float2 centerCoord = in.uv - 0.5;
    scale *= 1.0 - abs(centerCoord);
    const float2 coord = in.uv - scale * centerCoord;  // f4_BorderAdjust.xy = (1, 1)
    float occlusion = 0.0;
    for (int i = 0; i < 16; i++) {
        const float2 uv = ao.sampleOffset[i].xy * scale + coord;
        const float3 delta = position.sample(samp, uv).xyz - viewPos;
        const float dist2 = dot(delta, delta);
        const float angle = saturate(dot(n, delta * rsqrt(max(dist2, 1e-8))));
        const float distance = saturate(dist2 * ao.parameters.z + ao.parameters.w);
        occlusion += distance * angle;
    }
    return occlusion * (2.0 / 32.0) * zClip;
}

// ps_Main_AmbientOcclBlur (tech_AmbientOcclBlur). Depth discontinuities have weight zero
// past 0.1 m; the PC pass sums the centre and four neighbours, then normalises.
static float aoBlurAt(float2 uv, float2 shift, constant AoUniforms& ao,
                      texture2d<float> occlusion, texture2d<float> position, sampler samp) {
    const float z0 = position.sample(samp, uv).w;
    float total = occlusion.sample(samp, uv).r;
    float weight = 1.0;
    const float2 offsets[4] = {float2(shift.x, 0), float2(-shift.x, 0),
                               float2(0, shift.y), float2(0, -shift.y)};
    for (int i = 0; i < 4; i++) {
        const float2 sampleUv = uv + offsets[i];
        const float z = position.sample(samp, sampleUv).w;
        const float w = saturate((ao.blur.x - abs(z - z0)) * ao.blur.y);
        total += occlusion.sample(samp, sampleUv).r * w;
        weight += w;
    }
    return total / weight;
}

fragment float ps_Main_AmbientOcclBlur(QuadOut in [[stage_in]],
                                      constant AoUniforms& ao [[buffer(2)]],
                                      texture2d<float> occlusion [[texture(0)]],
                                      texture2d<float> position [[texture(1)]],
                                      sampler samp [[sampler(0)]]) {
    return aoBlurAt(in.uv, ao.blur.zw, ao, occlusion, position, samp);
}

// The quarter-size edge texture's source shader sums the four AO differences. PC then copies
// blurred AO to a full-size target, marks edge pixels through tech_AmbientOcclStencil, and
// redraws only those pixels with tech_AmbientOcclBlur at a 0.75-pixel shift. Resolve folds
// those full-size copy/stencil/blur draws into one pixel equation.
fragment float ps_Main_AmbientOcclEdge(QuadOut in [[stage_in]],
                                      constant AoUniforms& ao [[buffer(2)]],
                                      texture2d<float> occlusion [[texture(0)]],
                                      sampler samp [[sampler(0)]]) {
    float center = occlusion.sample(samp, in.uv).r;
    float2 shift = ao.blur.zw;
    return abs(occlusion.sample(samp, in.uv + float2(shift.x, 0)).r - center)
         + abs(occlusion.sample(samp, in.uv - float2(shift.x, 0)).r - center)
         + abs(occlusion.sample(samp, in.uv + float2(0, shift.y)).r - center)
         + abs(occlusion.sample(samp, in.uv - float2(0, shift.y)).r - center);
}

fragment float zd_ps_Main_AmbientResolve(QuadOut in [[stage_in]],
                                     constant AoUniforms& ao [[buffer(2)]],
                                     texture2d<float> occlusion [[texture(0)]],
                                     texture2d<float> position [[texture(1)]],
                                     texture2d<float> edge [[texture(2)]],
                                     sampler samp [[sampler(0)]]) {
    if (edge.sample(samp, in.uv).r <= 0.1) return occlusion.sample(samp, in.uv).r;
    return aoBlurAt(in.uv, ao.blur.zw, ao, occlusion, position, samp);
}

// ps_Main_AmbientApply (tech_AmbientApply). The pipeline multiplies the lit scene by this
// grayscale output, exactly where the original calls 0x51A570 after deferred lights.
fragment float4 ps_Main_AmbientApply(QuadOut in [[stage_in]],
                                     constant AoUniforms& ao [[buffer(2)]],
                                     texture2d<float> occlusion [[texture(0)]],
                                     sampler samp [[sampler(0)]]) {
    float clear = 1.0 - occlusion.sample(samp, in.uv).r;
    float factor = clear * clear * ao.contrast.x + ao.contrast.y;
    return float4(factor);
}
