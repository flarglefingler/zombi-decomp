#include "MotionLibrary/Collision/Gjk.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "Gear/Logging/DebugSwitches.h"

// Gjk (source): the simplex solver the GJK distance walks, the three contact routines' supports, and the
// Minkowski portal overlap test.
//   - Gjk::solve: the simplex with its newest point solved by Voronoi regions (two, three or four points).
//   - gjkHullPoint, gjkHullSegment, gjkBoxSegment: runGjk (Gjk.h) with the supports of 0x89ED50, 0x8A1220, 0x899D40.
//   - mprOverlap: the portal refinement of 0x91ACF0, with our step limit and the NaN guard (deviation 15).
// Was: gjk_simplex.cpp (Gjk::solve), gjk_hull.cpp (gjkHullPoint, gjkHullSegment), gjk_box_segment.cpp
// (gjkBoxSegment), Mpr.cpp (mprOverlap).
// Specified in docs/formats/motion_library.md 8.4, 8.5 and docs/deviations.md 15.
//
// The first part is in LyN::MotionLibrary::Gjk and the rest in LyN::MotionLibrary: the functions' mangled names
// depend on it, so the two namespaces stay as they are.

namespace LyN::MotionLibrary::Gjk {

// The GJK's simplex solver (Gjk.h), the same code in its three routines: 0x899D40 (two points at
// 0x89BCE6, three at 0x89B717, four at 0x89A3AD), 0x89ED50 (0x8A0AA7, 0x8A0526, 0x89F290) and
// 0x8A1220 (0x8A2FC7, 0x8A2A4F, 0x8A17CD). The addresses below are 0x899D40's.
//
// In the solvers a, b, c, d are the simplex's points' difference vectors w (A, B, C, D in the
// comments), `ab` the vector from a to b and so on; `abB` and `abA` are the Voronoi weights of the
// edge AB at b and at a (ab·b and −ab·a), `abab` its length²; likewise for the other edges. A
// face's weights are named by its corners (`abcA` is ABC's weight at A) and `n0n0` ... its
// normal's length².
namespace {

const V4 kOne = V4::splat(1.0f);  // 0xD25210

// 0x8DF670: 1 / x, the w lane cleared
V4 reciprocal(f32 x) { return (kOne / V4::splat(x)).masked(); }

// 0x89BCE6: two points (the newest B): A's region, B's, or the segment between them
void solve2(Simplex& simplex) {
    const V4 a = simplex.v[0].w;
    const V4 b = simplex.v[1].w;
    const V4 ab = b - a;
    const f32 abB = dot3(ab, b);
    const f32 abA = -dot3(ab, a);
    const f32 abab = dot3(ab, ab);

    if (abA <= 0.0f) {
        simplex.count = 1;
        simplex.v[0].lambda = kOne;
        return;
    }

    if (abB <= 0.0f) {  // 0x89BDA7
        simplex.v[0] = simplex.v[1];
        simplex.v[0].lambda = kOne;
        simplex.count = 1;
        return;
    }

    const V4 inverse = reciprocal(abab);  // 0x89BDD6
    simplex.v[0].lambda = V4::splat(abB) * inverse;
    simplex.v[1].lambda = V4::splat(abA) * inverse;
}

// 0x89B717: three points (the newest C): C's region, then the edges AB (without its ends'
// tests), BC, CA, else the triangle; the weights from the normal n = AB × AC and the origin's
// cross products
void solve3(Simplex& simplex) {
    const V4 a = simplex.v[0].w;
    const V4 b = simplex.v[1].w;
    const V4 c = simplex.v[2].w;
    const V4 ab = b - a;
    const f32 abB = dot3(ab, b);
    const f32 abA = -dot3(ab, a);
    const f32 abab = dot3(ab, ab);
    const V4 bc = c - b;
    const f32 bcC = dot3(bc, c);
    const f32 bcB = -dot3(bc, b);
    const f32 bcbc = dot3(bc, bc);
    const V4 ca = a - c;
    const f32 caA = dot3(ca, a);
    const f32 caC = -dot3(ca, c);
    const f32 caca = dot3(ca, ca);

    if (caC <= 0.0f && bcC <= 0.0f) {  // 0x89B95D
        simplex.v[0] = simplex.v[2];
        simplex.v[0].lambda = kOne;
        simplex.count = 1;
        return;
    }

    const V4 normal = cross4(ab, c - a);  // 0x89B9C0
    const f32 wa = dot3(normal, cross4(b, c));
    const f32 wb = dot3(normal, cross4(c, a));
    const f32 wc = dot3(normal, cross4(a, b));
    const f32 normalLength2 = dot3(normal, normal);

    if (wc <= 0.0f) {  // 0x89BAFC
        const V4 inverse = reciprocal(abab);
        simplex.count = 2;
        simplex.v[0].lambda = V4::splat(abB) * inverse;
        simplex.v[1].lambda = V4::splat(abA) * inverse;

        return;
    }

    if (wa <= 0.0f && 0.0f < bcC && 0.0f < bcB) {  // 0x89BB77
        simplex.count = 2;
        simplex.v[0] = simplex.v[1];
        simplex.v[1] = simplex.v[2];
        const V4 inverse = reciprocal(bcbc);
        simplex.v[0].lambda = V4::splat(bcC) * inverse;
        simplex.v[1].lambda = V4::splat(bcB) * inverse;

        return;
    }

    if (wb <= 0.0f && 0.0f < caA && 0.0f < caC) {  // 0x89BC27
        simplex.count = 2;
        simplex.v[1] = simplex.v[0];
        simplex.v[0] = simplex.v[2];
        const V4 inverse = reciprocal(caca);
        simplex.v[0].lambda = V4::splat(caA) * inverse;
        simplex.v[1].lambda = V4::splat(caC) * inverse;

        return;
    }

    const V4 inverse = reciprocal(normalLength2);  // 0x89BCB2
    simplex.v[0].lambda = V4::splat(wa) * inverse;
    simplex.v[1].lambda = V4::splat(wb) * inverse;
    simplex.v[2].lambda = V4::splat(wc) * inverse;
}

// 0x89A3AD: four points (the newest D): D's region, the edges AD, CD, BD, the faces ABC, ABD, ACD,
// BCD (each face's weights from its normal and the origin's cross products, the side away from
// the fourth point by the tetrahedron's signed volumes), else the inside (count 4: they overlap)
//
// Kept whole (about 110 lines): its three parts share the edges' and faces' locals, and the order of the
// reads is the exe's.
void solve4(Simplex& simplex) {
    const V4 a = simplex.v[0].w;
    const V4 b = simplex.v[1].w;
    const V4 c = simplex.v[2].w;
    const V4 d = simplex.v[3].w;
    const V4 ad = d - a;
    const f32 adD = dot3(ad, d);
    const f32 adA = -dot3(ad, a);
    const f32 adad = dot3(ad, ad);
    const V4 cd = d - c;
    const f32 cdD = dot3(cd, d);
    const f32 cdC = -dot3(cd, c);
    const f32 cdcd = dot3(cd, cd);
    const V4 db = b - d;
    const f32 dbB = dot3(db, b);
    const f32 dbD = -dot3(db, d);
    const f32 dbdb = dot3(db, db);

    if (adD <= 0.0f && cdD <= 0.0f && dbD <= 0.0f) {  // 0x89A628
        simplex.count = 1;
        simplex.v[0] = simplex.v[3];
        simplex.v[0].lambda = kOne;
        return;
    }

    // 0x89A657: the faces' normals and weights
    const V4 n0 = cross4(c - a, b - a);  // ABC
    const f32 abcA = dot3(n0, cross4(c, b));
    const f32 abcC = dot3(n0, cross4(b, a));
    const f32 abcB = dot3(n0, cross4(a, c));
    const f32 n0n0 = dot3(n0, n0);
    const V4 n1 = cross4(b - a, d - a);  // ABD
    const f32 abdA = dot3(n1, cross4(b, d));
    const f32 abdB = dot3(n1, cross4(d, a));
    const f32 abdD = dot3(n1, cross4(a, b));
    const f32 n1n1 = dot3(n1, n1);
    const V4 n2 = cross4(d - a, c - a);  // ACD
    const f32 acdA = dot3(n2, cross4(d, c));
    const f32 acdD = dot3(n2, cross4(c, a));
    const f32 acdC = dot3(n2, cross4(a, d));
    const f32 n2n2 = dot3(n2, n2);
    const V4 n3 = cross4(c - b, d - b);  // BCD
    const f32 bcdB = dot3(n3, cross4(c, d));
    const f32 bcdC = dot3(n3, cross4(d, b));
    const f32 bcdD = dot3(n3, cross4(b, c));
    const f32 n3n3 = dot3(n3, n3);

    if (acdC <= 0.0f && abdB <= 0.0f && 0.0f < adD && 0.0f < adA) {  // 0x89ABD4: AD
        simplex.v[1] = simplex.v[3];
        simplex.count = 2;
        const V4 inverse = reciprocal(adad);
        simplex.v[0].lambda = V4::splat(adD) * inverse;
        simplex.v[1].lambda = V4::splat(adA) * inverse;

        return;
    }

    if (acdA <= 0.0f && bcdB <= 0.0f && 0.0f < cdD && 0.0f < cdC) {  // 0x89AC86: CD
        simplex.count = 2;
        simplex.v[0] = simplex.v[2];
        simplex.v[1] = simplex.v[3];
        const V4 inverse = reciprocal(cdcd);
        simplex.v[0].lambda = V4::splat(cdD) * inverse;
        simplex.v[1].lambda = V4::splat(cdC) * inverse;

        return;
    }

    if (abdA <= 0.0f && bcdC <= 0.0f && 0.0f < dbB && 0.0f < dbD) {  // 0x89AD4E: BD (D first)
        simplex.count = 2;
        simplex.v[0] = simplex.v[3];
        const V4 inverse = reciprocal(dbdb);
        simplex.v[0].lambda = V4::splat(dbB) * inverse;
        simplex.v[1].lambda = inverse * V4::splat(dbD);

        return;
    }

    // 0x89AE34: the signed volumes, turned positive by the tetrahedron's orientation
    const f32 volume = dot3(b - a, cross4(c - a, d - a));
    const f32 sign = volume < 0.0f ? -1.0f : 1.0f;
    const f32 volA = dot3(b, cross4(c, d)) * sign;
    const f32 volB = dot3(a, cross4(d, c)) * sign;
    const f32 volC = dot3(a, cross4(b, d)) * sign;
    const f32 volD = dot3(a, cross4(c, b)) * sign;
    const f32 signedVolume = volume * sign;

    // a face kept: three points, the weights over the face's normal's length²
    auto face = [&](f32 weight0, f32 weight1, f32 weight2, f32 normalLength2) {
        simplex.count = 3;
        const V4 inverse = reciprocal(normalLength2);
        simplex.v[0].lambda = V4::splat(weight0) * inverse;
        simplex.v[1].lambda = V4::splat(weight1) * inverse;
        simplex.v[2].lambda = V4::splat(weight2) * inverse;
    };

    if (volD <= 0.0f && 0.0f < abcA && 0.0f < abcC && 0.0f < abcB) {  // 0x89B1EB: ABC as A, C, B
        simplex.v[3] = simplex.v[1];
        simplex.v[1] = simplex.v[2];
        simplex.v[2] = simplex.v[3];
        face(abcA, abcC, abcB, n0n0);

        return;
    }

    if (volC <= 0.0f && 0.0f < abdA && 0.0f < abdB && 0.0f < abdD) {  // 0x89B357: ABD
        simplex.v[2] = simplex.v[3];
        face(abdA, abdB, abdD, n1n1);
        return;
    }

    if (volB <= 0.0f && 0.0f < acdA && 0.0f < acdD && 0.0f < acdC) {  // 0x89B487: ACD as A, D, C
        simplex.v[1] = simplex.v[3];
        face(acdA, acdD, acdC, n2n2);
        return;
    }

    if (volA <= 0.0f && 0.0f < bcdB && 0.0f < bcdC && 0.0f < bcdD) {  // 0x89B5B7: BCD
        simplex.v[0] = simplex.v[1];
        simplex.v[1] = simplex.v[2];
        simplex.v[2] = simplex.v[3];
        face(bcdB, bcdC, bcdD, n3n3);

        return;
    }

    const V4 inverse = reciprocal(signedVolume);  // 0x89B662
    simplex.v[0].lambda = V4::splat(volA) * inverse;
    simplex.v[1].lambda = V4::splat(volB) * inverse;
    simplex.v[2].lambda = V4::splat(volC) * inverse;
    simplex.v[3].lambda = V4::splat(volD) * inverse;
}

}  // namespace

void solve(Simplex& simplex) {
    if (simplex.count == 2) {
        solve2(simplex);
    } else if (simplex.count == 3) {
        solve3(simplex);
    } else if (simplex.count == 4) {
        solve4(simplex);
    }
}

}  // namespace LyN::MotionLibrary::Gjk

