#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Abi/Handles.h"
#include "Rabbids/Library/Library.h"

// Vector (header): the gamecode's vector helpers and curve helpers, with the DLL's exact conventions and operation
// order. The vector part is the DLL's own maths, each function citing its address: the signed and unsigned angle of two
// vectors, the projection on a line and on a plane, a rotation about an axis, a spherical lerp, the closest point of a
// segment, a line against a plane, two segments crossing on the screen. The curve part is `curveGet` / `evalCurve`
// (a curve field of the data, evaluated through MTH_FloatCurve, ABI 746) and `moveToward`. Free inline functions,
// no classes and no table slots. The matrix side of the same maths is Rabbids/Math/Matrix.h. Specified in
// docs/player.md and docs/formats/motion.md.
// Was: Vector.h, Curves.h

namespace Rabbids {

// The vector helpers the gamecode's controller uses, with their exact conventions.
// The signed angle from a to b (rad): acos of the normalised dot, negative when axis·(a×b) < 0,
// so counter-clockwise about the axis is positive. A zero vector gives π/2. MTH_VecAngle (ABI
// 810, exe 0xB6BCD0) and the DLL's FUN_10300540 compute the same.
inline f32 vecAngle(Gear::Vec3 a, Gear::Vec3 b, Gear::Vec3 axis) {
    const f32 lengthProduct = Gear::dot(a, a) * Gear::dot(b, b);
    f32 cosine = -lengthProduct < 0.0f ? Gear::dot(a, b) / std::sqrt(lengthProduct) : 0.0f;

    cosine = std::fmin(1.0f, std::fmax(-1.0f, cosine));
    const f32 angle = std::acos(cosine);

    return Gear::dot(Gear::cross(a, b), axis) < 0.0f ? -angle : angle;
}

// The unsigned angle between a and b (rad), FUN_1006EA50: p = |b|²·|a|² (b's first); when −p < 0,
// c = dot / √p, 0 from c ≥ 1, π from c ≤ −1, else acos(c); a zero vector gives acos(0) = π/2.
inline f32 vecAngleUnsigned(Gear::Vec3 a, Gear::Vec3 b) {
    constexpr f32 kPi = 3.1415927f;
    const f32 p = Gear::dot(b, b) * Gear::dot(a, a);
    if (!(-p < 0.0f)) return std::acos(0.0f);

    const f32 c = Gear::dot(a, b) / std::sqrt(p);
    if (1.0f <= c) return 0.0f;
    if (c <= -1.0f) return kPi;

    return std::acos(c);
}

// FUN_10300F50: the point projected onto the line through a and b: u = (b − a)/|b − a| (0 for a
// zero length), t = ((e.y − a.y)·u.y + (e.x − a.x)·u.x) + (e.z − a.z)·u.z, a + u·t.
inline Gear::Vec3 projectOnLine(Gear::Vec3 e, Gear::Vec3 a, Gear::Vec3 b) {
    const Gear::Vec3 span = b - a;
    const f32 spanLength = std::sqrt(Gear::dot(span, span));
    const Gear::Vec3 u = spanLength == 0.0f ? Gear::Vec3{} : span * (1.0f / spanLength);
    const f32 t = ((e.y - a.y) * u.y + (e.x - a.x) * u.x) + (e.z - a.z) * u.z;

    return a + u * t;
}

// v rotated about the axis by `angle`, clockwise (the sine term is (perp × axis)): MTH_VecRotate
// (ABI 830, exe 0xB6C9A0) and the DLL's FUN_10301500. A counter-clockwise turn by θ is
// rotateCW(v, -θ, axis).
inline Gear::Vec3 rotateCW(Gear::Vec3 v, f32 angle, Gear::Vec3 axis) {
    const f32 axisLen2 = Gear::dot(axis, axis);
    const Gear::Vec3 alongAxis = axis * (Gear::dot(axis, v) / axisLen2);
    const Gear::Vec3 perpendicular = v - alongAxis;
    const Gear::Vec3 unitAxis = axisLen2 == 0.0f ? Gear::Vec3{} : axis * (1.0f / std::sqrt(axisLen2));

    return perpendicular * std::cos(angle) + Gear::cross(perpendicular, unitAxis) * std::sin(angle) + alongAxis;
}

// FUN_103006B0: `from` turned toward `to` by t of the angle between them, about from × to (a
// quaternion's matrix, FUN_102FF480), its length the lerp of theirs; t clamped to 0..1 with
// `clamp` (the length's lerp always clamps). A zero `from` gives `to` at t of its length; a zero
// `to`, `from`. Opposite vectors turn about (0, from.z, −from.y), or (−from.z, 0, from.x) when that
// is near zero.
inline Gear::Vec3 vecSlerp(Gear::Vec3 from, Gear::Vec3 to, f32 t, bool clamp) {
    constexpr f32 kNullEpsilon = 1e-07f;      // a vector within this on every component is null
    constexpr f32 kParallelEpsilon = 1e-05f;  // from × to within this: the vectors are parallel or opposite
    constexpr f32 kNearZeroAxis = 0.001f;     // from.y and from.z within this: the first opposite axis is null

    auto clampBetween = [](f32 value, f32 low, f32 high) {
        if (value < low) return low;
        if (high < value) return high;

        return value;
    };

    if (clamp) t = clampBetween(t, 0.0f, 1.0f);

    auto isNull = [](Gear::Vec3 vector, f32 epsilon) {
        return std::fabs(vector.x) <= epsilon && std::fabs(vector.y) <= epsilon && std::fabs(vector.z) <= epsilon;
    };

    Gear::Vec3 turned;
    if (isNull(from, kNullEpsilon) && !isNull(to, kNullEpsilon)) {
        turned = to;
    } else if (isNull(to, kNullEpsilon)) {
        turned = from;
    } else {
        // The axis: from × to, or a perpendicular of from for the same or opposite directions
        const Gear::Vec3 crossProduct{
            to.z * from.y - to.y * from.z,
            from.z * to.x - from.x * to.z,
            from.x * to.y - from.y * to.x,
        };
        Gear::Vec3 axis = crossProduct;
        bool parallel = false;

        if (!isNull(crossProduct, kParallelEpsilon)) {
            // from × to is long enough: it is the axis
        } else if (0.0f < to.y * from.y + from.x * to.x + from.z * to.z) {
            turned = from;  // the same direction
            parallel = true;
        } else if (std::fabs(from.z) <= kNearZeroAxis && std::fabs(from.y) <= kNearZeroAxis) {
            axis = {-from.z, 0.0f, from.x};
        } else {
            axis = {0.0f, from.z, -from.y};
        }

        if (!parallel) {
            const f32 axisLength = std::sqrt(axis.z * axis.z + (axis.y * axis.y + axis.x * axis.x));
            const Gear::Vec3 unitAxis = axisLength == 0.0f ? Gear::Vec3{} : axis * (1.0f / axisLength);
            const f32 lengthProduct =
                (to.y * to.y + to.x * to.x + to.z * to.z) * (from.x * from.x + from.y * from.y + from.z * from.z);
            f32 cosine = -lengthProduct < 0.0f
                             ? (to.y * from.y + from.x * to.x + from.z * to.z) / std::sqrt(lengthProduct)
                             : 0.0f;

            cosine = clampBetween(cosine, -1.0f, 1.0f);
            f32 angle = std::acos(cosine);
            if (crossProduct.y * unitAxis.y + crossProduct.x * unitAxis.x + crossProduct.z * unitAxis.z < 0.0f)
                angle = -angle;

            // FUN_102FF480: the quaternion (n sin(a/2), cos(a/2))'s matrix, from as a row times it
            // (x, y, z, w the quaternion; xw, xx, zz, y2, z2 the products of the DLL's order; m0..m10 the matrix's
            // elements by their index in Gear::Mat4)
            const f32 halfAngle = angle * t * 0.5f;
            const f32 sine = std::sin(halfAngle);
            const f32 w = std::cos(halfAngle);
            const f32 x = unitAxis.x * sine;
            const f32 y = unitAxis.y * sine;
            const f32 z = unitAxis.z;
            const f32 z2 = z * sine * 2.0f;
            const f32 y2 = y * 2.0f;
            const f32 xw = x * 2.0f * w;
            const f32 xx = x * 2.0f * x;
            const f32 zz = z2 * z * sine;
            const f32 m0 = 1.0f - (zz + y2 * y);
            const f32 m1 = y2 * x + z2 * w;
            const f32 m2 = z2 * x - y2 * w;
            const f32 m4 = y2 * x - z2 * w;
            const f32 m5 = 1.0f - (zz + xx);
            const f32 m6 = z2 * y + xw;
            const f32 m8 = z2 * x + y2 * w;
            const f32 m9 = z2 * y - xw;
            const f32 m10 = 1.0f - (y2 * y + xx);

            turned = {
                from.x * m0 + from.y * m4 + from.z * m8,
                from.x * m1 + from.y * m5 + from.z * m9,
                from.x * m2 + from.y * m6 + from.z * m10,
            };
        }
    }

    // The length: |from| to |to| by t (clamped)
    if (isNull(turned, kNullEpsilon)) return {};

    const f32 fromLength = std::sqrt(from.y * from.y + from.x * from.x + from.z * from.z);
    const f32 toLength = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);

