// After system/system.fxh: what every shader starts from.
//
// Hand-written Metal after the game's HLSL (Shaders/ in the game folder), not translated. The
// files follow the game's: each <dir>/<name>.fx is <dir>/<name>.metal and each .fxh is a .h,
// entry points keep the game's names, and each .metal is its own library, as the game compiles
// each .fx on its own (docs/engine.md, Shaders). What has no counterpart in the game is under
// zd/.
//
// Units: the game stores lighting in RGB10A2 buffers divided by MAX_RGB10A2_RANGE (4); these
// shaders keep real (unpacked) values in half-float targets instead.
#pragma once

#include <metal_stdlib>
using namespace metal;

constant float3 kLumVector = float3(0.299, 0.587, 0.114);  // LUM_VECTOR

// Full-screen triangle: what ComputePosUV2D gives a full-screen pass (position and UV; core/utils.fx
// vsout_Copy, and each .fx's own quad output).
struct QuadOut {
    float4 position [[position]];
    float2 uv;
};
