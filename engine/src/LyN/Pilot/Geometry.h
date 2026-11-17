#pragma once

#include <cmath>

#include "Gear/Math/Math.h"

// Geometry (header): Vec4.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Geometry.h                         (no class of its own)
//   Vec4.h                             Vec4

namespace LyN::Pilot {

// Pilot's four-lane vector (an SSE register in the exe: every position Pilot keeps is a vec4 whose
// w is 0, vertices included, 0x450C5E). The helpers mirror the exe's lane arithmetic operation by
// operation (no fused multiply-adds: this module builds with -ffp-contract=off), so distances and
// tests round as they do there.
struct Vec4 {
    f32 x = 0, y = 0, z = 0, w = 0;

    Vec4 operator+(const Vec4& o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    Vec4 operator-(const Vec4& o) const { return {x - o.x, y - o.y, z - o.z, w - o.w}; }

    // MULPS
    Vec4 operator*(const Vec4& o) const { return {x * o.x, y * o.y, z * o.z, w * o.w}; }

    // MULPS by a splat (0x403770 fills the four lanes with one float)
    Vec4 operator*(f32 s) const { return {x * s, y * s, z * s, w * s}; }

    // DIVPS
    Vec4 operator/(const Vec4& o) const { return {x / o.x, y / o.y, z / o.z, w / o.w}; }
    bool operator==(const Vec4& o) const { return x == o.x && y == o.y && z == o.z && w == o.w; }  // CMPEQPS, all lanes

    Gear::Vec3 xyz() const { return {x, y, z}; }
    static Vec4 from(Gear::Vec3 v) { return {v.x, v.y, v.z, 0}; }
};

// 0x402C90: the four products summed in the exe's order, (m3 + m1) + (m2 + m0) (SHUFPS 0x4E, ADDPS,
// SHUFPS 0x11, ADDPS); every lane of the result holds it.
inline f32 dot(const Vec4& a, const Vec4& b) {
    const f32 m0 = a.x * b.x, m1 = a.y * b.y, m2 = a.z * b.z, m3 = a.w * b.w;
    const f32 s0 = m2 + m0, s1 = m3 + m1;
    return s1 + s0;
}

// 0x40A3A0 / 0x413CD0: SQRTPS of the dot, the first lane
inline f32 length(const Vec4& v) { return std::sqrt(dot(v, v)); }

// The cross product the exe builds with SHUFPS 0xC9 / 0xD2 (0x418540, 0x429C60): lanes
// (a.y b.z − a.z b.y, a.z b.x − a.x b.z, a.x b.y − a.y b.x, a.w b.w − a.w b.w).
inline Vec4 cross(const Vec4& a, const Vec4& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, a.w * b.w - a.w * b.w};
}

// max(a − b, b − a) <= eps in every lane (CMPLEPS after MAXPS, 0x4362C8, 0x415DF6)
inline bool nearlyEqual(const Vec4& a, const Vec4& b, f32 eps) {
    auto lane = [eps](f32 p, f32 q) { return std::fmax(p - q, q - p) <= eps; };
    return lane(a.x, b.x) && lane(a.y, b.y) && lane(a.z, b.z) && lane(a.w, b.w);
}

// RSQRTPS refined by one Newton step, (3 − r·x·r)·r·0.5 (0x428DFD, 0x434729). [I] RSQRTPS is the
// hardware's 12-bit estimate; here r starts exact, which the step leaves as it is.
inline Vec4 normalizeNewton(const Vec4& v) {
    const f32 d = dot(v, v);
    if (!(0 < d)) return v;  // CMPLTPS 0 < d on every lane, else left as it is
    const f32 r = 1.0f / std::sqrt(d);
    const f32 s = (3.0f - r * d * r) * (0.5f * r);

    return v * s;
}

// Pilot's geometric tests, as the exe has them (single precision, the exe's operation order).
// 0x413610: the segments AB and CD in the XY plane. True when they cross, inclusive of their ends
// (the determinant above 1e-6); `t` along AB, `u` along CD.
bool segmentsCross(const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d, f32* t, f32* u);

// 0x4078C0: the ray origin + t·dir against the triangle (v0, v1, v2) of unit normal n (Badouel's
// projection on the dominant axis). True with t ≥ 0 when it hits; `rejectBackface` refuses a ray
// along the normal.
bool rayTriangle(const Vec4& origin, const Vec4& dir, const Vec4& v0, const Vec4& v1, const Vec4& v2, const Vec4& n,
                 f32* t, bool rejectBackface);

// 0x407690: the point of segment AB nearest p, into `out`; the squared distance.
f32 closestOnSegment(const Vec4& p, const Vec4& a, const Vec4& b, Vec4* out);

// The same, with the parameter the exe stores through its last argument: p's projection on AB over
// |AB|² inside the segment; beyond the ends, the unclamped dot (p − a)·(b − a).
f32 closestOnSegment(const Vec4& p, const Vec4& a, const Vec4& b, Vec4* out, f32* t);

// 0x406FF0: the segments AB and CD in the XY plane (all lanes interpolated). True with `out` the
// point on AB where they cross, when their cross product squared is over |AB|²·|CD|²·1e-6 and both
// parameters are in [0, 1].
bool segmentIntersectXY(const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d, Vec4* out);

// 0x406EA0: p, taken as on the triangle's plane, within the triangle (barycentric coordinates over
// −eps; false for a triangle whose determinant is under 1e-6).
bool pointInTriangle(const Vec4& v0, const Vec4& v1, const Vec4& v2, const Vec4& p, f32 eps);

// 0x4075D0: the squared distance from p to segment AB.
f32 segmentDistanceSq(const Vec4& p, const Vec4& a, const Vec4& b);

// 0x407B00: the squared distance from p to the triangle (v0, v1, v2). [I] Eberly's region
// algorithm in single precision; the exe's operation order and its degenerate branch (a triangle
// with an edge or determinant under 1e-6 returns −FLT_MAX here, which its callers skip) aren't
// transcribed from its 583 instructions.
f32 triangleDistanceSq(const Vec4& p, const Vec4& v0, const Vec4& v1, const Vec4& v2);

}  // namespace LyN::Pilot
