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

// Gjk (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   gjk_simplex.cpp                    (no class of its own)
//   gjk_hull.cpp                       (no class of its own)
//   gjk_box_segment.cpp                (no class of its own)
//   Mpr.cpp                            (no class of its own)

namespace LyN::MotionLibrary::Gjk {

// The GJK's simplex solver (gjk.h), the same code in its three routines: 0x899D40 (two points at
// 0x89BCE6, three at 0x89B717, four at 0x89A3AD), 0x89ED50 (0x8A0AA7, 0x8A0526, 0x89F290) and
// 0x8A1220 (0x8A2FC7, 0x8A2A4F, 0x8A17CD). The addresses below are 0x899D40's.
namespace {

const V4 kOne = V4::splat(1.0f);  // 0xD25210

// 0x8DF670: 1 / x, the w lane cleared
V4 reciprocal(f32 x) { return (kOne / V4::splat(x)).masked(); }

// 0x89BCE6: two points (the newest B): A's region, B's, or the segment between them
void solve2(Simplex& s) {
    const V4 a = s.v[0].w, b = s.v[1].w;
    const V4 ab = b - a;
    const f32 abB = dot3(ab, b);
    const f32 abA = -dot3(ab, a);
    const f32 abab = dot3(ab, ab);

    if (abA <= 0.0f) {
        s.count = 1;
        s.v[0].lambda = kOne;
        return;
    }

    if (abB <= 0.0f) {  // 0x89BDA7
        s.v[0] = s.v[1];
        s.v[0].lambda = kOne;
        s.count = 1;
        return;
    }

    const V4 inv = reciprocal(abab);  // 0x89BDD6
    s.v[0].lambda = V4::splat(abB) * inv;
    s.v[1].lambda = V4::splat(abA) * inv;
}

// 0x89B717: three points (the newest C): C's region, then the edges AB (without its ends'
// tests), BC, CA, else the triangle; the weights from the normal n = AB × AC and the origin's
// cross products
void solve3(Simplex& s) {
    const V4 a = s.v[0].w, b = s.v[1].w, c = s.v[2].w;
    const V4 ab = b - a;
    const f32 abB = dot3(ab, b), abA = -dot3(ab, a), abab = dot3(ab, ab);
    const V4 bc = c - b;
    const f32 bcC = dot3(bc, c), bcB = -dot3(bc, b), bcbc = dot3(bc, bc);
    const V4 ca = a - c;
    const f32 caA = dot3(ca, a), caC = -dot3(ca, c), caca = dot3(ca, ca);

    if (caC <= 0.0f && bcC <= 0.0f) {  // 0x89B95D
        s.v[0] = s.v[2];
        s.v[0].lambda = kOne;
        s.count = 1;
        return;
    }

    const V4 n = cross4(ab, c - a);  // 0x89B9C0
    const f32 wa = dot3(n, cross4(b, c));
    const f32 wb = dot3(n, cross4(c, a));
    const f32 wc = dot3(n, cross4(a, b));
    const f32 nn = dot3(n, n);

    if (wc <= 0.0f) {  // 0x89BAFC
        const V4 inv = reciprocal(abab);
        s.count = 2;
        s.v[0].lambda = V4::splat(abB) * inv;
        s.v[1].lambda = V4::splat(abA) * inv;

        return;
    }

    if (wa <= 0.0f && 0.0f < bcC && 0.0f < bcB) {  // 0x89BB77
        s.count = 2;
        s.v[0] = s.v[1];
        s.v[1] = s.v[2];
        const V4 inv = reciprocal(bcbc);
        s.v[0].lambda = V4::splat(bcC) * inv;
        s.v[1].lambda = V4::splat(bcB) * inv;

        return;
    }

    if (wb <= 0.0f && 0.0f < caA && 0.0f < caC) {  // 0x89BC27
        s.count = 2;
        s.v[1] = s.v[0];
        s.v[0] = s.v[2];
        const V4 inv = reciprocal(caca);
        s.v[0].lambda = V4::splat(caA) * inv;
        s.v[1].lambda = V4::splat(caC) * inv;

        return;
    }

    const V4 inv = reciprocal(nn);  // 0x89BCB2
    s.v[0].lambda = V4::splat(wa) * inv;
    s.v[1].lambda = V4::splat(wb) * inv;
    s.v[2].lambda = V4::splat(wc) * inv;
}

// 0x89A3AD: four points (the newest D): D's region, the edges AD, CD, BD, the faces ABC, ABD, ACD,
// BCD (each face's weights from its normal and the origin's cross products, the side away from
// the fourth point by the tetrahedron's signed volumes), else the inside (count 4: they overlap)
void solve4(Simplex& s) {
    const V4 a = s.v[0].w, b = s.v[1].w, c = s.v[2].w, d = s.v[3].w;
    const V4 ad = d - a;
    const f32 adD = dot3(ad, d), adA = -dot3(ad, a), adad = dot3(ad, ad);
    const V4 cd = d - c;
    const f32 cdD = dot3(cd, d), cdC = -dot3(cd, c), cdcd = dot3(cd, cd);
    const V4 db = b - d;
    const f32 dbB = dot3(db, b), dbD = -dot3(db, d), dbdb = dot3(db, db);

    if (adD <= 0.0f && cdD <= 0.0f && dbD <= 0.0f) {  // 0x89A628
        s.count = 1;
        s.v[0] = s.v[3];
        s.v[0].lambda = kOne;
        return;
    }

    // 0x89A657: the faces' normals and weights
    const V4 n0 = cross4(c - a, b - a);  // ABC
    const f32 abcA = dot3(n0, cross4(c, b)), abcC = dot3(n0, cross4(b, a)), abcB = dot3(n0, cross4(a, c));
    const f32 n0n0 = dot3(n0, n0);
    const V4 n1 = cross4(b - a, d - a);  // ABD
    const f32 abdA = dot3(n1, cross4(b, d)), abdB = dot3(n1, cross4(d, a)), abdD = dot3(n1, cross4(a, b));
    const f32 n1n1 = dot3(n1, n1);
    const V4 n2 = cross4(d - a, c - a);  // ACD
    const f32 acdA = dot3(n2, cross4(d, c)), acdD = dot3(n2, cross4(c, a)), acdC = dot3(n2, cross4(a, d));
    const f32 n2n2 = dot3(n2, n2);
    const V4 n3 = cross4(c - b, d - b);  // BCD
    const f32 bcdB = dot3(n3, cross4(c, d)), bcdC = dot3(n3, cross4(d, b)), bcdD = dot3(n3, cross4(b, c));
    const f32 n3n3 = dot3(n3, n3);

    if (acdC <= 0.0f && abdB <= 0.0f && 0.0f < adD && 0.0f < adA) {  // 0x89ABD4: AD
        s.v[1] = s.v[3];
        s.count = 2;
        const V4 inv = reciprocal(adad);
        s.v[0].lambda = V4::splat(adD) * inv;
        s.v[1].lambda = V4::splat(adA) * inv;

        return;
    }

    if (acdA <= 0.0f && bcdB <= 0.0f && 0.0f < cdD && 0.0f < cdC) {  // 0x89AC86: CD
        s.count = 2;
        s.v[0] = s.v[2];
        s.v[1] = s.v[3];
        const V4 inv = reciprocal(cdcd);
        s.v[0].lambda = V4::splat(cdD) * inv;
        s.v[1].lambda = V4::splat(cdC) * inv;

        return;
    }

    if (abdA <= 0.0f && bcdC <= 0.0f && 0.0f < dbB && 0.0f < dbD) {  // 0x89AD4E: BD (D first)
        s.count = 2;
        s.v[0] = s.v[3];
        const V4 inv = reciprocal(dbdb);
        s.v[0].lambda = V4::splat(dbB) * inv;
        s.v[1].lambda = inv * V4::splat(dbD);

        return;
    }

    // 0x89AE34: the signed volumes, turned positive by the tetrahedron's orientation
    const f32 volume = dot3(b - a, cross4(c - a, d - a));
    const f32 sign = volume < 0.0f ? -1.0f : 1.0f;
    const f32 volA = dot3(b, cross4(c, d)) * sign;
    const f32 volB = dot3(a, cross4(d, c)) * sign;
    const f32 volC = dot3(a, cross4(b, d)) * sign;
    const f32 volD = dot3(a, cross4(c, b)) * sign;
    const f32 vol = volume * sign;

    auto face = [&](f32 w0, f32 w1, f32 w2, f32 nn) {
        s.count = 3;
        const V4 inv = reciprocal(nn);
        s.v[0].lambda = V4::splat(w0) * inv;
        s.v[1].lambda = V4::splat(w1) * inv;
        s.v[2].lambda = V4::splat(w2) * inv;
    };

    if (volD <= 0.0f && 0.0f < abcA && 0.0f < abcC && 0.0f < abcB) {  // 0x89B1EB: ABC as A, C, B
        s.v[3] = s.v[1];
        s.v[1] = s.v[2];
        s.v[2] = s.v[3];
        face(abcA, abcC, abcB, n0n0);

        return;
    }

    if (volC <= 0.0f && 0.0f < abdA && 0.0f < abdB && 0.0f < abdD) {  // 0x89B357: ABD
        s.v[2] = s.v[3];
        face(abdA, abdB, abdD, n1n1);
        return;
    }

    if (volB <= 0.0f && 0.0f < acdA && 0.0f < acdD && 0.0f < acdC) {  // 0x89B487: ACD as A, D, C
        s.v[1] = s.v[3];
        face(acdA, acdD, acdC, n2n2);
        return;
    }

    if (volA <= 0.0f && 0.0f < bcdB && 0.0f < bcdC && 0.0f < bcdD) {  // 0x89B5B7: BCD
        s.v[0] = s.v[1];
        s.v[1] = s.v[2];
        s.v[2] = s.v[3];
        face(bcdB, bcdC, bcdD, n3n3);

        return;
    }

    const V4 inv = reciprocal(vol);  // 0x89B662
    s.v[0].lambda = V4::splat(volA) * inv;
    s.v[1].lambda = V4::splat(volB) * inv;
    s.v[2].lambda = V4::splat(volC) * inv;
    s.v[3].lambda = V4::splat(volD) * inv;
}

}  // namespace

void solve(Simplex& s) {
    if (s.count == 2)
        solve2(s);
    else if (s.count == 3)
        solve3(s);
    else if (s.count == 4)
        solve4(s);
}

}  // namespace LyN::MotionLibrary::Gjk

