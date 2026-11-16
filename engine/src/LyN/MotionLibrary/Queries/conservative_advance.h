#pragma once

#include <bit>

#include "MotionLibrary/Collision/gjk_sides.h"

// The sweeps' conservative advancement (docs/formats/motion_library.md 9.3), one routine per pair
// of GJK sides with the same body: 0x8C9130 sphere–sphere, 0x8C7FC0 sphere–box, 0x8CA230
// sphere–capsule, 0x8C89C0 sphere–hull, 0x8CA950 sphere–triangle, 0x8C9790 capsule–sphere,
// 0x8C82E0 capsule–box, 0x8C9B10 capsule–capsule, 0x8C8D50 capsule–hull, 0x8CAD10
// capsule–triangle. A (the shape, radius rA, velocity vA) and B (the swept sphere's centre or
// capsule's segment, radius rB, velocity vB: the sweep's delta) at their GJK distance: within the
// radii and the 1 mm skin to start, no hit (the time 0); else, at most `maxIterations` steps: the
// unit direction n from B's closest point to A's, the closing speed n·(vB − vA) (no hit when not
// positive), the time advanced by (distance − radii − skin) / speed (no hit past 1, done when it
// grows less than 1.0000119 times), both sides moved there and their distance taken again (done at
// 0 or within the skin). The hit: the time, the normal −n, A's point its closest less rA·n, B's its
// closest plus rB·n. Every operation is a packed one, the sums (y + x) + z; the values are splats.
namespace LyN::MotionLibrary {

struct AdvanceOut {
    f32 t = 0;     // +0
    Vec3 onA;      // +4: A's surface point
    Vec3 onB;      // +0x10: B's
    Vec3 normal;   // +0x1C: from A to B
};

template <class A, class B>
bool conservativeAdvance(const A& a, f32 rA, V4 vA, const B& b, f32 rB, V4 vB, bool output, i32 maxIterations,
                         AdvanceOut& out) {
    const V4 skin = V4::splat(std::bit_cast<f32>(0x3A83126Fu));      // 0xCB28B0: 0.001
    const V4 growth = V4::splat(std::bit_cast<f32>(0x3F800064u));    // 0xCB28D0: 1.0000119
    const V4 one = V4::splat(1.0f);                                   // 0xD25210

    out.t = std::bit_cast<f32>(0x7F7FFFFFu);
    const V4 vrel = vB - vA;
    const V4 R = V4::splat(rA) + V4::splat(rB);
    V4 t{}, n{};
    GjkResult g = Gjk::distance(a, b, 16);
    const V4 Rs = skin + R;

    if (g.distance.x <= Rs.x) {  // (CMPLEPS, all four lanes: the splats agree)
        out.t = 0.0f;
        return false;
    }

    V4 onA = g.onA, onB = g.onB;
    if (Rs.x < g.distance.x) {
        A pa = a;
        B pb = b;
        bool done = false;

        for (i32 left = maxIterations; left-- != 0;) {
            onA = g.onA;
            onB = g.onB;
            const V4 d = onA - onB;
            const V4 dd = d * d;
            const V4 l2 = (dd.yyyy() + dd.xxxx()) + dd.zzzz();

            n = (one / sqrt4(l2)) * d;
            const V4 p = n * vrel;
            const V4 s = (p.yyyy() + p.xxxx()) + p.zzzz();
            if (s.x <= 0.0f) return false;  // separating
            const V4 tNew = (((g.distance - R) - skin) / s) + t;
            if (one.x < tNew.x) return false;  // beyond the sweep
            if (tNew.x < (growth * t).x) {     // converged: the hit at t
                done = true;
                break;
            }

            const V4 step = tNew - t;
            pa.move(vA * step);
            pb.move(step * vB);
            t = tNew;
            const GjkResult g2 = Gjk::distance(pa, pb, 16);
            if (g2.distance.x == 0.0f) {  // touching: the last closest points
                done = true;
                break;
            }

            g = g2;
            if (!(Rs.x < g.distance.x)) {  // within the skin: these closest points
                onA = g.onA;
                onB = g.onB;
                done = true;
                break;
            }
        }

        if (!done) {
            onA = g.onA;
            onB = g.onB;
        }
    }

    if (output) {
        out.t = t.x;
        const V4 nn = -n;
        out.normal = nn.xyz();
        const V4 m = -nn;
        out.onA = (onA - V4::splat(rA) * m).xyz();
        out.onB = (V4::splat(rB) * m + onB).xyz();
    }

    return true;
}

}  // namespace LyN::MotionLibrary
