#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// Math (header): Transform, Matrix3, Aabb, V4, M34, Frame.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   math.h                             Transform, Matrix3, Aabb
//   v4.h                               V4, M34, Frame

namespace LyN::MotionLibrary {

// The vectors and transforms of MOTION's library (the "Motion" module inside ZOMBI.exe,
// 0x87xxxx-0x95xxxx; docs/formats/motion_library.md). The library works in single precision with
// SSE packed operations; each helper here names the operation order it keeps (the files that use
// them are built with -ffp-contract=off, so every product and sum rounds on its own).
using Gear::Vec3;

// A rigid transform as the library keeps it (a body's +0x20..+0x5C, a shape entry's local
// transform): the rotation's rows X, Y, Z (the axes, row vectors) and the translation T.
struct Transform {
    Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, t;

    // 0x79FA10: from the engine's 4x4 (rows X, Y, Z, T; core::Mat4's storage)
    static Transform fromMat4(const Gear::Mat4& m) {
        Transform r;
        r.x = {m.m[0], m.m[1], m.m[2]};
        r.y = {m.m[4], m.m[5], m.m[6]};
        r.z = {m.m[8], m.m[9], m.m[10]};
        r.t = {m.m[12], m.m[13], m.m[14]};

        return r;
    }

    Gear::Mat4 toMat4() const {
        Gear::Mat4 m;
        m.m[0] = x.x, m.m[1] = x.y, m.m[2] = x.z, m.m[3] = 0;
        m.m[4] = y.x, m.m[5] = y.y, m.m[6] = y.z, m.m[7] = 0;
        m.m[8] = z.x, m.m[9] = z.y, m.m[10] = z.z, m.m[11] = 0;
        m.m[12] = t.x, m.m[13] = t.y, m.m[14] = t.z, m.m[15] = 1;

        return m;
    }

    // p through the rotation, lane by lane ((p.x·X + p.y·Y) + p.z·Z): the packed order of the
    // library's point transforms
    Vec3 rotate(Vec3 p) const {
        return {(p.x * x.x + p.y * y.x) + p.z * z.x, (p.x * x.y + p.y * y.y) + p.z * z.y,
                (p.x * x.z + p.y * y.z) + p.z * z.z};
    }

    // ((p.x·X + p.y·Y) + p.z·Z) + T
    Vec3 apply(Vec3 p) const { return rotate(p) + t; }

    // v into this frame: (v·X, v·Y, v·Z), each dot (v.x·a.x + v.y·a.y) + v.z·a.z
    Vec3 rotateInverse(Vec3 v) const {
        return {(v.x * x.x + v.y * x.y) + v.z * x.z, (v.x * y.x + v.y * y.y) + v.z * y.z,
                (v.x * z.x + v.y * z.y) + v.z * z.z};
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

    static V4 splat(f32 s) { return {s, s, s, s}; }
    static V4 from(Vec3 v, f32 w = 0) { return {v.x, v.y, v.z, w}; }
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
    const f32 ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
    const f32 m = ax < ay ? ax : ay;  // MINPS
    const V4 xy = ay - ax < 0.0f ? V4{n.z, 0, -n.x, 0} : V4{0, n.z, -n.y, 0};

    return m - az < 0.0f ? xy : V4{n.y, -n.x, 0, 0};
}

// Three rows of four (a 3x3 in packed rows)
struct M34 {
    V4 r0, r1, r2;
};

// 0x88C560: out.row_i = (b[i][1]·a.r1 + b[i][0]·a.r0) + b[i][2]·a.r2 (out = b × a, row vectors)
inline M34 mulBA(const M34& a, const M34& b) {
    auto row = [&](V4 bi) { return (a.r1 * bi.yyyy() + a.r0 * bi.xxxx()) + a.r2 * bi.zzzz(); };
    return {row(b.r0), row(b.r1), row(b.r2)};
}

// v through a 3x3's rows: (r1·v.y + r0·v.x) + r2·v.z, lane by lane (M·v for a symmetric M)
inline V4 mulRows(const M34& m, V4 v) { return (m.r1 * v.yyyy() + m.r0 * v.xxxx()) + m.r2 * v.zzzz(); }

// The transpose through the UNPCKLPS / UNPCKHPS / SHUFPS sequence (the w lanes cleared)
inline M34 transpose(const M34& m) {
    return {{m.r0.x, m.r1.x, m.r2.x, 0}, {m.r0.y, m.r1.y, m.r2.y, 0}, {m.r0.z, m.r1.z, m.r2.z, 0}};
}

// Each row's products with v summed (y + x) + z, as one vector (the transposed sums of 0x953830)
inline V4 rowDots(const M34& m, V4 v) { return {(m.r0 * v).hsumYXZ(), (m.r1 * v).hsumYXZ(), (m.r2 * v).hsumYXZ(), 0}; }

// 0x8E1E30: the inverse of a 3x3 by cofactors: c0 = r1 × r2, c1 = r2 × r0, c2 = r0 × r1, the
// determinant (r0·c0) summed (y + x) + z, each row scaled by its inverse (w masked), the result
// transposed
inline M34 inverse3(const M34& m) {
    const V4 c0 = cross4(m.r1, m.r2), c1 = cross4(m.r2, m.r0), c2 = cross4(m.r0, m.r1);
    const V4 inv = (V4::splat(1.0f) / dot4(m.r0, c0)).masked();
    return transpose({c0 * inv, c1 * inv, c2 * inv});
}

// A transform in the library's packed form: the rotation's rows and the translation
struct Frame {
    V4 r0{1, 0, 0, 0}, r1{0, 1, 0, 0}, r2{0, 0, 1, 0}, t;

    static Frame from(const Transform& f) { return {V4::from(f.x), V4::from(f.y), V4::from(f.z), V4::from(f.t)}; }
    Transform toTransform() const { return {r0.xyz(), r1.xyz(), r2.xyz(), t.xyz()}; }
    M34 rotation() const { return {r0, r1, r2}; }

    // A point through it: ((r0·p.x + t) + r1·p.y) + r2·p.z (the order of 0x88C690's translation)
    V4 apply(V4 p) const { return ((r0 * p.xxxx() + t) + r1 * p.yyyy()) + r2 * p.zzzz(); }
};

// The frame with its rows' and translation's w lanes cleared (ANDPS 0xDB5B20), as the narrowphase
// routines load the pair's frames
inline Frame masked(const Frame& f) { return {f.r0.masked(), f.r1.masked(), f.r2.masked(), f.t.masked()}; }

// 0x88C690 (and its inline copy in 0x88D0B0): `local` in the frame `parent`: the rotation
// mulBA(parent, local), the translation ((P.r0·l.x + P.t) + P.r1·l.y) + P.r2·l.z
inline Frame compose(const Frame& local, const Frame& parent) {
    const M34 r = mulBA(parent.rotation(), local.rotation());
    return {r.r0, r.r1, r.r2, parent.apply(local.t)};
}

// The inverse a mesh routine forms (0x91B920): the rotation's inverse (0x8E1E30), the translation
// mulRows(inverse, −t)
inline Frame inverse(const Frame& f) {
    const M34 inv = inverse3(f.rotation());
    return {inv.r0, inv.r1, inv.r2, mulRows(inv, -f.t)};
}

}  // namespace LyN::MotionLibrary