namespace LyN::MotionLibrary {

namespace {

// The hull's vertex furthest along −d: −d into the hull's frame (each row's products summed
// (y + x) + z), the support map's vertex (0x8F6920 -> 0x8F6720), into the world
struct HullSide {
    const Frame& frame;
    const ShapeConvex& hull;

    V4 vertex(u32 i) const { return frame.apply(V4::from(hull.points[i])); }
    u32 along(V4 dir) const {
        const V4 local = rowDots(frame.rotation(), -dir);
        return hull.supportMap.support(hull.points.data(), u32(hull.points.size()), local.xyz());
    }
};

// 0x89ED50's supports
struct HullPointSupport {
    HullSide hull;
    V4 point;

    GjkPoint first() const { return {0, 0, hull.vertex(0), point}; }
    GjkPoint along(V4 dir) const {
        // 0x89EF78
        const u32 i = hull.along(dir);
        return {i, 0, hull.vertex(i), point};
    }
};

// 0x8A1220's supports
struct HullSegmentSupport {
    HullSide hull;
    const V4* segment;

    GjkPoint first() const { return {0, 0, hull.vertex(0), segment[0]}; }
    GjkPoint along(V4 dir) const {
        // 0x8A145D
        const u32 i = hull.along(dir);
        const u32 end = 0.0f < dot3(segment[1] - segment[0], dir) ? 1u : 0u;
        return {i, end, hull.vertex(i), segment[end]};
    }
};

}  // namespace

GjkResult gjkHullPoint(const Frame& frame, const ShapeConvex& hull, V4 point, i32 maxIterations) {
    // 0x89ED50
    return runGjk(HullPointSupport{{frame, hull}, point}, maxIterations);
}

GjkResult gjkHullSegment(const Frame& frame, const ShapeConvex& hull, const V4 segment[2], i32 maxIterations) {
    // 0x8A1220
    return runGjk(HullSegmentSupport{{frame, hull}, segment}, maxIterations);
}

namespace {

// 0x899D40's supports, inlined there: the box's corner furthest along −d (the signs of −d in the
// box's frame: feature bits 0x100 x, 0x10 y, 0x1 z negative), the segment's end furthest along d
// (its second when (p1 − p0)·d > 0)
struct BoxSegmentSupport {
    const Frame& box;
    V4 he;
    const V4* segment;

