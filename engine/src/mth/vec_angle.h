#pragma once

#include "core/math.h"

// MTH's angle between two vectors (0xB67030, its arguments in XMM0..XMM2), as MOTION's mode-2 drive
// reads a hinge's target from the animation (0x7264D0). Built with -ffp-contract=off.
namespace mth {

// 0xB67030: the angle from `a` to `b` (their w lanes cleared), signed by (a × b)·axis: the cosine
// (a·b)/√(|a|²·|b|²) (the four sums (x + y) + z through a transpose; the rsqrtps refined), clamped
// to [−1, 1] (MINPS, MAXPS), its arccosine (mth/sse.h; π − acos(|c|) for a negative c), the sign
// bit of the triple product XORed in (so −0 negates too)
f32 vecAngle(const core::Vec3& a, const core::Vec3& b, const core::Vec3& axis);

}  // namespace mth
