#pragma once

#include "Gear/Math/Math.h"

// MTH: the LyN transform block and the vector helpers the physics code calls, with the exe's
// operation order so that results match bit for bit (the exe does these in SSE single precision;
// mth/*.cpp and the physics files are built with -ffp-contract=off, see CMakeLists.txt).
namespace LyN::Math {

// An object's transform (0x90 bytes; the same block as obj::Transform, zd_Transform_Serialize
// 0x51A400): rows are the local axes. JD4 MTH_tt_TrMatrix.
struct TrMatrix {
    f32 m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // +0x00: axes with scale (row i = m[4i..4i+2])
    f32 r[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // +0x40: the same without scale
    Gear::Vec3 t;                                                   // +0x80
    u32 flags = 0;                                                  // +0x8C: bit 0 scaled

    bool scaled() const { return (flags & 1) != 0; }
    Gear::Vec3 axis(int i) const { return {m[4 * i], m[4 * i + 1], m[4 * i + 2]}; }

    // From the engine's column-major matrix (columns are the axes). Scaled when an axis isn't unit
    // length (to 1e-5); the rotation block is then the normalised axes.
    static TrMatrix fromMat4(const Gear::Mat4& a);
    Gear::Mat4 toMat4() const;
};

// 0x479230: v.x·X + v.y·Y + v.z·Z with the scaled axes.
Gear::Vec3 mulVector(const TrMatrix& a, Gear::Vec3 v);

// 0x479230 then + t (0x498AD0).
Gear::Vec3 mulPoint(const TrMatrix& a, Gear::Vec3 p);

// 0x4E3CC0 (MATH_InvertMatrix): the rotation transposed; the scaled part by cofactors when scaled
// (else a copy of the rotation); t' = −t through the result.
TrMatrix invert(const TrMatrix& a);

// 0x4B5C50: the scale matrix's diagonal (the scaled axes against the rotation's), 1 unscaled.
Gear::Vec3 scaleOf(const TrMatrix& a);

// 0xB649C0: unscaled, or a uniform scale without shear (1e-7).
bool uniformScale(const TrMatrix& a);

// 0x62FD20: drop the scale (the flag, and the axes back to the rotation).
void dropScale(TrMatrix& a);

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
