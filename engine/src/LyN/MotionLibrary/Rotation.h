#pragma once

#include "MotionLibrary/math.h"
#include "MotionLibrary/v4.h"

// The library's scalar 3x3 helpers.
namespace LyN::MotionLibrary {

// 0x8E7FE0: the rotation of `angle` about the unit `axis`, through the quaternion of the half angle
// (__libm_sse2_sinf and cosf): with x2 = 2·q.x etc., rows (1 − (zz + yy), xy + wz, xz − wy),
// (xy − wz, 1 − (zz + xx), yz + wx), (xz + wy, yz − wx, 1 − (yy + xx))
Matrix3 axisAngle(Vec3 axis, f32 angle);

// 0x8E8540: left × right, each term (l_i0·r_0j + l_i1·r_1j) + l_i2·r_2j (the exe's this × arg1 ×
// arg2 is out = arg2 × arg1)
Matrix3 product(const Matrix3& left, const Matrix3& right);

// 0x8E82F0: the inverse by cofactors; the determinant (a0·c00 − (a1·a10 − a2·a9)·a4) + a8·c02, the
// cofactors kept as they are when it's within 1e−6 of 1
Matrix3 invert(const Matrix3& m);

// 0x916D50: the angle from c to b about a, atan2(b·(a × c), b·c) (the dot products summed
// (y + x) + z, __libm_sse2_atan2 in double), splat
V4 angleAbout(V4 a, V4 b, V4 c);

// 0x8F3400: a rotation's quaternion (x, y, z, w) from its largest of the trace and the three
// diagonal differences: s = √(that + 1)·0.5 on its own component, the others the matching sums or
// differences of the off-diagonal terms × 0.25/s
struct Quaternion {
    f32 x = 0, y = 0, z = 0, w = 1;
};

Quaternion quaternionOf(const Matrix3& m);

}  // namespace LyN::MotionLibrary
