// Reading the G-buffer, after include/ReadGBuffer.fxh.
#pragma once

#include "include/common.h"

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
