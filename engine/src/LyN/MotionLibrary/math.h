#pragma once

#include "Gear/Math/Math.h"

// The vectors and transforms of MOTION's library (the "Motion" module inside ZOMBI.exe,
// 0x87xxxx-0x95xxxx; docs/formats/motion_library.md). The library works in single precision with
// SSE packed operations; each helper here names the operation order it keeps (the files that use
// them are built with -ffp-contract=off, so every product and sum rounds on its own).
namespace LyN::MotionLibrary {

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

}  // namespace LyN::MotionLibrary