    // The nested ternary stays: through `clampBetween` the compiler schedules the clamp before the lengths' sums
    const f32 clampedT = t < 0.0f ? 0.0f : (1.0f < t ? 1.0f : t);
    const f32 resultLength = (toLength - fromLength) * clampedT + fromLength;
    const f32 turnedLength = std::sqrt(turned.y * turned.y + turned.x * turned.x + turned.z * turned.z);

    if (turnedLength == 0.0f) return {};

    const f32 inverseLength = 1.0f / turnedLength;
    return {inverseLength * turned.x * resultLength, inverseLength * turned.y * resultLength,
            inverseLength * turned.z * resultLength};
}

// FUN_10301060: the point of the segment a b nearest p: u the unit of b − a (normalised twice, as
// the DLL does), t = (p − a) · u within 0 and |b − a|, a + u t; a for a zero segment
inline Gear::Vec3 closestOnSegment(Gear::Vec3 p, Gear::Vec3 a, Gear::Vec3 b) {
    const f32 dx = b.x - a.x;
    const f32 dy = b.y - a.y;
    const f32 dz = b.z - a.z;
    const f32 segmentLength = std::sqrt((dx * dx + dy * dy) + dz * dz);

    if (segmentLength == 0.0f) return a;

    const f32 inverseLength = 1.0f / segmentLength;
    Gear::Vec3 u{inverseLength * dx, inverseLength * dy, inverseLength * dz};
    const f32 unitLength = std::sqrt((u.x * u.x + u.y * u.y) + u.z * u.z);

    if (unitLength == 0.0f) {
        u = {};
    } else {
        const f32 inverseUnitLength = 1.0f / unitLength;
        u = {inverseUnitLength * u.x, inverseUnitLength * u.y, inverseUnitLength * u.z};
    }

    const f32 t = ((p.x - a.x) * u.x + (p.y - a.y) * u.y) + (p.z - a.z) * u.z;
    f32 clampedT = t;
    if (t < 0.0f) clampedT = 0.0f;
    if (segmentLength - t < 0.0f) clampedT = segmentLength;

    return {a.x + u.x * clampedT, a.y + u.y * clampedT, a.z + u.z * clampedT};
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
    const f32 axisLength = std::sqrt((axis.x * axis.x + axis.y * axis.y) + axis.z * axis.z);
    Gear::Vec3 n{};
    if (axisLength != 0.0f) {
        const f32 inverseLength = 1.0f / axisLength;
        n = {axis.x * inverseLength, axis.y * inverseLength, axis.z * inverseLength};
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
    const f32 crossProduct = dx * ey - ex * dy;

    if (kParallel > std::fabs(crossProduct)) return false;

    const f32 t = ((p1.y - p3.y) * dx - (p1.x - p3.x) * dy) / crossProduct;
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
    if (step < std::fabs(to - from)) {
        return to - from >= 0 ? step * 1.0f + from : step * -1.0f + from;
    }

    return to;
}

}  // namespace Rabbids
