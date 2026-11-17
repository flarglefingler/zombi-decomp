#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// Math (header): the vectors, transforms and packed SSE-style helpers of MOTION's library.
//   Transform, Matrix3, Aabb   a rigid transform as three axis rows and a translation, a 3x3 in rows, a box
//   V4, M34, Frame             the packed four-lane vector (an XMM register), three of them as a 3x3, and a
//                              transform in that packed form, with the helpers that keep the exe's operation order
// The library works in single precision and every helper names the order of its sums and products (the files that use
// them are built with -ffp-contract=off): spec docs/formats/motion_library.md.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Was: math.h                        Transform, Matrix3, Aabb
//   Was: v4.h                          V4, M34, Frame

namespace LyN::MotionLibrary {

// The vectors and transforms of MOTION's library (the "Motion" module inside ZOMBI.exe,
// 0x87xxxx-0x95xxxx; docs/formats/motion_library.md). The library works in single precision with
// SSE packed operations; each helper here names the operation order it keeps (the files that use
// them are built with -ffp-contract=off, so every product and sum rounds on its own).
using Gear::Vec3;

// A rigid transform as the library keeps it (a body's +0x20..+0x5C, a shape entry's local
// transform): the rotation's rows X, Y, Z (the axes, row vectors) and the translation T.
struct Transform {
    Vec3 x{1, 0, 0};
    Vec3 y{0, 1, 0};
    Vec3 z{0, 0, 1};
    Vec3 t;

    // 0x79FA10: from the engine's 4x4 (rows X, Y, Z, T; core::Mat4's storage)
    static Transform fromMat4(const Gear::Mat4& matrix) {
        Transform transform;
        transform.x = {matrix.m[0], matrix.m[1], matrix.m[2]};
        transform.y = {matrix.m[4], matrix.m[5], matrix.m[6]};
        transform.z = {matrix.m[8], matrix.m[9], matrix.m[10]};
        transform.t = {matrix.m[12], matrix.m[13], matrix.m[14]};

        return transform;
    }

    Gear::Mat4 toMat4() const {
        Gear::Mat4 matrix;
        matrix.m[0] = x.x;
        matrix.m[1] = x.y;
        matrix.m[2] = x.z;
        matrix.m[3] = 0;

        matrix.m[4] = y.x;
        matrix.m[5] = y.y;
        matrix.m[6] = y.z;
        matrix.m[7] = 0;

        matrix.m[8] = z.x;
        matrix.m[9] = z.y;
        matrix.m[10] = z.z;
        matrix.m[11] = 0;

        matrix.m[12] = t.x;
        matrix.m[13] = t.y;
        matrix.m[14] = t.z;
        matrix.m[15] = 1;

        return matrix;
    }

    // point through the rotation, lane by lane ((point.x·X + point.y·Y) + point.z·Z): the packed order of the
    // library's point transforms
    Vec3 rotate(Vec3 point) const {
        return {(point.x * x.x + point.y * y.x) + point.z * z.x, (point.x * x.y + point.y * y.y) + point.z * z.y,
                (point.x * x.z + point.y * y.z) + point.z * z.z};
    }

    // ((point.x·X + point.y·Y) + point.z·Z) + T
    Vec3 apply(Vec3 point) const { return rotate(point) + t; }

