#pragma once

#include <cmath>

#include "Gear/Math/Math.h"

// Pilot's four-lane vector and its geometric tests. Vec4 is the vector every Pilot file uses (positions,
// directions, vertices); dot, length, cross, nearlyEqual and normalizeNewton are the inline lane arithmetic
// the exe does with SSE; the declarations at the end are the tests (segments crossing, a ray against a
// triangle, nearest points and distances), defined in Geometry.cpp.
// Was: Vec4.h (Vec4 and the inline helpers, the first block below), Geometry.h (the tests, the second block).

namespace LyN::Pilot {

// Pilot's four-lane vector (an SSE register in the exe: every position Pilot keeps is a vec4 whose
// w is 0, vertices included, 0x450C5E). The helpers mirror the exe's lane arithmetic operation by
// operation (no fused multiply-adds: this module builds with -ffp-contract=off), so distances and
// tests round as they do there.
struct Vec4 {
    f32 x = 0, y = 0, z = 0, w = 0;

    Vec4 operator+(const Vec4& other) const { return {x + other.x, y + other.y, z + other.z, w + other.w}; }
    Vec4 operator-(const Vec4& other) const { return {x - other.x, y - other.y, z - other.z, w - other.w}; }

    // MULPS
    Vec4 operator*(const Vec4& other) const { return {x * other.x, y * other.y, z * other.z, w * other.w}; }

    // MULPS by a splat (0x403770 fills the four lanes with one float)
    Vec4 operator*(f32 scale) const { return {x * scale, y * scale, z * scale, w * scale}; }

    // DIVPS
    Vec4 operator/(const Vec4& other) const { return {x / other.x, y / other.y, z / other.z, w / other.w}; }

    // CMPEQPS, all lanes
    bool operator==(const Vec4& other) const { return x == other.x && y == other.y && z == other.z && w == other.w; }

    Gear::Vec3 xyz() const { return {x, y, z}; }
    static Vec4 from(Gear::Vec3 vector) { return {vector.x, vector.y, vector.z, 0}; }
};

// 0x402C90: the four products summed in the exe's order, (m3 + m1) + (m2 + m0) (SHUFPS 0x4E, ADDPS,
// SHUFPS 0x11, ADDPS); every lane of the result holds it. (product0..3 are m0..m3, sum0 is m2 + m0 and
// sum1 is m3 + m1.)
inline f32 dot(const Vec4& left, const Vec4& right) {
    const f32 product0 = left.x * right.x, product1 = left.y * right.y;
    const f32 product2 = left.z * right.z, product3 = left.w * right.w;
    const f32 sum0 = product2 + product0, sum1 = product3 + product1;

    return sum1 + sum0;
}

// 0x40A3A0 / 0x413CD0: SQRTPS of the dot, the first lane
inline f32 length(const Vec4& vector) { return std::sqrt(dot(vector, vector)); }

// The cross product the exe builds with SHUFPS 0xC9 / 0xD2 (0x418540, 0x429C60): lanes
// (a.y b.z − a.z b.y, a.z b.x − a.x b.z, a.x b.y − a.y b.x, a.w b.w − a.w b.w).
inline Vec4 cross(const Vec4& a, const Vec4& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, a.w * b.w - a.w * b.w};
}

// max(a − b, b − a) <= eps in every lane (CMPLEPS after MAXPS, 0x4362C8, 0x415DF6)
inline bool nearlyEqual(const Vec4& a, const Vec4& b, f32 eps) {
    auto laneNearlyEqual = [eps](f32 left, f32 right) { return std::fmax(left - right, right - left) <= eps; };

    return laneNearlyEqual(a.x, b.x) && laneNearlyEqual(a.y, b.y) && laneNearlyEqual(a.z, b.z) &&
           laneNearlyEqual(a.w, b.w);
}

