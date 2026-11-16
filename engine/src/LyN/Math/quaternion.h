#pragma once

#include "Gear/Math/Math.h"

// MTH's scalar quaternions, as the event tracks, the snapshots and the animation blend use them
// (0xBB5xxx). The SSE ones of the action tree's magic box are matrix_interp.h's.
namespace mth {

struct Quat {
    f32 x, y, z, w;
};

// 0xBB5810/0xBB5AA0: the shortest arc, a slerp, then normalised
Quat slerp(Quat a, Quat b, f32 t);

// 0xBB5C90: the nine elements of a transform's rotation matrix
core::Mat4 quatMatrix(Quat q);

// 0xBB53F0: a local bone matrix as a normalised quaternion, before 0xB61D70 blends its rotation
// with 0xBB57D0
Quat matrixQuat(const core::Mat4& m);

// 0xBB5280: three Euler degree channels as a quaternion, before the rotation setter
Quat eulerQuaternion(core::Vec3 degrees);

}  // namespace mth
