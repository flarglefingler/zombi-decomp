#pragma once

#include "MotionLibrary/Collision/gjk.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"

// The GJK routines' sides (gjk.h): what each instantiation inlines as its two supports. A side
// answers its first point and its point furthest along a direction (A's along −d, B's along d),
// with the feature that names it; a pair of sides is the support the GJK walks. The sweeps'
// distances (MotionLibrary/Queries/conservative_advance.h) use these pairs:
//   0x8A3760 point–point, 0x897670 box–point, 0x8AF150 segment–point, 0x8A81A0 point–segment,
//   0x8AA580 segment–segment, 0x8B3D00 triangle–point, 0x8B61C0 triangle–segment
// (and the contacts' 0x899D40 box–segment, 0x89ED50 hull–point, 0x8A1220 hull–segment).
namespace LyN::MotionLibrary {

namespace Gjk {

struct Support {
    u32 feature = 0;
    V4 point;
};

// A point: itself, feature 0
struct PointSide {
    V4 p;
    Support first() const { return {0, p}; }
    Support along(V4) const { return {0, p}; }
    void move(V4 d) { p = p + d; }  // (a sweep's advance, MotionLibrary/Queries/conservative_advance.h)
};

// A segment: its second end when (p1 − p0)·v > 0, else its first (the feature the end's index);
// its first end to start
struct SegmentSide {
    V4 p0, p1;
    Support first() const { return {0, p0}; }
    void move(V4 d) {
        p0 = p0 + d;
        p1 = p1 + d;
    }

    Support along(V4 v) const {
        const u32 end = 0.0f < dot3(p1 - p0, v) ? 1u : 0u;
        return {end, end ? p1 : p0};
    }
};

// A triangle: the vertex furthest along v (the dot products summed (y + x) + z: the first unless
// both others are below it, else the second unless the third is above it, else the third), its
// index the feature; its first vertex to start
struct TriangleSide {
    V4 v[3];
    Support first() const { return {0, v[0]}; }
    void move(V4 d) {
        for (V4& p : v) p = p + d;
    }

    Support along(V4 d) const {
        const f32 a = dot3(v[0], d), b = dot3(v[1], d), c = dot3(v[2], d);
        const u32 i = (b < a && c < a) ? 0u : (c < b ? 1u : 2u);
        return {i, v[i]};
    }
};

// A box (its frame and half extents, the support object 0x8CEF10 makes): the corner by the signs
// of v in its frame (each row's products summed (y + x) + z), the feature bits 0x100 / 0x10 / 0x1
// for x / y / z negative; the corner (+, +, +) to start
struct BoxSide {
    Frame frame;
    V4 he;
    Support first() const { return {0, frame.apply(V4{he.x, he.y, he.z, 0.0f})}; }
    void move(V4 d) { frame.t = frame.t + d; }
    Support along(V4 v) const {
        const V4 local = rowDots(frame.rotation(), v);
        u32 feature = 0;
        if (local.x < 0.0f) feature = 0x100;
        if (local.z < 0.0f) feature |= 0x1;
        if (local.y < 0.0f) feature |= 0x10;
        const V4 corner{feature & 0xF00 ? -he.x : he.x, feature & 0xF0 ? -he.y : he.y, feature & 0xF ? -he.z : he.z,
                        0.0f};

        return {feature, frame.apply(corner)};
    }
};

// A convex hull at a frame: the vertex its support map gives for v in the hull's frame (each row's
// products summed (y + x) + z; 0x8F6920 -> 0x8F6720), its index the feature; its first vertex to
// start
struct HullSide {
    Frame frame;
    const ShapeConvex* hull;
    V4 vertex(u32 i) const { return frame.apply(V4::from(hull->points[i])); }
    Support first() const { return {0, vertex(0)}; }
    void move(V4 d) { frame.t = frame.t + d; }
    Support along(V4 v) const {
        const V4 local = rowDots(frame.rotation(), v);
        const u32 i = hull->supportMap.support(hull->points.data(), u32(hull->points.size()), local.xyz());
        return {i, vertex(i)};
    }
};

// The pair: A's support along −d, B's along d
template <class A, class B>
struct PairSupport {
    const A& a;
    const B& b;
    GjkPoint first() const {
        const Support sa = a.first(), sb = b.first();
        return {sa.feature, sb.feature, sa.point, sb.point};
    }

    GjkPoint along(V4 dir) const {
        const Support sa = a.along(-dir), sb = b.along(dir);
        return {sa.feature, sb.feature, sa.point, sb.point};
    }
};

template <class A, class B>
GjkResult distance(const A& a, const B& b, i32 maxIterations) {
    return runGjk(PairSupport<A, B>{a, b}, maxIterations);
}

}  // namespace Gjk

}  // namespace LyN::MotionLibrary
