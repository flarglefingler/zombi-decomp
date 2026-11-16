#include "MotionLibrary/Collision/Mpr.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "MotionLibrary/Shapes/ShapesShape.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::MotionLibrary {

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
