#pragma once

#include "Gear/Math/Math.h"

// MTH's interpolation between two rotation matrices, as the action tree's magic box combines its
// children's deltas (the mix 0x77DE00, the blend 0x780570, the speed mix 0x783260): each matrix to
// a quaternion, a slerp, back to a matrix, and the translation lerped. Row-vector matrices (rows X,
// Y, Z, T: core::Mat4's storage), four SSE lanes at a time in the exe; the same operations here,
// with the rsqrtps estimates exact (docs/deviations.md #8). Built with -ffp-contract=off.
namespace LyN::Math {

struct Quat4 {
    f32 x = 0, y = 0, z = 0, w = 1;
};

// 0xBB8780: a rotation matrix to a quaternion, branchless Shepperd (the largest component from the
// trace or the diagonal, the others from the off-diagonal sums and differences).
Quat4 matrixToQuat(const Gear::Mat4& m);

// 0xBB8FF0: from a (1 − t) to b (t), the shortest way; linear above |dot| 0.998, else a polynomial
// acos and sines. Not normalised.
Quat4 slerp(Quat4 a, const Quat4& b, f32 t);

// 0xBB8290: out's rotation the slerp of a's and b's by t (the quaternion to a matrix without
// normalising it), its translation t·(b.T − a.T) + a.T (the four lanes; read before out is written).
Gear::Mat4 matrixInterp(const Gear::Mat4& a, const Gear::Mat4& b, f32 t);

}  // namespace LyN::Math
