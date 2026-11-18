#pragma once

#include "Gear/Math/Math.h"

// Vectors: MTH's vector maths, in three parts.
//  - The MTH_Vec* natives of the AI function table (norm, distance, null test, the angular blend vecBlendRotate) and
//    the two angle routines (vecAngle 0xB67030 for MOTION's hinge drive, vecSignedAngle 0xB6BCD0 for MTH_VecAngle).
//  - TrMatrix, the LyN transform block (0x90 bytes: scaled axes, the same without scale, translation, a flag word),
//    and its operations (build from a Mat4, multiply a vector or a point, invert, scale, drop the scale).
//  - The small vector helpers the physics code calls (lengthSq, normalized, cross, dot, distance and the tests).
// Everything here keeps the exe's operation order, built with -ffp-contract=off so the results match bit for bit.
// Was: vec_math.h, vec_angle.h, Trmatrix.h (sources vec_math.cpp, vec_angle.cpp, Trmatrix.cpp).
// Specified by docs/formats/physics.md (the transform block) and docs/formats/motion_library.md.

namespace LyN::Math {

// MTH's vector natives of the AI function table (Abi/AiFunctionTable.h).
// 823 (0x653680 -> 0x478EA0): the length: (x·x + y·y) + z·z in floats, then its square root
f32 MTH_VecNorm(Gear::Vec3* v);

// 826 (0x653870 -> 0x498CB0): 1 when each component's magnitude is at most 0.0001 (0xC94B14)
i64 MTH_VecNullEpsilon(const Gear::Vec3* v);

// 814 (0x652FA0): a − b (SUBSS each), its length as MTH_VecNorm's
f32 MTH_VecDistance(Gear::Vec3* a, Gear::Vec3* b);

// 0xB6BE70: `from` turned toward `to` by t of the angle between them, its length the lerp of
// theirs. With `clamp`, t is kept to 0..1 first (a NaN passes). A null `from` (every component
// within 1e−7, 0x498CB0) gives `to`, a null `to` gives `from`; otherwise the axis is from × to
// (0x4CF210), and when that's null within 1e−5 the result is `from` for a positive dot, else the
// axis (0, from.z, −from.y), or (−from.z, 0, from.x) when that's null within 0.001; the axis
// normalised (0x498C00), the rotation of the angle from `from` to `to` about it (0xB6BCD0) × t
// (0xB62C90) applied to `from` (0x479230). Then a null result is zero, else it's normalised
// (0x498B70) and scaled (0x47ECD0) to (|to| − |from|) × t' + |from| (each √ of 0x478EA0), t' the
// unclamped t kept to 0..1 again.
Gear::Vec3 vecBlendRotate(const Gear::Vec3& from, const Gear::Vec3& to, f32 t, bool clamp);

// 812 (0x652DE0 -> 0xB6C220): vecBlendRotate(from, to, t, clamped) into `out`
void MTH_VecBlendRotate(const Gear::Vec3* from, const Gear::Vec3* to, f32 t, Gear::Vec3* out);

// MTH's angle between two vectors (0xB67030, its arguments in XMM0..XMM2), as MOTION's mode-2 drive
// reads a hinge's target from the animation (0x7264D0). Built with -ffp-contract=off.
// 0xB67030: the angle from `a` to `b` (their w lanes cleared), signed by (a × b)·axis: the cosine
// (a·b)/√(|a|²·|b|²) (the four sums (x + y) + z through a transpose; the rsqrtps refined), clamped
// to [−1, 1] (MINPS, MAXPS), its arccosine (Math/Float.h; π − acos(|c|) for a negative c), the sign
// bit of the triple product XORed in (so −0 negates too)
f32 vecAngle(const Gear::Vec3& a, const Gear::Vec3& b, const Gear::Vec3& axis);

// 0xB6BCD0 (MTH_VecAngle's, AI native 810; MOTION's repulsive zones, 0x79D7D0): the angle from
// `a` to `b` in scalar code: p = |a|²·|b|² (each (x² + y²) + z², 0x478EA0), the cosine (a·b)/√p
// (the dot (a.y·b.y + a.x·b.x) + a.z·b.z, 0x47EC50) when −p < 0, else 0 (π/2 for a zero vector),
// clamped to [−1, 1] (a NaN to 1), its __libm_sse2_acosf, negated when (a × b)·axis < 0 (the cross
// 0x498B10's, the dot summed (x + y) + z)
f32 vecSignedAngle(const Gear::Vec3& a, const Gear::Vec3& b, const Gear::Vec3& axis);

// MTH: the LyN transform block and the vector helpers the physics code calls, with the exe's
// operation order so that results match bit for bit (the exe does these in SSE single precision;
// mth/*.cpp and the physics files are built with -ffp-contract=off, see CMakeLists.txt).
// An object's transform (0x90 bytes; the same block as obj::Transform, zd_Transform_Serialize
// 0x51A400): rows are the local axes. JD4 MTH_tt_TrMatrix.
struct TrMatrix {
    // The block's layout: four rows of four floats each (row i = m[4i..4i+2] is axis i, the fourth lane unused)
    static constexpr int kRowStride = 4;
    static constexpr int kElementCount = 16;

