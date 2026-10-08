// lighting/ambientOcclusion.fx: the screen-space AO's compute passes (0x51A6B0). ZOMBI never
// draws them: 0x4AEF60 skips 0x51A6B0 for the "Rabbids" project (0x4AF1E9), which the PC runs
// as (0x45B8EF, default.cfg's ProjectID). The host draws them only for ZD_AO_LYNGAME, as the
// engine's other project would. The apply (tech_AmbientApply) is lighting/deferredLight.metal's
// ambientApply, which ZOMBI does run when the settings' switch is on.
#include "include/ReadGBuffer.h"

struct AoUniforms {
    float4 projection;     // inverse projection x/y scale, AO target's inverse width/height
    float4 viewRows[3];   // world normal -> positive-z view space
    float4 offsetFactor;  // ps_AOParam.f4_OffsetFactor
    float4 parameters;    // ps_AOParam.f4_Param
    float4 blur;          // ps_BlurParam.f4_Threshold, pixel shift in zw
    float4 sampleOffset[16];  // ps_AOParam c4..c19: this draw's half of the 32 offsets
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

// ps_AmbientOcclSample and ps_Main_AmbientOcclusion16 (PC cache file 9, technique 3). 0x51A6B0
// draws this 16-tap technique twice into the same target: with the offsets 0..15, then, blend
// state 5 (one / one), with 16..31; each draw scales its sum by 1/16. The PC shader's jitter
// branch is commented out; each sample uses the same pattern.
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
    const float3 worldNormal = normal.sample(samp, in.uv).xyz;
    if (dot(worldNormal, worldNormal) < 1e-6) return 0.0;
    const float3 n = float3(dot(ao.viewRows[0].xyz, worldNormal),
                            dot(ao.viewRows[1].xyz, worldNormal),
                            dot(ao.viewRows[2].xyz, worldNormal));
    const float2 ndc = in.uv * float2(2.0, -2.0) + float2(-1.0, 1.0);
    // The cache's c0 = (0.0125, 0.07, 2, 0.75): the point moves 0.0125 z along the normal, and
    // the offsets' scale and f_ZClip take that moved point's depth
    const float3 viewPos = float3(ndc * ao.projection.xy * z, z) + n * (0.0125 * z);
    const float zClip = saturate(2.0 - viewPos.z * 0.07);
    if (zClip <= 0.0) return 0.0;
    float2 scale = min(ao.offsetFactor.xy / viewPos.z, float2(0.75));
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
    return occlusion * 0.0625 * zClip;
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
    // tech_AmbientOcclStencil kills the pixel when edge - 0.1 < 0 (texkill): those keep the copy
    if (edge.sample(samp, in.uv).r < 0.1) return occlusion.sample(samp, in.uv).r;
    return aoBlurAt(in.uv, ao.blur.zw, ao, occlusion, position, samp);
}