    GjkPoint first() const {
        // the corner (+, +, +) and the segment's first end
        return {0, 0, box.apply(V4{he.x, he.y, he.z, 0.0f}), segment[0]};
    }

    GjkPoint along(V4 dir) const {
        // 0x899F88
        const V4 local = rowDots(box.rotation(), -dir);
        const f32 s = dot3(segment[1] - segment[0], dir);
        u32 feature = 0;

        if (local.x < 0.0f) feature = 0x100;
        if (local.z < 0.0f) feature |= 0x1;
        if (local.y < 0.0f) feature |= 0x10;
        const u32 end = 0.0f < s ? 1u : 0u;
        const V4 corner{feature & 0xF00 ? -he.x : he.x, feature & 0xF0 ? -he.y : he.y, feature & 0xF ? -he.z : he.z,
                        0.0f};

        return {feature, end, box.apply(corner), segment[end]};
    }
};

}  // namespace

GjkResult gjkBoxSegment(const Frame& box, V4 he, const V4 segment[2], i32 maxIterations) {
    // 0x899D40
    return runGjk(BoxSegmentSupport{box, he, segment}, maxIterations);
}

namespace {

constexpr f32 kEpsilon = std::bit_cast<f32>(0x38800000u);  // 0xCB3790: 2^−14 in every lane

// Every lane's magnitude at most the epsilon (ANDPS 0x7FFFFFFF, CMPLEPS, MOVMSKPS = 0xF)
bool small(V4 v) {
    return std::fabs(v.x) <= kEpsilon && std::fabs(v.y) <= kEpsilon && std::fabs(v.z) <= kEpsilon &&
           std::fabs(v.w) <= kEpsilon;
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
    std::atomic<u32> portal{0}, refine{0};
    bool on = Gear::switchGet("ZD_MPR_STATS") != nullptr;
    ~Stats() {
        if (on)
            std::fprintf(stderr, "mpr-stats: most portal steps %u, most refinement steps %u\n", portal.load(),
                         refine.load());
    }

    static void raise(std::atomic<u32>& most, u32 steps) {
        u32 old = most.load();
        while (steps > old && !most.compare_exchange_weak(old, steps)) {}
    }
};

Stats stats;

}  // namespace

bool mprOverlap(const CollisionPair& pair) {
    // 0x91ACF0: the frames' w lanes masked (0xDB5B20)
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);
    const Shape& sa = *pair.shapeA;
    const Shape& sb = *pair.shapeB;

