// After include/ReadGBuffer.fxh: the G-buffer's targets and reading them.
#pragma once

#include "include/CommonReg.h"

constant float kBiasAlbedoFactor = 2.0;  // BIAS_ALBEDO_FACTOR: the G-buffer holds albedo / 2
constant float kSpecPowerScale = 100.0;  // the light params hold specular power / 100 (UV1ParamsMap.g * 100 in basic.fx's forward path)
constant float kBackgroundDepth = 10000.0;  // GBufferZRead where nothing opaque was drawn (FillHole on PC)

// GBuffer_ps_Output: the targets GBufferWrite fills.
struct GBufferOut {
    float4 albedo  [[color(0)]];
    float4 normal  [[color(1)]];
    float4 precomp [[color(2)]];
    float4 lightParams [[color(3)]];
};

// View-space depth like GBufferZRead on PC: the G-buffer normal target's w, view z in metres.
// Where nothing opaque was drawn the FillHole pass (0x4BCA80, core/utils.fx tech_FillZPos) wrote
// 10000 (hard-coded on PC).
static inline float viewDepth(constant FrameUniforms& frame, depth2d<float> depth, float2 uv) {
    uint2 size = uint2(depth.get_width(), depth.get_height());
    uint2 px = min(uint2(uv * float2(size)), size - 1);
    float z = depth.read(px);
    if (z >= 1.0) return kBackgroundDepth;
    float4 wp = frame.invViewProj * float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, z, 1.0);
    return dot(wp.xyz / wp.w - frame.cameraPos.xyz, frame.cameraForward.xyz);
}
