#pragma once

#include "Gear/Math/Math.h"

// MTH's angle between two vectors (0xB67030, its arguments in XMM0..XMM2), as MOTION's mode-2 drive
// reads a hinge's target from the animation (0x7264D0). Built with -ffp-contract=off.
namespace LyN::Math {

// 0xB67030: the angle from `a` to `b` (their w lanes cleared), signed by (a × b)·axis: the cosine
// (a·b)/√(|a|²·|b|²) (the four sums (x + y) + z through a transpose; the rsqrtps refined), clamped
// to [−1, 1] (MINPS, MAXPS), its arccosine (Math/Sse.h; π − acos(|c|) for a negative c), the sign
// bit of the triple product XORed in (so −0 negates too)
f32 vecAngle(const Gear::Vec3& a, const Gear::Vec3& b, const Gear::Vec3& axis);

// 0xB6BCD0 (MTH_VecAngle's, AI native 810; MOTION's repulsive zones, 0x79D7D0): the angle from
// `a` to `b` in scalar code: p = |a|²·|b|² (each (x² + y²) + z², 0x478EA0), the cosine (a·b)/√p
// (the dot (a.y·b.y + a.x·b.x) + a.z·b.z, 0x47EC50) when −p < 0, else 0 (π/2 for a zero vector),
// clamped to [−1, 1] (a NaN to 1), its __libm_sse2_acosf, negated when (a × b)·axis < 0 (the cross
// 0x498B10's, the dot summed (x + y) + z)
f32 vecSignedAngle(const Gear::Vec3& a, const Gear::Vec3& b, const Gear::Vec3& axis);

}  // namespace LyN::Math
