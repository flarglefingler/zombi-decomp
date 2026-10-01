#pragma once

#include "mot/math.h"

// The library's scalar 3x3 helpers.
namespace mot {

// 0x8E7FE0: the rotation of `angle` about the unit `axis`, through the quaternion of the half angle
// (__libm_sse2_sinf and cosf): with x2 = 2·q.x etc., rows (1 − (zz + yy), xy + wz, xz − wy),
// (xy − wz, 1 − (zz + xx), yz + wx), (xz + wy, yz − wx, 1 − (yy + xx))
Matrix3 axisAngle(Vec3 axis, f32 angle);

// 0x8E8540: left × right, each term (l_i0·r_0j + l_i1·r_1j) + l_i2·r_2j
Matrix3 product(const Matrix3& left, const Matrix3& right);

}  // namespace mot
