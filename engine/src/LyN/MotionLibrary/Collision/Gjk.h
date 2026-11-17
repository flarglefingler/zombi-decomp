#pragma once

#include <bit>

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Collision/Narrowphase.h"

// Gjk (header): GjkResult, GjkPoint.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   gjk.h                              GjkResult, GjkPoint
//   gjk_hull.h                         (no class of its own)
//   gjk_box_segment.h                  (no class of its own)
//   gjk_sides.h                        (no class of its own)
//   Mpr.h                              (no class of its own)

namespace LyN::MotionLibrary {

class ShapeConvex;

// The library's GJK distance (docs/formats/motion_library.md 8.4), one routine per pair of
// supports with the same body: 0x899D40 box–segment, 0x89ED50 hull–point, 0x8A1220 hull–segment.
// A simplex of up to four points (A's support point, B's, their difference w = B − A and its weight
// λ) starting from the supports' first points; each step the direction from the simplex's first
// point, the supports along it (A's along −d, B's along d), a feature pair already among the
// points added last ends the search; the simplex solved by Voronoi regions (the newest point's
// only, Gjk.cpp); the search ends when the closest point stops shortening (the step's
// simplex dropped), inside (four points), or after `maxIterations` steps. Every operation is a
// packed one, the dot products summed (y + x) + z.
struct GjkResult {
    V4 distance;  // +0: splat
    V4 onA;       // +0x10: the closest point on A
    V4 onB;       // +0x20: and on B (A's point when they overlap)
};

// A support point of the pair: A's feature and point, B's
struct GjkPoint {
    u32 featureA = 0, featureB = 0;
    V4 onA, onB;
};

namespace Gjk {

// A simplex point (0x50 bytes: +0 A's feature, +4 B's, +0x10 A's point, +0x20 B's, +0x30 their
// difference, +0x40 its weight)
struct Vertex {
    u32 featureA = 0, featureB = 0;
    V4 onA, onB;
    V4 w;       // onB − onA
    V4 lambda;  // splat
};

// The simplex (+0 the count, +0x10 the points; 0x8CFF50 copies it whole)
struct Simplex {
    i32 count = 0;
    Vertex v[4];
};

inline constexpr f32 kDirectionEpsilon = std::bit_cast<f32>(0x28800000u);  // 0xCB2890: 2^-46
inline constexpr f32 kProgress = std::bit_cast<f32>(0x3F7FFFEFu);          // 0xCB28C0: 0.999999

// The simplex with its newest point solved by Voronoi regions (two, three or four points; the
// weights set, the points kept reordered and counted)
void solve(Simplex& s);

}  // namespace Gjk

// `support.first()` the first point, `support.along(d)` the furthest point along d
template <class Support>
GjkResult runGjk(const Support& support, i32 maxIterations) {
    using namespace Gjk;
    const V4 one = V4::splat(1.0f);  // 0xD25210
    Simplex s;
    s.count = 1;
    {
        const GjkPoint p = support.first();
        s.v[0] = {p.featureA, p.featureB, p.onA, p.onB, p.onB - p.onA, one};
    }

    f32 previous = dot3(s.v[0].w, s.v[0].w);
    i32 cacheCount = 0;  // the features of the points added last
    u32 cacheA[4] = {}, cacheB[4] = {};

    for (i32 iteration = 0; iteration < maxIterations;) {
        // the direction towards the origin from the simplex, its first point the reference
        const V4 r = s.v[0].w;
        V4 dir{};
        if (s.count == 1) {
            dir = -r;
        } else if (s.count == 2) {
            const V4 e = s.v[1].w - r;
            dir = cross4(cross4(e, -r), e);
        } else if (s.count == 3) {
            const V4 n = cross4(s.v[1].w - r, s.v[2].w - r);
            dir = dot3(r, n) < 0.0f ? n : -n;
        }

        if (dot3(dir, dir) < kDirectionEpsilon) break;
        const GjkPoint p = support.along(dir);
        bool seen = false;
        for (i32 i = 0; i < cacheCount; i++) {
            if (cacheA[i] == p.featureA && cacheB[i] == p.featureB) seen = true;
        }

        if (seen) break;
        const Simplex backup = s;
        s.v[s.count] = {p.featureA, p.featureB, p.onA, p.onB, p.onB - p.onA, one};
        s.count++;
        cacheCount = s.count;
        for (i32 i = 0; i < s.count; i++) {
            cacheA[i] = s.v[i].featureA;
            cacheB[i] = s.v[i].featureB;
        }

        solve(s);
        if (s.count == 4) break;  // the origin inside

        // the closest point, its length², the progress test (0.999999 of the last)
        V4 closest = s.v[0].w;
        if (s.count >= 2) {
            closest = s.v[0].w * s.v[0].lambda;
            for (i32 i = 1; i < s.count; i++) closest = s.v[i].lambda * s.v[i].w + closest;
        }

        const f32 length2 = dot3(closest, closest);
        if (kProgress * previous <= length2) {  // the last simplex back
            s = backup;
            break;
        }

        if (++iteration >= maxIterations) break;
        previous = length2;
    }

    // the closest points by the weights, their distance
    GjkResult out;
    if (s.count == 1) {
        out.onA = s.v[0].onA;
        out.onB = s.v[0].onB;
    } else if (s.count == 2 || s.count == 3) {
        out.onA = s.v[0].onA * s.v[0].lambda;
        for (i32 i = 1; i < s.count; i++) out.onA = s.v[i].lambda * s.v[i].onA + out.onA;
        out.onB = s.v[0].onB * s.v[0].lambda;
        for (i32 i = 1; i < s.count; i++) out.onB = s.v[i].lambda * s.v[i].onB + out.onB;
    } else if (s.count == 4) {
        V4 p = s.v[0].onA * s.v[0].lambda;
        for (i32 i = 1; i < 4; i++) p = s.v[i].lambda * s.v[i].onA + p;
        out.onA = p;
        out.onB = p;
    }

    const V4 d = out.onB - out.onA;  // 0x8D10A0
    out.distance = sqrt4(dot4(d, d));
    return out;
}

// The GJK distance (gjk.h) between a convex hull (A, its frame in the world) and a point or a
// segment (B, in the world): the hull's support point through its support map (0x8F6920 ->
// 0x8F6720, the direction turned into the hull's frame; its feature the vertex's index), starting
// from its first vertex; the point's the point (feature 0); the segment's its end further along
// (its second when (p1 − p0)·d > 0), starting from its first. The result's onA is the hull's point.
// 0x89ED50 (the sphere–hull routine's)
GjkResult gjkHullPoint(const Frame& hullFrame, const ShapeConvex& hull, V4 point, i32 maxIterations);

// 0x8A1220 (the capsule–hull routine's)
GjkResult gjkHullSegment(const Frame& hullFrame, const ShapeConvex& hull, const V4 segment[2], i32 maxIterations);

// 0x899D40: the distance between a box (A) and a segment (B) by GJK (gjk.h), the supports inlined:
// the box's corner by the signs of the direction in its frame, the segment's end further along.
// The box is its frame and half extents (the support object 0x8CEF10 builds: the frame's 0x40
// bytes, then the half extents), the segment its two ends in the world. The result's onA is the
// box's point, onB the segment's.
GjkResult gjkBoxSegment(const Frame& boxFrame, V4 halfExtents, const V4 segment[2], i32 maxIterations);

// The GJK routines' sides (gjk.h): what each instantiation inlines as its two supports. A side
// answers its first point and its point furthest along a direction (A's along −d, B's along d),
// with the feature that names it; a pair of sides is the support the GJK walks. The sweeps'
// distances (MotionLibrary/Queries/conservative_advance.h) use these pairs:
//   0x8A3760 point–point, 0x897670 box–point, 0x8AF150 segment–point, 0x8A81A0 point–segment,
//   0x8AA580 segment–segment, 0x8B3D00 triangle–point, 0x8B61C0 triangle–segment
// (and the contacts' 0x899D40 box–segment, 0x89ED50 hull–point, 0x8A1220 hull–segment).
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

// 0x91ACF0: Minkowski portal refinement (XenoCollide's), the overlap test (vt+4) of the box–capsule
// pair and of every pair with a hull (docs/formats/motion_library.md 8.4, 8.5): whether shape B at
// its frame minus shape A at its frame contains the origin, walked through the shapes' support
// mappings (vt+0x20) from their centres (vt+0x34). The exe's loops have no iteration limit and no exit on a NaN (so a
// non-finite pair hangs); ours ends such a pair, and one of 1,024 steps, with no overlap (docs/deviations.md 15).
bool mprOverlap(const CollisionPair& pair);

}  // namespace LyN::MotionLibrary