namespace LyN::MotionLibrary {

namespace {

// The hull's vertex furthest along −d: −d into the hull's frame (each row's products summed
// (y + x) + z), the support map's vertex (0x8F6920 -> 0x8F6720), into the world
struct HullSide {
    const Frame& frame;
    const ShapeConvex& hull;

    V4 vertex(u32 index) const { return frame.apply(V4::from(hull.points[index])); }
    u32 along(V4 direction) const {
        const V4 local = rowDots(frame.rotation(), -direction);
        return hull.supportMap.support(hull.points.data(), u32(hull.points.size()), local.xyz());
    }
};

// 0x89ED50's supports
struct HullPointSupport {
    HullSide hull;
    V4 point;

    GjkPoint first() const { return {0, 0, hull.vertex(0), point}; }
    GjkPoint along(V4 direction) const {
        // 0x89EF78
        const u32 index = hull.along(direction);
        return {index, 0, hull.vertex(index), point};
    }
};

// 0x8A1220's supports
struct HullSegmentSupport {
    HullSide hull;
    const V4* segment;

    GjkPoint first() const { return {0, 0, hull.vertex(0), segment[0]}; }
    GjkPoint along(V4 direction) const {
        // 0x8A145D
        const u32 index = hull.along(direction);
        const u32 end = 0.0f < dot3(segment[1] - segment[0], direction) ? 1u : 0u;
        return {index, end, hull.vertex(index), segment[end]};
    }
};

}  // namespace

GjkResult gjkHullPoint(const Frame& hullFrame, const ShapeConvex& hull, V4 point, i32 maxIterations) {
    // 0x89ED50
    return runGjk(HullPointSupport{{hullFrame, hull}, point}, maxIterations);
}

GjkResult gjkHullSegment(const Frame& hullFrame, const ShapeConvex& hull, const V4 segment[2], i32 maxIterations) {
    // 0x8A1220
    return runGjk(HullSegmentSupport{{hullFrame, hull}, segment}, maxIterations);
}

namespace {

// 0x899D40's supports, inlined there: the box's corner furthest along −d (the signs of −d in the
// box's frame: feature bits 0x100 x, 0x10 y, 0x1 z negative, Gjk::kBoxFeature*Negative), the
// segment's end furthest along d (its second when (p1 − p0)·d > 0)
struct BoxSegmentSupport {
    const Frame& box;
    V4 halfExtents;
    const V4* segment;