    // The difference B − A's point farthest along n: B's support along n (its direction in B's frame,
    // the rows' sums) minus A's along −n, both into the world
    auto support = [&](V4 n) {
        const V4 pa = fa.apply(sa.support(rowDots(fa.rotation(), -n)));
        const V4 pb = fb.apply(sb.support(rowDots(fb.rotation(), n)));
        return pb - pa;
    };

    // The portal's start: the centres' difference (vt+0x34 into the world)
    const V4 ca = fa.apply(V4::from(sa.centerOfMass()).masked());
    const V4 cb = fb.apply(V4::from(sb.centerOfMass()).masked());
    const V4 v0 = cb - ca;

    if (guarded() && !finite(v0)) return false;  // [I] deviation 15
    if (small(v0)) return true;
    V4 n = -v0;
    V4 v1 = support(n);
    if (dot3(v1, n) <= 0.0f) return false;
    n = cross4(v1, v0);
    if (small(n)) return true;
    V4 v2 = support(n);
    if (dot3(v2, n) <= 0.0f) return false;
    n = cross4(v1 - v0, v2 - v0);  // 0x8D0B10
    if (0.0f < dot3(n, v0)) {
        std::swap(v1, v2);  // 0x87BE80
        n = -n;
    }

    // The portal: a third point whose triangle with v1 and v2 the ray from v0 through the origin
    // crosses
    V4 v3;
    for (u32 step = 0;; step++) {
        if (stats.on) Stats::raise(stats.portal, step);
        if (guarded() && (step >= kMaxSteps || !finite(n))) return false;  // [I] deviation 15
        v3 = support(n);
        if (dot3(v3, n) <= 0.0f) return false;
        if (dot3(cross4(v1, v3), v0) < 0.0f) {
            v2 = v3;
            n = cross4(v1 - v0, v3 - v0);
            continue;
        }

        if (dot3(cross4(v3, v2), v0) < 0.0f) {
            v1 = v3;
            n = cross4(v3 - v0, v2 - v0);
            continue;
        }

        break;
    }

    // Its refinement: the origin inside the portal is an overlap; a support point not beyond it,
    // or the portal not moving, a miss
    for (u32 step = 0;; step++) {
        if (stats.on) Stats::raise(stats.refine, step);
        n = cross4(v2 - v1, v3 - v1);
        if (guarded() && (step >= kMaxSteps || !finite(n))) return false;  // [I] deviation 15
        if (0.0f <= dot3(v1, n)) return true;
        const V4 v4 = support(n);
        n = n * (V4::splat(1.0f) / sqrt4(dot4(n, n)));  // 0x8DF5B0
        if (0.0f <= -dot3(v4, n)) return false;          // 0x879770, 0x8D00D0
        if (dot3(v4 - v3, n) <= 0.0f) return false;      // 0x878F80
        const V4 t = cross4(v4, v0);
        if (0.0f < dot3(v1, t)) {  // 0x878FA0
            if (0.0f < dot3(v2, t))
                v1 = v4;
            else
                v3 = v4;
        } else {
            if (0.0f < dot3(v3, t))
                v2 = v4;
            else
                v1 = v4;
        }
    }
}

}  // namespace LyN::MotionLibrary
