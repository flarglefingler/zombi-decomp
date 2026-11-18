#include "Zones/Zone.h"

#include <cmath>

#include "Math/Trmatrix.h"

// ZonePoint (source): the zone's random point (0x775940), the old `zone_point` source. It is its own file because it
// is built with -ffp-contract=off (the exe's products there are not fused) while Zone.cpp is not: the arithmetic of
// the file keeps the exe's order and is not to be regrouped.
// Specified by docs/formats/physics.md 3.3 (the sound kits' localizer mode 1 draws these points).

namespace LyN::Zones {

namespace {

constexpr f32 kTwoPi = 6.2831855f;  // 0x00CA6EB0

// 0x479230 on a 4x4 block's first three rows: x·row0 + y·row1 + z·row2 in the exe's order (the x component adds
// y first, the others add in x, y, z order). `block` is the block at +0x00 (the scaled axes) or +0x40 (the unscaled
// ones).
Gear::Vec3 mulBlock(const f32* block, Gear::Vec3 vector) {
    return {block[4] * vector.y + vector.x * block[0] + block[8] * vector.z,
            block[1] * vector.x + block[5] * vector.y + block[9] * vector.z,
            block[2] * vector.x + block[6] * vector.y + block[10] * vector.z};
}

// 0x775500: the box's two corners (the centre plus t_Min, plus t_Max) in the object's space, the object's scale on each
// when it applies
void boxCorners(const Zone& zone, bool scales, const LyN::Math::TrMatrix& transform, Gear::Vec3& cornerMin,
                Gear::Vec3& cornerMax) {
    cornerMin = {zone.center.x + zone.min.x, zone.center.y + zone.min.y, zone.center.z + zone.min.z};
    cornerMax = {zone.center.x + zone.max.x, zone.center.y + zone.max.y, zone.center.z + zone.max.z};
    if (!scales) return;

    const Gear::Vec3 scale = LyN::Math::scaleOf(transform);
    cornerMin = {cornerMin.x * scale.x, cornerMin.y * scale.y, cornerMin.z * scale.z};
    cornerMax = {cornerMax.x * scale.x, cornerMax.y * scale.y, cornerMax.z * scale.z};
}

// u·a + (1 − u)·b per component (0x00D250C0 is 1.0)
Gear::Vec3 between(Gear::Vec3 draw, Gear::Vec3 cornerA, Gear::Vec3 cornerB) {
    return {draw.x * cornerA.x + (1.0f - draw.x) * cornerB.x, draw.y * cornerA.y + (1.0f - draw.y) * cornerB.y,
            draw.z * cornerA.z + (1.0f - draw.z) * cornerB.z};
}

}  // namespace

Gear::Vec3 Zone::randomPoint(const Gear::Mat4& objectWorld, Gear::Vec3 draw) const {
    return randomPoint(LyN::Math::TrMatrix::fromMat4(objectWorld), draw);
}

Gear::Vec3 Zone::randomPoint(const LyN::Math::TrMatrix& transform, Gear::Vec3 draw) const {
    // 0x775940: `draw` is three values of [0, 1) (the table's, 0x6E0D70). The object's block is the owner's
    // (0x62F340 brought it up to date); the zone's own copy of it (0x75CEA0) is the same for shapes 0 and 1, and for
    // shapes 2 and 3 keeps the zone's matrix as it was made, at the owner's position.
    // 0x775780 / 0x775500: the object's scale applies to the shape
    const bool scales = transform.scaled() && !(flags & kFlagScaleNotApplied);

    switch (shape) {
        case kShapeSphere: {
            // 0x775780: the centre through the block (the scaled axes when the scale applies, else the unscaled
            // ones) plus the position; the radius times the largest of the scales
            Gear::Vec3 centre;
            f32 reach = radius;

            if (scales) {
                const Gear::Vec3 scale = LyN::Math::scaleOf(transform);
                f32 largest = scale.x - scale.y >= 0.0f ? scale.x : scale.y;
                if (!(largest - scale.z >= 0.0f)) largest = scale.z;

                centre = mulBlock(transform.m, this->center);
                reach = radius * largest;
            } else {
                centre = mulBlock(transform.r, this->center);
            }

            centre = {centre.x + transform.t.x, centre.y + transform.t.y, centre.z + transform.t.z};

            const f32 angleX = draw.x * kTwoPi;
            const f32 angleY = draw.y * kTwoPi;
            const f32 distance = draw.z * reach;

            // (0xAA2080 is sinf and 0xAA20CC cosf: the exe calls sinf(a), cosf(b), cosf(a), cosf(b), sinf(b))
            const f32 sinAngleX = std::sin(angleX);
            const f32 cosAngleY = std::cos(angleY);
            const f32 x = distance * sinAngleX * cosAngleY;

            const f32 cosAngleX = std::cos(angleX);
            const f32 cosAngleYAgain = std::cos(angleY);
            const f32 y = distance * cosAngleX * cosAngleYAgain;

            const f32 sinAngleY = std::sin(angleY);
            const f32 z = distance * sinAngleY;

            return {x + centre.x, y + centre.y, z + centre.z};
        }
        case kShapeBox:
        case kShapeBoxIdentity: {
            Gear::Vec3 cornerA, cornerB;
            boxCorners(*this, scales, transform, cornerA, cornerB);

            const Gear::Vec3 inside = between(draw, cornerA, cornerB);

            // The zone's block: the owner's for shape 1; shape 3 keeps its own, [I] the identity from the constructor
            // (0x75C8A0). Flag 1 takes the unscaled axes, else the scaled ones.
            static constexpr f32 kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            const f32* block = transform.m;
            if (shape == kShapeBoxIdentity)
                block = kIdentity;
            else if (flags & kFlagScaleNotApplied)
                block = transform.r;

            const Gear::Vec3 moved = mulBlock(block, inside);

            return {moved.x + transform.t.x, moved.y + transform.t.y, moved.z + transform.t.z};
        }
        case kShapeBoxAtPosition: {
            // The corners moved to the owner's position, without its rotation
            Gear::Vec3 cornerA, cornerB;
            boxCorners(*this, scales, transform, cornerA, cornerB);

            cornerA = {cornerA.x + transform.t.x, cornerA.y + transform.t.y, cornerA.z + transform.t.z};
            cornerB = {cornerB.x + transform.t.x, cornerB.y + transform.t.y, cornerB.z + transform.t.z};

            return between(draw, cornerA, cornerB);
        }
        default:
            return {};  // the exe's switch has no other case
    }
}

}  // namespace LyN::Zones