    GjkPoint first() const {
        // the corner (+, +, +) and the segment's first end
        return {0, 0, box.apply(V4{halfExtents.x, halfExtents.y, halfExtents.z, 0.0f}), segment[0]};
    }

    GjkPoint along(V4 direction) const {
        // 0x899F88
        const V4 local = rowDots(box.rotation(), -direction);
        const f32 reach = dot3(segment[1] - segment[0], direction);
        u32 feature = 0;

        if (local.x < 0.0f) feature = Gjk::kBoxFeatureXNegative;
        if (local.z < 0.0f) feature |= Gjk::kBoxFeatureZNegative;
        if (local.y < 0.0f) feature |= Gjk::kBoxFeatureYNegative;
        const u32 end = 0.0f < reach ? 1u : 0u;
        const V4 corner{feature & Gjk::kBoxFeatureXMask ? -halfExtents.x : halfExtents.x,
                        feature & Gjk::kBoxFeatureYMask ? -halfExtents.y : halfExtents.y,
                        feature & Gjk::kBoxFeatureZMask ? -halfExtents.z : halfExtents.z, 0.0f};

        return {feature, end, box.apply(corner), segment[end]};
    }
};

}  // namespace

GjkResult gjkBoxSegment(const Frame& boxFrame, V4 halfExtents, const V4 segment[2], i32 maxIterations) {
    // 0x899D40
    return runGjk(BoxSegmentSupport{boxFrame, halfExtents, segment}, maxIterations);
}

namespace {

constexpr f32 kSmallLaneLimit = std::bit_cast<f32>(0x38800000u);  // 0xCB3790: 2^−14 in every lane

// Every lane's magnitude at most the limit (ANDPS 0x7FFFFFFF, CMPLEPS, MOVMSKPS = 0xF)
bool small(V4 v) {
    return std::fabs(v.x) <= kSmallLaneLimit && std::fabs(v.y) <= kSmallLaneLimit &&
           std::fabs(v.z) <= kSmallLaneLimit && std::fabs(v.w) <= kSmallLaneLimit;
}

// [I] Our safety net, deviation 15 (docs/deviations.md). The exe's two loops end only on the portal tests and the
// "no progress" test (0x91ACF0 has no counter), every one of them a CMPLEPS / CMPLTPS that is false on a NaN: a pair
// with a non-finite lane (a body whose position is NaN) never ends them and the game hangs. Ours leaves a pair that
// has gone non-finite, or that has not ended after kMaxSteps steps of either loop, as no overlap. No finite pair of
// the data's shapes needs more than a few dozen steps (ZD_MPR_STATS=1 prints the most any run took; kMaxSteps is far
// above it). ZD_MPR_UNGUARDED=1 gives the exe's behaviour back (the hang the regress check reproduces).
constexpr u32 kMaxSteps = 1024;

bool finite(V4 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::isfinite(v.w); }

bool guarded() {
    static const bool on = Gear::switchGet("ZD_MPR_UNGUARDED") == nullptr;
    return on;
}

struct Stats {
    std::atomic<u32> portal{0};
    std::atomic<u32> refine{0};
    bool on = Gear::switchGet("ZD_MPR_STATS") != nullptr;
    ~Stats() {
        if (on)
            std::fprintf(stderr, "mpr-stats: most portal steps %u, most refinement steps %u\n", portal.load(),
                         refine.load());
    }

