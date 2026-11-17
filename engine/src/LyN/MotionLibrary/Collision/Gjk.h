#pragma once

#include <bit>

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Collision/Narrowphase.h"

// Gjk (header): the library's GJK distance and the Minkowski portal overlap test.
//   - runGjk: the GJK walk, a template over the pair's support (GjkResult is its answer, GjkPoint a support point).
//   - Gjk::Simplex and Gjk::solve: the simplex of up to four points and its Voronoi-region solver (Gjk.cpp).
//   - Gjk::PointSide, SegmentSide, TriangleSide, BoxSide, HullSide: the sides a pair is made of; Gjk::distance
//     walks a pair of two sides (the sweeps' distances use them).
//   - gjkHullPoint, gjkHullSegment, gjkBoxSegment: the contacts' three routines with their supports inlined.
//   - mprOverlap: the portal refinement (0x91ACF0) behind the overlap tests of the box-capsule pair and of every
//     pair with a hull.
// Was: gjk.h (GjkResult, GjkPoint, runGjk), gjk_hull.h (gjkHullPoint, gjkHullSegment), gjk_box_segment.h
// (gjkBoxSegment), gjk_sides.h (the sides, Gjk::distance), Mpr.h (mprOverlap).
// Specified in docs/formats/motion_library.md 8.4, 8.5 and docs/deviations.md 15 (the portal's step limit).