    // Bit 0 of `flags`: the axes carry a scale
    static constexpr u32 kScaledFlag = 1;

    // +0x00: axes with scale (row i = m[4i..4i+2])
    f32 m[kElementCount] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    // +0x40: the same without scale
    f32 r[kElementCount] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    Gear::Vec3 t;     // +0x80
    u32 flags = 0;    // +0x8C: bit 0 scaled

    bool scaled() const { return (flags & kScaledFlag) != 0; }

    Gear::Vec3 axis(int i) const { return {m[kRowStride * i], m[kRowStride * i + 1], m[kRowStride * i + 2]}; }

    // From the engine's column-major matrix (columns are the axes). Scaled when an axis isn't unit
    // length (to 1e-5); the rotation block is then the normalised axes.
    static TrMatrix fromMat4(const Gear::Mat4& matrix);
    Gear::Mat4 toMat4() const;
};

// 0x479230: v.x·X + v.y·Y + v.z·Z with the scaled axes.
Gear::Vec3 mulVector(const TrMatrix& transform, Gear::Vec3 v);

// 0x479230 then + t (0x498AD0).
Gear::Vec3 mulPoint(const TrMatrix& transform, Gear::Vec3 point);

// 0x4E3CC0 (MATH_InvertMatrix): the rotation transposed; the scaled part by cofactors when scaled
// (else a copy of the rotation); t' = −t through the result.
TrMatrix invert(const TrMatrix& transform);

// 0x4B5C50: the scale matrix's diagonal (the scaled axes against the rotation's), 1 unscaled.
Gear::Vec3 scaleOf(const TrMatrix& transform);

// 0xB649C0: unscaled, or a uniform scale without shear (1e-7).
bool uniformScale(const TrMatrix& transform);

// 0x62FD20: drop the scale (the flag, and the axes back to the rotation).
void dropScale(TrMatrix& transform);

// Vector helpers in the exe's order.
f32 lengthSq(Gear::Vec3 v);                           // 0x478EA0: (x·x + y·y) + z·z
Gear::Vec3 normalized(Gear::Vec3 v);                  // 0x498B70 / 0x498C00: v·(1/|v|), 0 when |v| is 0
Gear::Vec3 cross(Gear::Vec3 a, Gear::Vec3 b);         // 0x498B10
f32 dot(Gear::Vec3 a, Gear::Vec3 b);                  // inline (x·x' + y·y') + z·z'
bool isZero(Gear::Vec3 v);                            // 0x498C90: every component ±0
bool isNearZero(Gear::Vec3 v, f32 eps);               // 0x498CB0: every |component| ≤ eps
bool isNear(Gear::Vec3 a, Gear::Vec3 b, f32 eps);     // 0x4CDE40: every |a − b| ≤ eps
f32 distance(Gear::Vec3 a, Gear::Vec3 b);             // 0x479410: √((ay−by)² + (ax−bx)² + (az−bz)²)

}  // namespace LyN::Math