    static void raise(std::atomic<u32>& most, u32 steps) {
        u32 current = most.load();
        while (steps > current && !most.compare_exchange_weak(current, steps)) {}
    }
};

Stats stats;

}  // namespace

// In mprOverlap v0 is the portal's start (the centres' difference), v1, v2, v3 the portal's three
// corners and v4 the support point the refinement tests; `normal` the portal's (or the search's)
// direction. A step that ends the test early (an overlap or a miss) returns at once.
//
// Kept whole (about 80 lines): the three stages share the portal's corners.
bool mprOverlap(const CollisionPair& pair) {
    // 0x91ACF0: the frames' w lanes masked (0xDB5B20)
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);
    const Shape& shapeA = *pair.shapeA;
    const Shape& shapeB = *pair.shapeB;

    // The difference B − A's point farthest along n: B's support along n (its direction in B's frame,
    // the rows' sums) minus A's along −n, both into the world
    auto support = [&](V4 direction) {
        const V4 pointA = frameA.apply(shapeA.support(rowDots(frameA.rotation(), -direction)));
        const V4 pointB = frameB.apply(shapeB.support(rowDots(frameB.rotation(), direction)));
        return pointB - pointA;
    };

    // The portal's start: the centres' difference (vt+0x34 into the world)
    const V4 centerA = frameA.apply(V4::from(shapeA.centerOfMass()).masked());
    const V4 centerB = frameB.apply(V4::from(shapeB.centerOfMass()).masked());
    const V4 v0 = centerB - centerA;

