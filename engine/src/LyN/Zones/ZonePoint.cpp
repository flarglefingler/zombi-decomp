#include "Zones/Zone.h"

#include <cmath>

#include "Math/Trmatrix.h"

// ZonePoint (source): the zone's random point (0x775940), the old `zone_point` source. It is its own file because it
// is built with -ffp-contract=off (the exe's products there are not fused) while Zone.cpp is not.

namespace LyN::Zones {

namespace {

// 0x479230 on a 4x4 block's first three rows: x·row0 + y·row1 + z·row2 in the exe's order (the x component adds
// y first, the others add in x, y, z order). `m` is the block at +0x00 (the scaled axes) or +0x40 (the unscaled ones).
Gear::Vec3 mulBlock(const f32* m, Gear::Vec3 v) {
    return {m[4] * v.y + v.x * m[0] + m[8] * v.z, m[1] * v.x + m[5] * v.y + m[9] * v.z,
            m[2] * v.x + m[6] * v.y + m[10] * v.z};
}

// 0x775500: the box's two corners (the centre plus t_Min, plus t_Max) in the object's space, the object's scale on each
// when it applies
void boxCorners(const Zone& zone, bool scales, const LyN::Math::TrMatrix& t, Gear::Vec3& a, Gear::Vec3& b) {
    a = {zone.center.x + zone.min.x, zone.center.y + zone.min.y, zone.center.z + zone.min.z};
    b = {zone.center.x + zone.max.x, zone.center.y + zone.max.y, zone.center.z + zone.max.z};
    if (!scales) return;
    const Gear::Vec3 s = LyN::Math::scaleOf(t);
    a = {a.x * s.x, a.y * s.y, a.z * s.z};
    b = {b.x * s.x, b.y * s.y, b.z * s.z};
}

// u·a + (1 − u)·b per component (0x00D250C0 is 1.0)
Gear::Vec3 between(Gear::Vec3 draw, Gear::Vec3 a, Gear::Vec3 b) {
    return {draw.x * a.x + (1.0f - draw.x) * b.x, draw.y * a.y + (1.0f - draw.y) * b.y,
            draw.z * a.z + (1.0f - draw.z) * b.z};
}

}  // namespace

Gear::Vec3 Zone::randomPoint(const Gear::Mat4& objectWorld, Gear::Vec3 draw) const {
    return randomPoint(LyN::Math::TrMatrix::fromMat4(objectWorld), draw);
}

Gear::Vec3 Zone::randomPoint(const LyN::Math::TrMatrix& t, Gear::Vec3 draw) const {
    // 0x775940: `draw` is three values of [0, 1) (the table's, 0x6E0D70). The object's block is the owner's
    // (0x62F340 brought it up to date); the zone's own copy of it (0x75CEA0) is the same for shapes 0 and 1, and for
    // shapes 2 and 3 keeps the zone's matrix as it was made, at the owner's position.
    const bool scales = t.scaled() && !(flags & 1);  // 0x775780 / 0x775500: the object's scale applies to the shape
    switch (shape) {
        case 0: {
            // 0x775780: the centre through the block (the scaled axes when the scale applies, else the unscaled
            // ones) plus the position; the radius times the largest of the scales
            Gear::Vec3 centre;
            f32 reach = radius;
            if (scales) {
                const Gear::Vec3 s = LyN::Math::scaleOf(t);
                f32 largest = s.x - s.y >= 0.0f ? s.x : s.y;
                if (!(largest - s.z >= 0.0f)) largest = s.z;
                centre = mulBlock(t.m, this->center);
                reach = radius * largest;
            } else {
                centre = mulBlock(t.r, this->center);
            }

            centre = {centre.x + t.t.x, centre.y + t.t.y, centre.z + t.t.z};
            constexpr f32 kTwoPi = 6.2831855f;  // 0x00CA6EB0
            const f32 a = draw.x * kTwoPi;
            const f32 b = draw.y * kTwoPi;
            const f32 r = draw.z * reach;

            // (0xAA2080 is sinf and 0xAA20CC cosf: the exe calls sinf(a), cosf(b), cosf(a), cosf(b), sinf(b))
            const f32 sinA = std::sin(a);
            const f32 cosB = std::cos(b);
            const f32 x = r * sinA * cosB;
            const f32 cosA = std::cos(a);
            const f32 cosB2 = std::cos(b);
            const f32 y = r * cosA * cosB2;
            const f32 sinB = std::sin(b);
            const f32 z = r * sinB;

            return {x + centre.x, y + centre.y, z + centre.z};
        }
        case 1:
        case 3: {
            Gear::Vec3 a, b;
            boxCorners(*this, scales, t, a, b);
            const Gear::Vec3 p = between(draw, a, b);

            // The zone's block: the owner's for shape 1; shape 3 keeps its own, [I] the identity from the constructor
            // (0x75C8A0). Flag 1 takes the unscaled axes, else the scaled ones.
            static constexpr f32 kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            const f32* block = shape == 3 ? kIdentity : (flags & 1) ? t.r : t.m;
            const Gear::Vec3 v = mulBlock(block, p);

            return {v.x + t.t.x, v.y + t.t.y, v.z + t.t.z};
        }
        case 2: {
            // The corners moved to the owner's position, without its rotation
            Gear::Vec3 a, b;
            boxCorners(*this, scales, t, a, b);
            a = {a.x + t.t.x, a.y + t.t.y, a.z + t.t.z};
            b = {b.x + t.t.x, b.y + t.t.y, b.z + t.t.z};

            return between(draw, a, b);
        }
        default:
            return {};  // the exe's switch has no other case
    }
}

}  // namespace LyN::Zones
