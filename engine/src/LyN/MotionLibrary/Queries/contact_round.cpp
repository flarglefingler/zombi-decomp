#include "MotionLibrary/Queries/contact_round.h"

namespace LyN::MotionLibrary {

u32 roundContact(const GjkResult& g, f32 rA, f32 rB, Contact& out) {
    // The radii are splats, as is the distance: the three lanes the test reads (MOVMSKPS & 7) agree
    const V4 gap = (g.distance - V4::splat(rB)) - V4::splat(rA);
    constexpr f32 kApart = 1e-05f;  // 0x3727C5AC
    if (!(kApart < gap.x && kApart < gap.y && kApart < gap.z)) return 0;
    const V4 dir = (g.onA - g.onB) / g.distance;
    const V4 a = V4::splat(rB) * dir + g.onB;
    const V4 b = V4::splat(rA) * (-dir) + g.onA;

    out.separation = gap.x;
    out.normal = {dir.x, dir.y, dir.z};
    out.pointA = {a.x, a.y, a.z};
    out.pointB = {b.x, b.y, b.z};

    return 1;
}

}  // namespace LyN::MotionLibrary
