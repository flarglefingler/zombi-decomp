#include "MotionLibrary/Collision/overlap_triangle_box.h"

#include <cmath>

namespace LyN::MotionLibrary {

namespace {

// MAXPS / MINPS: the second operand when the comparison fails or either is a NaN
inline f32 maxps(f32 a, f32 b) { return a > b ? a : b; }
inline f32 minps(f32 a, f32 b) { return a < b ? a : b; }

// 0x8D0B10 (and the inline copies): a × b, each component's minuend from the second vector's
// lane: (b.z·a.y − b.y·a.z, b.x·a.z − b.z·a.x, b.y·a.x − b.x·a.y)
inline Vec3 crossBA(Vec3 a, Vec3 b) { return {b.z * a.y - b.y * a.z, b.x * a.z - b.z * a.x, b.y * a.x - b.x * a.y}; }

// 0x879770 (and the inline copies): the dot product, summed (y + x) + z
inline f32 project(Vec3 p, Vec3 axis) { return (p.y * axis.y + p.x * axis.x) + p.z * axis.z; }

// The reach of the box along `axis`: (hx·|x| + hy·|y|) + hz·|z|
inline f32 reach(Vec3 half, Vec3 axis) {
    return (half.x * std::fabs(axis.x) + half.y * std::fabs(axis.y)) + half.z * std::fabs(axis.z);
}

// The axis separates when the box's reach is below the larger of the triangle's lowest projection
// and its highest negated (MAXPS(−max, min)): the triangle lies beyond the reach on one side
inline bool separates(f32 reachAlong, f32 lo, f32 hi) { return reachAlong < maxps(-hi, lo); }

// An axis from an edge with three projections (the second to ninth tests)
inline bool separatesThree(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 axis, f32 r) {
    const f32 d0 = project(p0, axis), d1 = project(p1, axis), d2 = project(p2, axis);
    const f32 lo = minps(d0, minps(d1, d2));
    const f32 hi = maxps(maxps(d0, d1), d2);

    return separates(r, lo, hi);
}

}  // namespace

bool overlapTriangleBox(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 half) {
    // The edges (p1 − p0, p2 − p1, p0 − p2) and the unit axes the library keeps (X at 0xD25130)
    const Vec3 e0 = {p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
    const Vec3 e1 = {p2.x - p1.x, p2.y - p1.y, p2.z - p1.z};
    const Vec3 e2 = {p0.x - p2.x, p0.y - p2.y, p0.z - p2.z};
    const Vec3 ux = {1.0f, 0.0f, 0.0f}, uy = {0.0f, 1.0f, 0.0f}, uz = {0.0f, 0.0f, 1.0f};

    // The X axis crossed with each edge, written out (e × X): the box's reach has no X term
    auto edgeAcrossX = [&](Vec3 e) {
        return Vec3{e.z * ux.y - e.y * ux.z, e.x * ux.z - e.z * ux.x, e.y * ux.x - e.x * ux.y};
    };

    auto reachYZ = [&](Vec3 a) { return half.y * std::fabs(a.y) + half.z * std::fabs(a.z); };

    // 1: e0 × X, with the first and last point (the first edge is perpendicular to the axis)
    {
        const Vec3 a = edgeAcrossX(e0);
        const f32 d0 = project(p0, a), d2 = project(p2, a);
        if (separates(reachYZ(a), minps(d0, d2), maxps(d0, d2))) return false;
    }

    // 2, 3: e1 × X, e2 × X
    for (const Vec3& e : {e1, e2}) {
        const Vec3 a = edgeAcrossX(e);
        if (separatesThree(p0, p1, p2, a, reachYZ(a))) return false;
    }

    // 4: e0 × Y, written out
    {
        const Vec3 a = {e0.z * 1.0f - e0.y * 0.0f, e0.x * 0.0f - e0.z * 0.0f, e0.y * 0.0f - e0.x * 1.0f};
        if (separatesThree(p0, p1, p2, a, reach(half, a))) return false;
    }

    // 5, 6: Y × e1, Y × e2 (0x8D0B10)
    for (const Vec3& e : {e1, e2}) {
        const Vec3 a = crossBA(uy, e);
        if (separatesThree(p0, p1, p2, a, reach(half, a))) return false;
    }

    // 7, 8, 9: Z × e0, Z × e1, Z × e2
    for (const Vec3& e : {e0, e1, e2}) {
        const Vec3 a = crossBA(uz, e);
        if (separatesThree(p0, p1, p2, a, reach(half, a))) return false;
    }

    // The box's axes: the triangle's highest coordinate below −h, its lowest above h. The maximum
    // is taken over the second and third point first, then the first
    const f32 v0[3] = {p0.x, p0.y, p0.z}, v1[3] = {p1.x, p1.y, p1.z}, v2[3] = {p2.x, p2.y, p2.z};
    const f32 h[3] = {half.x, half.y, half.z};
    for (int k = 0; k < 3; k++) {
        const f32 hi = maxps(v0[k], maxps(v1[k], v2[k]));
        if (hi < -h[k]) return false;
        const f32 lo = minps(v0[k], minps(v1[k], v2[k]));
        if (h[k] < lo) return false;
    }

    // The triangle's plane: n = e0 × e1, |n·p0| within the box's reach along n
    const Vec3 n = crossBA(e0, e1);
    return std::fabs(project(p0, n)) <= reach(half, n);
}

}  // namespace LyN::MotionLibrary