namespace LyN::MotionLibrary {

class ShapeConvex;

// What a GJK walk answers: the distance and the closest point on each shape
struct GjkResult {
    V4 distance;  // +0: splat
    V4 onA;       // +0x10: the closest point on A
    V4 onB;       // +0x20: and on B (A's point when they overlap)
};

// A support point of the pair: A's feature and point, B's
struct GjkPoint {
    u32 featureA = 0;
    u32 featureB = 0;
    V4 onA;
    V4 onB;
};

namespace Gjk {

// A simplex point (0x50 bytes: +0 A's feature, +4 B's, +0x10 A's point, +0x20 B's, +0x30 their
// difference, +0x40 its weight)
struct Vertex {
    u32 featureA = 0;
    u32 featureB = 0;
    V4 onA;
    V4 onB;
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

// A box's corner is named by feature bits, one nibble per axis (0x8CEF10's support object): the bit
// is set when the direction's component in the box's frame is negative, and the nibble then flips
// the corner's half extent of that axis.
inline constexpr u32 kBoxFeatureXNegative = 0x100;  // x component negative
inline constexpr u32 kBoxFeatureYNegative = 0x10;   // y component negative
inline constexpr u32 kBoxFeatureZNegative = 0x1;    // z component negative
inline constexpr u32 kBoxFeatureXMask = 0xF00;      // the x nibble
inline constexpr u32 kBoxFeatureYMask = 0xF0;       // the y nibble
inline constexpr u32 kBoxFeatureZMask = 0xF;        // the z nibble

// The simplex with its newest point solved by Voronoi regions (two, three or four points; the
// weights set, the points kept reordered and counted)
void solve(Simplex& simplex);

}  // namespace Gjk

// The library's GJK distance (docs/formats/motion_library.md 8.4), one routine per pair of
// supports with the same body: 0x899D40 box–segment, 0x89ED50 hull–point, 0x8A1220 hull–segment.
// A simplex of up to four points (A's support point, B's, their difference w = B − A and its weight
// λ) starting from the supports' first points; each step the direction from the simplex's first
// point, the supports along it (A's along −d, B's along d), a feature pair already among the
// points added last ends the search; the simplex solved by Voronoi regions (the newest point's
// only, Gjk.cpp); the search ends when the closest point stops shortening (the step's
// simplex dropped), inside (four points), or after `maxIterations` steps. Every operation is a
// packed one, the dot products summed (y + x) + z.
//
// `support.first()` the first point, `support.along(d)` the furthest point along d
template <class Support>
GjkResult runGjk(const Support& support, i32 maxIterations) {
    using namespace Gjk;
    const V4 unitWeight = V4::splat(1.0f);  // 0xD25210
    Simplex simplex;
    simplex.count = 1;
    {
        const GjkPoint first = support.first();
        simplex.v[0] = {first.featureA, first.featureB, first.onA, first.onB, first.onB - first.onA, unitWeight};
    }

    f32 previous = dot3(simplex.v[0].w, simplex.v[0].w);
    i32 cacheCount = 0;  // the features of the points added last
    u32 cacheA[4] = {};
    u32 cacheB[4] = {};

    for (i32 iteration = 0; iteration < maxIterations;) {
        // the direction towards the origin from the simplex, its first point the reference
        const V4 reference = simplex.v[0].w;
        V4 direction{};
        if (simplex.count == 1) {
            direction = -reference;
        } else if (simplex.count == 2) {
            const V4 edge = simplex.v[1].w - reference;
            direction = cross4(cross4(edge, -reference), edge);
        } else if (simplex.count == 3) {
            const V4 normal = cross4(simplex.v[1].w - reference, simplex.v[2].w - reference);
            direction = dot3(reference, normal) < 0.0f ? normal : -normal;
        }

        if (dot3(direction, direction) < kDirectionEpsilon) break;
        const GjkPoint point = support.along(direction);
        bool seen = false;
        for (i32 i = 0; i < cacheCount; i++) {
            if (cacheA[i] == point.featureA && cacheB[i] == point.featureB) seen = true;
        }

        if (seen) break;
        const Simplex backup = simplex;
        simplex.v[simplex.count] = {point.featureA, point.featureB,        point.onA,
                                    point.onB,      point.onB - point.onA, unitWeight};
        simplex.count++;
        cacheCount = simplex.count;
        for (i32 i = 0; i < simplex.count; i++) {
            cacheA[i] = simplex.v[i].featureA;
            cacheB[i] = simplex.v[i].featureB;
        }

        solve(simplex);
        if (simplex.count == 4) break;  // the origin inside

        // the closest point, its length², the progress test (0.999999 of the last)
        V4 closest = simplex.v[0].w;
        if (simplex.count >= 2) {
            closest = simplex.v[0].w * simplex.v[0].lambda;
            for (i32 i = 1; i < simplex.count; i++) closest = simplex.v[i].lambda * simplex.v[i].w + closest;
        }

        const f32 length2 = dot3(closest, closest);
        if (kProgress * previous <= length2) {  // the last simplex back
            simplex = backup;
            break;
        }

        if (++iteration >= maxIterations) break;
        previous = length2;
    }

    // the closest points by the weights, their distance
    GjkResult result;
    if (simplex.count == 1) {
        result.onA = simplex.v[0].onA;
        result.onB = simplex.v[0].onB;
    } else if (simplex.count == 2 || simplex.count == 3) {
        result.onA = simplex.v[0].onA * simplex.v[0].lambda;
        for (i32 i = 1; i < simplex.count; i++) result.onA = simplex.v[i].lambda * simplex.v[i].onA + result.onA;
        result.onB = simplex.v[0].onB * simplex.v[0].lambda;
        for (i32 i = 1; i < simplex.count; i++) result.onB = simplex.v[i].lambda * simplex.v[i].onB + result.onB;
    } else if (simplex.count == 4) {
        V4 inside = simplex.v[0].onA * simplex.v[0].lambda;
        for (i32 i = 1; i < 4; i++) inside = simplex.v[i].lambda * simplex.v[i].onA + inside;
        result.onA = inside;
        result.onB = inside;
    }

    const V4 separation = result.onB - result.onA;  // 0x8D10A0
    result.distance = sqrt4(dot4(separation, separation));
    return result;
}

// The GJK distance (Gjk.h) between a convex hull (A, its frame in the world) and a point or a
// segment (B, in the world): the hull's support point through its support map (0x8F6920 ->
// 0x8F6720, the direction turned into the hull's frame; its feature the vertex's index), starting
// from its first vertex; the point's the point (feature 0); the segment's its end further along
// (its second when (p1 − p0)·d > 0), starting from its first. The result's onA is the hull's point.
// 0x89ED50 (the sphere–hull routine's)
GjkResult gjkHullPoint(const Frame& hullFrame, const ShapeConvex& hull, V4 point, i32 maxIterations);

// 0x8A1220 (the capsule–hull routine's)
GjkResult gjkHullSegment(const Frame& hullFrame, const ShapeConvex& hull, const V4 segment[2], i32 maxIterations);

// 0x899D40: the distance between a box (A) and a segment (B) by GJK (Gjk.h), the supports inlined:
// the box's corner by the signs of the direction in its frame, the segment's end further along.
// The box is its frame and half extents (the support object 0x8CEF10 builds: the frame's 0x40
// bytes, then the half extents), the segment its two ends in the world. The result's onA is the
// box's point, onB the segment's.
GjkResult gjkBoxSegment(const Frame& boxFrame, V4 halfExtents, const V4 segment[2], i32 maxIterations);

// The GJK routines' sides (Gjk.h): what each instantiation inlines as its two supports. A side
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
    void move(V4 offset) { p = p + offset; }  // (a sweep's advance, MotionLibrary/Queries/conservative_advance.h)
};

// A segment: its second end when (p1 − p0)·v > 0, else its first (the feature the end's index);
// its first end to start
struct SegmentSide {
    V4 p0;
    V4 p1;
    Support first() const { return {0, p0}; }
    void move(V4 offset) {
        p0 = p0 + offset;
        p1 = p1 + offset;
    }

