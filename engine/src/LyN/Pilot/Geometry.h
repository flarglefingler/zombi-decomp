#pragma once

#include "Pilot/Vec4.h"

// Pilot's geometric tests, as the exe has them (single precision, the exe's operation order).
namespace LyN::Pilot {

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
