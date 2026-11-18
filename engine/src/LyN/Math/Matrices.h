#pragma once

#include "Gear/Math/Math.h"

// MTH's matrix and quaternion routines, as the exe has them. Two halves:
//  - Mat4 operations: invert an affine matrix, multiply (affine, 3x3 only, rigid inverse), orthonormalise,
//    the rotation about an axis, the rotation from a Y axis (MTH_M44FromRotation is its AI native).
//    Row-vector matrices (rows X, Y, Z, T: core::Mat4's storage), in the exe's operation order.
//  - Quaternions: Quat4 (the SSE four-lane quaternion of the action tree's magic box: matrixToQuat, slerp,
//    matrixInterp) and Quat (the scalar one of the event tracks, the snapshots and the animation blend:
//    slerp, quatMatrix, matrixQuat, eulerQuaternion).
// Built with -ffp-contract=off, except the scalar quaternions at the end of Matrices.cpp (the exe fuses theirs).
// Was: matrix.h / matrix.cpp (the Mat4 operations), matrix_interp.h / matrix_interp.cpp (Quat4), quaternion.h /
// quaternion.cpp (Quat).
// Specified in docs/formats/animation.md (the action tree's magic box) and docs/deviations.md #8.

namespace LyN::Math {

// MTH's 4x4 matrices as the skeleton uses them (JD4 MTH_tt_Matrix): rows X, Y, Z (the axes) and T
// (the translation), row vectors, which is core::Mat4's storage (m[0..3] X, m[12..15] T). The
// exe's operation order; built with -ffp-contract=off.
// 0x4B0A90: the inverse of an affine matrix: the 3x3 by cofactors over the determinant
// ((m0·c00 + m1·c10) + m2·c20; identity when it's 0), T' = −T through it.
Gear::Mat4 invertAffine(const Gear::Mat4& matrix);

// In the comments below, a is the first (left) operand and b the second (right) one.
// 0x4B0EE0: a × b (row vectors: a's rows through b), the 3x3 and T; the last column (0, 0, 0, 1).
Gear::Mat4 mul(const Gear::Mat4& left, const Gear::Mat4& right);

// 0xB6AD40: a × b with every lane of b's rows: row i (i < 3) = (a.i.x·b.X + a.i.y·b.Y) + a.i.z·b.Z,
// T = ((a.T.x·b.X + a.T.y·b.Y) + a.T.z·b.Z) + b.T (the w lanes too).
Gear::Mat4 mulAffine(const Gear::Mat4& left, const Gear::Mat4& right);

// 0x4B0D20: the 3x3 of a × b into out's 3x3 (out[i][j] = (a[i][0]·b[0][j] + a[i][1]·b[1][j]) +
// a[i][2]·b[2][j]); the rest of out untouched.
void mul3x3(Gear::Mat4& out, const Gear::Mat4& left, const Gear::Mat4& right);

// 0xB6B760: the rotation rows orthonormalised in place, lane by lane: Y' = Z × X, Z' = X × Y', each
// row scaled by its rsqrtps with a Newton step ((0.5 − r²·(0.5·n))·r + r; Math/Float.h); the squared
// lengths summed (x + y) + z, Z's as x + (y + z). T is kept.
void orthonormalize(Gear::Mat4& matrix);

// The inverse of a rigid transform as MOTION's engine layer inlines it (0x73CEF0, 0x73D830,
// 0x740540, 0x741220): the 3x3 transposed through UNPCKLPS / UNPCKHPS with (0, 0, 0, 1) (w lanes
// 0), T' = ((X'·(−T.x) + (0, 0, 0, 1)) + Y'·(−T.y)) + Z'·(−T.z)
Gear::Mat4 rigidInverse(const Gear::Mat4& matrix);

// a × rigidInverse(b), the same functions': row i = (a.i.x·X' + a.i.y·Y') + a.i.z·Z', T + T'
Gear::Mat4 mulRigidInverse(const Gear::Mat4& left, const Gear::Mat4& right);

// 0xB62C90: the rotation of `angle` about `axis` (a unit vector) as a matrix, through its
// quaternion (sin and cos of the half angle); T 0.
Gear::Mat4 rotationFromAxisAngle(const Gear::Vec3& axis, f32 angle);

// AI native 789 (0x651CB0): MTH_M44FromRotation, 0xB62C90 into `out`.
void MTH_M44FromRotation(const Gear::Vec3* axis, f32 angle, Gear::Mat4* out);

// 0xB631A0: a rotation whose Y row is `y` normalised (0x498B70: (x·k, k·y, z·k), k = 1/√((x² +
// y²) + z²), zero for a zero length); Z the normalised (0, −y.z, y.y) when y.x is the smallest
// signed component (ties going to x, then y), (−y.z, 0, y.x) when y.y is, (−y.y, y.x, 0) else; X =
// Y × Z (0x498B10). T 0, the w lanes (0, 0, 0, 1).
Gear::Mat4 fromYAxis(const Gear::Vec3& yAxis);

// MTH's interpolation between two rotation matrices, as the action tree's magic box combines its
// children's deltas (the mix 0x77DE00, the blend 0x780570, the speed mix 0x783260): each matrix to
// a quaternion, a slerp, back to a matrix, and the translation lerped. Row-vector matrices (rows X,
// Y, Z, T: core::Mat4's storage), four SSE lanes at a time in the exe; the same operations here,
// with the rsqrtps estimates exact (docs/deviations.md #8). Built with -ffp-contract=off.
struct Quat4 {
    f32 x = 0, y = 0, z = 0, w = 1;
};

// 0xBB8780: a rotation matrix to a quaternion, branchless Shepperd (the largest component from the
// trace or the diagonal, the others from the off-diagonal sums and differences).
Quat4 matrixToQuat(const Gear::Mat4& matrix);

// 0xBB8FF0: from a (1 − t) to b (t), the shortest way; linear above |dot| 0.998, else a polynomial
// acos and sines. Not normalised.
Quat4 slerp(Quat4 from, const Quat4& to, f32 t);

// 0xBB8290: out's rotation the slerp of a's and b's by t (the quaternion to a matrix without
// normalising it), its translation t·(b.T − a.T) + a.T (the four lanes; read before out is written).
Gear::Mat4 matrixInterp(const Gear::Mat4& from, const Gear::Mat4& to, f32 t);

// MTH's scalar quaternions, as the event tracks, the snapshots and the animation blend use them
// (0xBB5xxx). The SSE ones of the action tree's magic box are Quat4's, above.
struct Quat {
    f32 x, y, z, w;
};

// 0xBB5810/0xBB5AA0: the shortest arc, a slerp, then normalised
Quat slerp(Quat from, Quat to, f32 t);

// 0xBB5C90: the nine elements of a transform's rotation matrix
Gear::Mat4 quatMatrix(Quat quaternion);

// 0xBB53F0: a local bone matrix as a normalised quaternion, before 0xB61D70 blends its rotation
// with 0xBB57D0
Quat matrixQuat(const Gear::Mat4& matrix);

// 0xBB5280: three Euler degree channels as a quaternion, before the rotation setter
Quat eulerQuaternion(Gear::Vec3 degrees);

}  // namespace LyN::Math
