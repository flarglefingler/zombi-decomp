#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Abi/Handles.h"
#include "Rabbids/Library/Library.h"

// Vector (header): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Vector.h                           (no class of its own)
//   Curves.h                           (no class of its own)

namespace Rabbids {

// The vector helpers the gamecode's controller uses, with their exact conventions.
// The signed angle from a to b (rad): acos of the normalised dot, negative when axis·(a×b) < 0,
// so counter-clockwise about the axis is positive. A zero vector gives π/2. MTH_VecAngle (ABI
// 810, exe 0xB6BCD0) and the DLL's FUN_10300540 compute the same.
inline f32 vecAngle(Gear::Vec3 a, Gear::Vec3 b, Gear::Vec3 axis) {
    const f32 lengths = Gear::dot(a, a) * Gear::dot(b, b);
    f32 c = -lengths < 0.0f ? Gear::dot(a, b) / std::sqrt(lengths) : 0.0f;
    c = std::fmin(1.0f, std::fmax(-1.0f, c));
    const f32 angle = std::acos(c);

    return Gear::dot(Gear::cross(a, b), axis) < 0.0f ? -angle : angle;
}

// The unsigned angle between a and b (rad), FUN_1006EA50: p = |b|²·|a|² (b's first); when −p < 0,
// c = dot / √p, 0 from c ≥ 1, π from c ≤ −1, else acos(c); a zero vector gives acos(0) = π/2.
inline f32 vecAngleUnsigned(Gear::Vec3 a, Gear::Vec3 b) {
    const f32 p = Gear::dot(b, b) * Gear::dot(a, a);
    if (!(-p < 0.0f)) return std::acos(0.0f);
    const f32 c = Gear::dot(a, b) / std::sqrt(p);
    if (1.0f <= c) return 0.0f;
    if (c <= -1.0f) return 3.1415927f;

    return std::acos(c);
}

// FUN_10300F50: the point projected onto the line through a and b: u = (b − a)/|b − a| (0 for a
// zero length), t = ((e.y − a.y)·u.y + (e.x − a.x)·u.x) + (e.z − a.z)·u.z, a + u·t.
inline Gear::Vec3 projectOnLine(Gear::Vec3 e, Gear::Vec3 a, Gear::Vec3 b) {
    const Gear::Vec3 v = b - a;
    const f32 len = std::sqrt(Gear::dot(v, v));
    const Gear::Vec3 u = len == 0.0f ? Gear::Vec3{} : v * (1.0f / len);
    const f32 t = ((e.y - a.y) * u.y + (e.x - a.x) * u.x) + (e.z - a.z) * u.z;

    return a + u * t;
}

// v rotated about the axis by `angle`, clockwise (the sine term is (perp × axis)): MTH_VecRotate
// (ABI 830, exe 0xB6C9A0) and the DLL's FUN_10301500. A counter-clockwise turn by θ is
// rotateCW(v, -θ, axis).
inline Gear::Vec3 rotateCW(Gear::Vec3 v, f32 angle, Gear::Vec3 axis) {
    const f32 axisLen2 = Gear::dot(axis, axis);
    const Gear::Vec3 para = axis * (Gear::dot(axis, v) / axisLen2);
    const Gear::Vec3 perp = v - para;
    const Gear::Vec3 unit = axisLen2 == 0.0f ? Gear::Vec3{} : axis * (1.0f / std::sqrt(axisLen2));

    return perp * std::cos(angle) + Gear::cross(perp, unit) * std::sin(angle) + para;
}

// FUN_103006B0: `from` turned toward `to` by t of the angle between them, about from × to (a
// quaternion's matrix, FUN_102FF480), its length the lerp of theirs; t clamped to 0..1 with
// `clamp` (the length's lerp always clamps). A zero `from` gives `to` at t of its length; a zero
// `to`, `from`. Opposite vectors turn about (0, from.z, −from.y), or (−from.z, 0, from.x) when that
// is near zero.
inline Gear::Vec3 vecSlerp(Gear::Vec3 from, Gear::Vec3 to, f32 t, bool clamp) {
    if (clamp) t = t < 0.0f ? 0.0f : (1.0f < t ? 1.0f : t);
    auto isNull = [](Gear::Vec3 v, f32 e) { return std::fabs(v.x) <= e && std::fabs(v.y) <= e && std::fabs(v.z) <= e; };
    Gear::Vec3 r;
    if (isNull(from, 1e-07f) && !isNull(to, 1e-07f)) {
        r = to;
    } else if (isNull(to, 1e-07f)) {
        r = from;
    } else {
        const Gear::Vec3 c{to.z * from.y - to.y * from.z, from.z * to.x - from.x * to.z, from.x * to.y - from.y * to.x};
        Gear::Vec3 axis = c;
        bool parallel = false;

        if (!isNull(c, 1e-05f)) {
        } else if (0.0f < to.y * from.y + from.x * to.x + from.z * to.z) {
            r = from;  // the same direction
            parallel = true;
        } else if (std::fabs(from.z) <= 0.001f && std::fabs(from.y) <= 0.001f) {
            axis = {-from.z, 0.0f, from.x};
        } else {
            axis = {0.0f, from.z, -from.y};
        }

        if (!parallel) {
            const f32 al = std::sqrt(axis.z * axis.z + (axis.y * axis.y + axis.x * axis.x));
            const Gear::Vec3 n = al == 0.0f ? Gear::Vec3{} : axis * (1.0f / al);
            const f32 lengths =
                (to.y * to.y + to.x * to.x + to.z * to.z) * (from.x * from.x + from.y * from.y + from.z * from.z);
            f32 d = -lengths < 0.0f ? (to.y * from.y + from.x * to.x + from.z * to.z) / std::sqrt(lengths) : 0.0f;

            d = d < -1.0f ? -1.0f : (1.0f < d ? 1.0f : d);
            f32 angle = std::acos(d);
            if (c.y * n.y + c.x * n.x + c.z * n.z < 0.0f) angle = -angle;

            // FUN_102FF480: the quaternion (n sin(a/2), cos(a/2))'s matrix, from as a row times it
            const f32 h = angle * t * 0.5f;
            const f32 sn = std::sin(h), w = std::cos(h);
            const f32 x = n.x * sn, y = n.y * sn, z = n.z;
            const f32 z2 = z * sn * 2.0f, y2 = y * 2.0f, xw = x * 2.0f * w, xx = x * 2.0f * x, zz = z2 * z * sn;
            const f32 m0 = 1.0f - (zz + y2 * y), m1 = y2 * x + z2 * w, m2 = z2 * x - y2 * w;
            const f32 m4 = y2 * x - z2 * w, m5 = 1.0f - (zz + xx), m6 = z2 * y + xw;
            const f32 m8 = z2 * x + y2 * w, m9 = z2 * y - xw, m10 = 1.0f - (y2 * y + xx);

            r = {from.x * m0 + from.y * m4 + from.z * m8, from.x * m1 + from.y * m5 + from.z * m9,
                 from.x * m2 + from.y * m6 + from.z * m10};
        }
    }

    // The length: |from| to |to| by t (clamped)
    if (isNull(r, 1e-07f)) return {};
    const f32 lf = std::sqrt(from.y * from.y + from.x * from.x + from.z * from.z);
    const f32 lt = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
    const f32 tc = t < 0.0f ? 0.0f : (1.0f < t ? 1.0f : t);
    const f32 len = (lt - lf) * tc + lf;
    const f32 rl = std::sqrt(r.y * r.y + r.x * r.x + r.z * r.z);

    if (rl == 0.0f) return {};
    const f32 inv = 1.0f / rl;
    return {inv * r.x * len, inv * r.y * len, inv * r.z * len};
}

// FUN_10301060: the point of the segment a b nearest p: u the unit of b − a (normalised twice, as
// the DLL does), t = (p − a) · u within 0 and |b − a|, a + u t; a for a zero segment
inline Gear::Vec3 closestOnSegment(Gear::Vec3 p, Gear::Vec3 a, Gear::Vec3 b) {
    const f32 dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
    const f32 len = std::sqrt((dx * dx + dy * dy) + dz * dz);
    if (len == 0.0f) return a;
    const f32 inv = 1.0f / len;
    Gear::Vec3 u{inv * dx, inv * dy, inv * dz};
    const f32 l2 = std::sqrt((u.x * u.x + u.y * u.y) + u.z * u.z);

    if (l2 == 0.0f) {
        u = {};
    } else {
        const f32 k = 1.0f / l2;
        u = {k * u.x, k * u.y, k * u.z};
    }

    const f32 t = ((p.x - a.x) * u.x + (p.y - a.y) * u.y) + (p.z - a.z) * u.z;
    f32 tc = t;
    if (t < 0.0f) tc = 0.0f;
    if (len - t < 0.0f) tc = len;

    return {a.x + u.x * tc, a.y + u.y * tc, a.z + u.z * tc};
}

// FUN_103018B0: where the line p + d t meets the plane through q of normal n, when d isn't parallel
// to it (|n · d| > 1e-7); true when t is within 0 and 1 (out is written whatever t)
inline bool linePlaneHit(Gear::Vec3* out, Gear::Vec3 p, Gear::Vec3 d, Gear::Vec3 q, Gear::Vec3 n) {
    const f32 denom = (n.x * d.x + n.y * d.y) + n.z * d.z;
    if (!(1e-07f < std::fabs(denom))) return false;
    const f32 t = (((q.y * n.y + q.x * n.x) + q.z * n.z) - ((p.x * n.x + p.y * n.y) + p.z * n.z)) / denom;
    *out = {p.x + d.x * t, p.y + d.y * t, p.z + d.z * t};

    return 0.0f <= t && t <= 1.0f;
}

// FUN_103012D0: p with its component along the axis taken off: n = axis / |axis| (as axis · (1 / |axis|), (0, 0, 0)
// for a zero length), d = (p.x n.x + p.y n.y) + p.z n.z, p − n d: p projected onto the plane of normal `axis`.
inline Gear::Vec3 projectOnPlane(Gear::Vec3 p, Gear::Vec3 axis) {
    const f32 len = std::sqrt((axis.x * axis.x + axis.y * axis.y) + axis.z * axis.z);
    Gear::Vec3 n{};
    if (len != 0.0f) {
        const f32 inv = 1.0f / len;
        n = {axis.x * inv, axis.y * inv, axis.z * inv};
    }

    const f32 d = (p.x * n.x + p.y * n.y) + p.z * n.z;
    return {p.x - d * n.x, p.y - d * n.y, p.z - d * n.z};
}

// FUN_103017D0: where the segment p1 p2 crosses the segment p3 p4, on the screen: with d = p2 − p1 and
// e = p4 − p3, the cross product c = d.x e.y − e.x d.y (parallel when |c| is under 1e-7) and
// t = ((p1.y − p3.y) d.x − (p1.x − p3.x) d.y) / c along p3 p4, which must be within 0 and 1 (the position along
// p1 p2 is not tested: the line through p1 p2 is what crosses); then out = p3 + e t, as e t + p3. out is
// written only for a hit.
inline bool segmentCross2D(Gear::Vec2* out, Gear::Vec2 p1, Gear::Vec2 p2, Gear::Vec2 p3, Gear::Vec2 p4) {
    constexpr f32 kParallel = 1e-07f;  // 0x1031AED0
    const f32 dx = p2.x - p1.x;
    const f32 dy = p2.y - p1.y;
    const f32 ex = p4.x - p3.x;
    const f32 ey = p4.y - p3.y;
    const f32 c = dx * ey - ex * dy;

    if (kParallel > std::fabs(c)) return false;
    const f32 t = ((p1.y - p3.y) * dx - (p1.x - p3.x) * dy) / c;
    if (0.0f > t) return false;
    if (t > 1.0f) return false;
    *out = {ex * t + p3.x, ey * t + p3.y};

    return true;
}

// The gamecode's curves: a curve field's curve (ai::EngineInterface::curveGet, a stand-in for
// the engine resolving it when it applies the .reflx), evaluated with MTH_FloatCurve (ABI 746,
// exe 0xB61450: k3d::Curve::evaluate) and measured with MTH_FloatCurveMaxXGet / MaxYGet (748 /
// 749).
// Null for key 0 or a curve that can't be read.
inline MathCurve* curveGet(u32 key) { return g_ai_EngineInterface->curveGet(key); }

// MTH_FloatCurve on a curve the data may leave null: the gamecode tests the handle first and
// uses a fixed value instead (`ifNull`).
inline f32 evalCurve(MathCurve* curve, f32 x, f32 ifNull) {
    return curve ? g_AIFunctionTable->MTH_FloatCurve(curve, x) : ifNull;
}

// FUN_100113d0: `from` moved toward `to` by at most `step`.
inline f32 moveToward(f32 from, f32 to, f32 step) {
    if (step < std::fabs(to - from)) return to - from >= 0 ? step * 1.0f + from : step * -1.0f + from;
    return to;
}

}  // namespace Rabbids