    Support along(V4 direction) const {
        const u32 end = 0.0f < dot3(p1 - p0, direction) ? 1u : 0u;
        return {end, end ? p1 : p0};
    }
};

// A triangle: the vertex furthest along v (the dot products summed (y + x) + z: the first unless
// both others are below it, else the second unless the third is above it, else the third), its
// index the feature; its first vertex to start
struct TriangleSide {
    V4 v[3];
    Support first() const { return {0, v[0]}; }
    void move(V4 offset) {
        for (V4& vertex : v) vertex = vertex + offset;
    }

    Support along(V4 direction) const {
        const f32 dot0 = dot3(v[0], direction);
        const f32 dot1 = dot3(v[1], direction);
        const f32 dot2 = dot3(v[2], direction);
        const u32 furthest = (dot1 < dot0 && dot2 < dot0) ? 0u : (dot2 < dot1 ? 1u : 2u);

        return {furthest, v[furthest]};
    }
};

// A box (its frame and half extents, the support object 0x8CEF10 makes): the corner by the signs
// of v in its frame (each row's products summed (y + x) + z), the feature bits 0x100 / 0x10 / 0x1
// for x / y / z negative (kBoxFeature*Negative); the corner (+, +, +) to start
struct BoxSide {
    Frame frame;
    V4 he;
    Support first() const { return {0, frame.apply(V4{he.x, he.y, he.z, 0.0f})}; }
    void move(V4 offset) { frame.t = frame.t + offset; }
    Support along(V4 direction) const {
        const V4 local = rowDots(frame.rotation(), direction);
        u32 feature = 0;
        if (local.x < 0.0f) feature = kBoxFeatureXNegative;
        if (local.z < 0.0f) feature |= kBoxFeatureZNegative;
        if (local.y < 0.0f) feature |= kBoxFeatureYNegative;
        const V4 corner{feature & kBoxFeatureXMask ? -he.x : he.x, feature & kBoxFeatureYMask ? -he.y : he.y,
                        feature & kBoxFeatureZMask ? -he.z : he.z, 0.0f};

        return {feature, frame.apply(corner)};
    }
};

// A convex hull at a frame: the vertex its support map gives for v in the hull's frame (each row's
// products summed (y + x) + z; 0x8F6920 -> 0x8F6720), its index the feature; its first vertex to
// start
struct HullSide {
    Frame frame;
    const ShapeConvex* hull;
    V4 vertex(u32 index) const { return frame.apply(V4::from(hull->points[index])); }
    Support first() const { return {0, vertex(0)}; }
    void move(V4 offset) { frame.t = frame.t + offset; }
    Support along(V4 direction) const {
        const V4 local = rowDots(frame.rotation(), direction);
        const u32 index = hull->supportMap.support(hull->points.data(), u32(hull->points.size()), local.xyz());
        return {index, vertex(index)};
    }
};

// The pair: A's support along −d, B's along d
template <class A, class B>
struct PairSupport {
    const A& a;
    const B& b;
    GjkPoint first() const {
        const Support supportA = a.first();
        const Support supportB = b.first();
        return {supportA.feature, supportB.feature, supportA.point, supportB.point};
    }

    GjkPoint along(V4 direction) const {
        const Support supportA = a.along(-direction);
        const Support supportB = b.along(direction);
        return {supportA.feature, supportB.feature, supportA.point, supportB.point};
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