// RSQRTPS refined by one Newton step, (3 − r·x·r)·r·0.5 (0x428DFD, 0x434729). [I] RSQRTPS is the
// hardware's 12-bit estimate; here r starts exact, which the step leaves as it is.
inline Vec4 normalizeNewton(const Vec4& vector) {
    const f32 lengthSquared = dot(vector, vector);
    if (!(0 < lengthSquared)) return vector;  // CMPLTPS 0 < d on every lane, else left as it is

    const f32 inverseLength = 1.0f / std::sqrt(lengthSquared);
    const f32 scale = (3.0f - inverseLength * lengthSquared * inverseLength) * (0.5f * inverseLength);

    return vector * scale;
}

// Pilot's geometric tests, as the exe has them (single precision, the exe's operation order).
// 0x413610: the segments AB and CD in the XY plane. True when they cross, inclusive of their ends
// (the determinant above 1e-6); `t` along AB, `u` along CD (alongAB, alongCD).
bool segmentsCross(const Vec4& startAB, const Vec4& endAB, const Vec4& startCD, const Vec4& endCD, f32* alongAB,
                   f32* alongCD);

// 0x4078C0: the ray origin + t·dir against the triangle (v0, v1, v2) of unit normal n (Badouel's
// projection on the dominant axis). True with t ≥ 0 when it hits (`distance` is t); `rejectBackface`
// refuses a ray along the normal.
bool rayTriangle(const Vec4& origin, const Vec4& direction, const Vec4& vertex0, const Vec4& vertex1,
                 const Vec4& vertex2, const Vec4& normal, f32* distance, bool rejectBackface);

// 0x407690: the point of segment AB nearest p, into `out`; the squared distance.
f32 closestOnSegment(const Vec4& point, const Vec4& start, const Vec4& end, Vec4* out);

// The same, with the parameter the exe stores through its last argument: p's projection on AB over
// |AB|² inside the segment; beyond the ends, the unclamped dot (p − a)·(b − a).
f32 closestOnSegment(const Vec4& point, const Vec4& start, const Vec4& end, Vec4* out, f32* parameter);

// 0x406FF0: the segments AB and CD in the XY plane (all lanes interpolated). True with `out` the
// point on AB where they cross, when their cross product squared is over |AB|²·|CD|²·1e-6 and both
// parameters are in [0, 1].
bool segmentIntersectXY(const Vec4& startAB, const Vec4& endAB, const Vec4& startCD, const Vec4& endCD, Vec4* out);

// 0x406EA0: p, taken as on the triangle's plane, within the triangle (barycentric coordinates over
// −eps; false for a triangle whose determinant is under 1e-6).
bool pointInTriangle(const Vec4& vertex0, const Vec4& vertex1, const Vec4& vertex2, const Vec4& point, f32 eps);

// 0x4075D0: the squared distance from p to segment AB.
f32 segmentDistanceSq(const Vec4& point, const Vec4& start, const Vec4& end);

// 0x406DC0: the squared distance from `point` to the segment `start` to `end`, with the parameter along it (0 before
// the start, 1 from the end on, else the projection over |AB|²).
f32 segmentDistanceSqParameter(const Vec4& start, const Vec4& end, const Vec4& point, f32* parameter);

// 0x407B00: the squared distance from p to the triangle (v0, v1, v2), Eberly's region algorithm in the exe's
// single-precision operation order (golden-checked against the exe's own code, tools/pilot_edge_golden.py). A
// triangle with an edge squared or a determinant under 1e-6 has collapsed: with `degenerateFar` (the exe's fourth
// argument: the radius query 0x42E400 passes it) it answers 999900032, otherwise its distance as the point or the
// longest segment it has become (the nav mesh's locators, 0x429540 and 0x429910, pass false).
f32 triangleDistanceSq(const Vec4& point, const Vec4& vertex0, const Vec4& vertex1, const Vec4& vertex2,
                       bool degenerateFar);

}  // namespace LyN::Pilot