    // direction into this frame: (direction·X, direction·Y, direction·Z), each dot
    // (direction.x·a.x + direction.y·a.y) + direction.z·a.z
    Vec3 rotateInverse(Vec3 direction) const {
        return {(direction.x * x.x + direction.y * x.y) + direction.z * x.z,
                (direction.x * y.x + direction.y * y.y) + direction.z * y.z,
                (direction.x * z.x + direction.y * z.y) + direction.z * z.z};
    }
};

// Lane-wise helpers, in the order the packed code computes them
inline Vec3 mul(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

inline Vec3 neg(Vec3 a) { return {-a.x, -a.y, -a.z}; }

// The packed dot product the library sums as (y + x) + z (docs/formats/motion_library.md 4.3)
inline f32 dotYXZ(Vec3 a, Vec3 b) { return (a.y * b.y + a.x * b.x) + a.z * b.z; }

// ... and as (x + y) + z
inline f32 dotXYZ(Vec3 a, Vec3 b) { return (a.x * b.x + a.y * b.y) + a.z * b.z; }

// a × b lane by lane: (a.y·b.z − a.z·b.y, a.z·b.x − a.x·b.z, a.x·b.y − a.y·b.x)
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// A 3x3 in rows (an inertia, a rotation: the library keeps them as three rows of four)
struct Matrix3 {
    Vec3 row[3];
};

// An axis-aligned box (a proxy's +4..+0x18)
struct Aabb {
    Vec3 min, max;
};

// The library's packed four-lane vectors (an XMM register: MULPS, ADDPS, SHUFPS...). Each operation
// here is one instruction lane by lane, so code written with them keeps the exe's operation order
// (built with -ffp-contract=off). The w lane follows the same arithmetic; the library masks it off
// (0xDB5B20) where it loads vectors from bodies.
struct V4 {
    f32 x = 0, y = 0, z = 0, w = 0;

    static V4 splat(f32 value) { return {value, value, value, value}; }
    static V4 from(Vec3 vector, f32 w = 0) { return {vector.x, vector.y, vector.z, w}; }
    Vec3 xyz() const { return {x, y, z}; }

    friend V4 operator+(V4 a, V4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }  // ADDPS
    friend V4 operator-(V4 a, V4 b) { return {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w}; }  // SUBPS
    friend V4 operator*(V4 a, V4 b) { return {a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w}; }  // MULPS
    friend V4 operator/(V4 a, V4 b) { return {a.x / b.x, a.y / b.y, a.z / b.z, a.w / b.w}; }  // DIVPS
    V4 operator-() const { return {-x, -y, -z, -w}; }  // XORPS with the sign mask

    // SHUFPS v, v, 0xC9 / 0xD2: (y, z, x, w) / (z, x, y, w)
    V4 yzx() const { return {y, z, x, w}; }
    V4 zxy() const { return {z, x, y, w}; }
    V4 xxxx() const { return splat(x); }
    V4 yyyy() const { return splat(y); }
    V4 zzzz() const { return splat(z); }
    V4 wwww() const { return splat(w); }

    // The masked load: w cleared
    V4 masked() const { return {x, y, z, 0}; }

    // The horizontal sum the library takes as (y + x) + z, splat
    V4 sumYXZ() const { return splat((y + x) + z); }
    f32 hsumYXZ() const { return (y + x) + z; }
};

inline V4 sqrt4(V4 a) { return {std::sqrt(a.x), std::sqrt(a.y), std::sqrt(a.z), std::sqrt(a.w)}; }  // SQRTPS

// MINPS / MAXPS: the second operand when the comparison fails (a NaN included)
inline V4 min4(V4 a, V4 b) {
    return {a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y, a.z < b.z ? a.z : b.z, a.w < b.w ? a.w : b.w};
}

inline V4 max4(V4 a, V4 b) {
    return {a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y, a.z > b.z ? a.z : b.z, a.w > b.w ? a.w : b.w};
}

inline V4 abs4(V4 a) { return {std::fabs(a.x), std::fabs(a.y), std::fabs(a.z), std::fabs(a.w)}; }  // ANDPS 0x7FFFFFFF

// a × b as the library forms it: a.yzx · b.zxy − a.zxy · b.yzx (lane x: a.y·b.z − a.z·b.y). Every
// cross product the library computes is this one for some order of its operands (the products'
// operands commute, the difference's don't)
inline V4 cross4(V4 a, V4 b) { return a.yzx() * b.zxy() - a.zxy() * b.yzx(); }

// The dot product summed (y + x) + z and splat (MULPS, then the three shuffled ADDPS)
inline V4 dot4(V4 a, V4 b) { return (a * b).sumYXZ(); }

inline f32 dot3(V4 a, V4 b) { return (a * b).hsumYXZ(); }

// CMPLTPS a, b per lane, then a select: m ? t : f
inline V4 selectLess(V4 a, V4 b, V4 t, V4 f) {
    return {a.x < b.x ? t.x : f.x, a.y < b.y ? t.y : f.y, a.z < b.z ? t.z : f.z, a.w < b.w ? t.w : f.w};
}

// 0x90A130: a vector perpendicular to n from its two largest components: (0, z, −y) when |x| is
// the smallest, (z, 0, −x) when |y| is, (y, −x, 0) when |z| is (|z| not above min(|x|, |y|))
inline V4 perpendicular(V4 n) {
    const f32 absX = std::fabs(n.x);
    const f32 absY = std::fabs(n.y);
    const f32 absZ = std::fabs(n.z);
    const f32 smallerOfXY = absX < absY ? absX : absY;  // MINPS
    const V4 xOrYAxisFree = absY - absX < 0.0f ? V4{n.z, 0, -n.x, 0} : V4{0, n.z, -n.y, 0};

    return smallerOfXY - absZ < 0.0f ? xOrYAxisFree : V4{n.y, -n.x, 0, 0};
}

// Three rows of four (a 3x3 in packed rows)
struct M34 {
    V4 r0, r1, r2;
};

// 0x88C560: out.row_i = (b[i][1]·a.r1 + b[i][0]·a.r0) + b[i][2]·a.r2 (out = b × a, row vectors)
inline M34 mulBA(const M34& a, const M34& b) {
    auto rowOfProduct = [&](V4 rowOfB) { return (a.r1 * rowOfB.yyyy() + a.r0 * rowOfB.xxxx()) + a.r2 * rowOfB.zzzz(); };
    return {rowOfProduct(b.r0), rowOfProduct(b.r1), rowOfProduct(b.r2)};
}

// v through a 3x3's rows: (r1·v.y + r0·v.x) + r2·v.z, lane by lane (M·v for a symmetric M)
inline V4 mulRows(const M34& matrix, V4 vector) {
    return (matrix.r1 * vector.yyyy() + matrix.r0 * vector.xxxx()) + matrix.r2 * vector.zzzz();
}

// The transpose through the UNPCKLPS / UNPCKHPS / SHUFPS sequence (the w lanes cleared)
inline M34 transpose(const M34& matrix) {
    return {{matrix.r0.x, matrix.r1.x, matrix.r2.x, 0},
            {matrix.r0.y, matrix.r1.y, matrix.r2.y, 0},
            {matrix.r0.z, matrix.r1.z, matrix.r2.z, 0}};
}

// Each row's products with v summed (y + x) + z, as one vector (the transposed sums of 0x953830)
inline V4 rowDots(const M34& matrix, V4 vector) {
    return {(matrix.r0 * vector).hsumYXZ(), (matrix.r1 * vector).hsumYXZ(), (matrix.r2 * vector).hsumYXZ(), 0};
}

// 0x8E1E30: the inverse of a 3x3 by cofactors: c0 = r1 × r2, c1 = r2 × r0, c2 = r0 × r1, the
// determinant (r0·c0) summed (y + x) + z, each row scaled by its inverse (w masked), the result
// transposed
inline M34 inverse3(const M34& matrix) {
    const V4 cofactor0 = cross4(matrix.r1, matrix.r2);
    const V4 cofactor1 = cross4(matrix.r2, matrix.r0);
    const V4 cofactor2 = cross4(matrix.r0, matrix.r1);
    const V4 inverseDeterminant = (V4::splat(1.0f) / dot4(matrix.r0, cofactor0)).masked();

    return transpose({cofactor0 * inverseDeterminant, cofactor1 * inverseDeterminant, cofactor2 * inverseDeterminant});
}

// A transform in the library's packed form: the rotation's rows and the translation
struct Frame {
    V4 r0{1, 0, 0, 0};
    V4 r1{0, 1, 0, 0};
    V4 r2{0, 0, 1, 0};
    V4 t;

    static Frame from(const Transform& transform) {
        return {V4::from(transform.x), V4::from(transform.y), V4::from(transform.z), V4::from(transform.t)};
    }

    Transform toTransform() const { return {r0.xyz(), r1.xyz(), r2.xyz(), t.xyz()}; }

    M34 rotation() const { return {r0, r1, r2}; }

    // A point through it: ((r0·p.x + t) + r1·p.y) + r2·p.z (the order of 0x88C690's translation)
    V4 apply(V4 point) const { return ((r0 * point.xxxx() + t) + r1 * point.yyyy()) + r2 * point.zzzz(); }
};

// The frame with its rows' and translation's w lanes cleared (ANDPS 0xDB5B20), as the narrowphase
// routines load the pair's frames
inline Frame masked(const Frame& frame) {
    return {frame.r0.masked(), frame.r1.masked(), frame.r2.masked(), frame.t.masked()};
}

// 0x88C690 (and its inline copy in 0x88D0B0): `local` in the frame `parent`: the rotation
// mulBA(parent, local), the translation ((P.r0·l.x + P.t) + P.r1·l.y) + P.r2·l.z
inline Frame compose(const Frame& local, const Frame& parent) {
    const M34 rotation = mulBA(parent.rotation(), local.rotation());

    return {rotation.r0, rotation.r1, rotation.r2, parent.apply(local.t)};
}

// The inverse a mesh routine forms (0x91B920): the rotation's inverse (0x8E1E30), the translation
// mulRows(inverse, −t)
inline Frame inverse(const Frame& frame) {
    const M34 inverseRotation = inverse3(frame.rotation());

    return {inverseRotation.r0, inverseRotation.r1, inverseRotation.r2, mulRows(inverseRotation, -frame.t)};
}

}  // namespace LyN::MotionLibrary