    if (guarded() && !finite(v0)) return false;  // [I] deviation 15
    if (small(v0)) return true;
    V4 normal = -v0;
    V4 v1 = support(normal);
    if (dot3(v1, normal) <= 0.0f) return false;
    normal = cross4(v1, v0);
    if (small(normal)) return true;
    V4 v2 = support(normal);
    if (dot3(v2, normal) <= 0.0f) return false;
    normal = cross4(v1 - v0, v2 - v0);  // 0x8D0B10
    if (0.0f < dot3(normal, v0)) {
        std::swap(v1, v2);  // 0x87BE80
        normal = -normal;
    }

    // The portal: a third point whose triangle with v1 and v2 the ray from v0 through the origin
    // crosses
    V4 v3;
    for (u32 step = 0;; step++) {
        if (stats.on) Stats::raise(stats.portal, step);
        if (guarded() && (step >= kMaxSteps || !finite(normal))) return false;  // [I] deviation 15
        v3 = support(normal);
        if (dot3(v3, normal) <= 0.0f) return false;
        if (dot3(cross4(v1, v3), v0) < 0.0f) {
            v2 = v3;
            normal = cross4(v1 - v0, v3 - v0);
            continue;
        }

        if (dot3(cross4(v3, v2), v0) < 0.0f) {
            v1 = v3;
            normal = cross4(v3 - v0, v2 - v0);
            continue;
        }

        break;
    }

    // Its refinement: the origin inside the portal is an overlap; a support point not beyond it,
    // or the portal not moving, a miss
    for (u32 step = 0;; step++) {
        if (stats.on) Stats::raise(stats.refine, step);
        normal = cross4(v2 - v1, v3 - v1);
        if (guarded() && (step >= kMaxSteps || !finite(normal))) return false;  // [I] deviation 15
        if (0.0f <= dot3(v1, normal)) return true;
        const V4 v4 = support(normal);
        normal = normal * (V4::splat(1.0f) / sqrt4(dot4(normal, normal)));  // 0x8DF5B0
        if (0.0f <= -dot3(v4, normal)) return false;                         // 0x879770, 0x8D00D0
        if (dot3(v4 - v3, normal) <= 0.0f) return false;                     // 0x878F80
        const V4 side = cross4(v4, v0);
        if (0.0f < dot3(v1, side)) {  // 0x878FA0
            if (0.0f < dot3(v2, side)) {
                v1 = v4;
            } else {
                v3 = v4;
            }
        } else {
            if (0.0f < dot3(v3, side)) {
                v2 = v4;
            } else {
                v1 = v4;
            }
        }
    }
}

}  // namespace LyN::MotionLibrary
