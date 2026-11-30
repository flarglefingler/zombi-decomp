// BodyBoxes (source): the boxes the owners give their sweep-and-prune reference, transcribed from ZOMBI.exe (0xB76AE0,
// 0xB755C0, 0xBBA200), built with -ffp-contract=off like the exe's scalar SSE. Specified by
// docs/formats/sweep_and_prune.md.
#include "SweepAndPrune/BodyBoxes.h"

#include <bit>

namespace LyN::SweepAndPrune {

namespace {

// What a box starts from before its corners are taken in (0xB76AE0): just inside the largest floats
constexpr f32 kBoxStartLow = std::bit_cast<f32>(0x7F7FFFF8u);
constexpr f32 kBoxStartHigh = std::bit_cast<f32>(0xFF7FFFF8u);

constexpr u32 kCorners = 8;

// 0xB755C0, 0xBBA200: the radius times the largest of the transform's three scales (found by two compares)
f32 radiusScaled(f32 radius, const LyN::Math::TrMatrix& transform) {
    const Gear::Vec3 scale = LyN::Math::scaleOf(transform);

    f32 largest = scale.x;
    if (scale.x - scale.y < 0.0f) largest = scale.y;

    f32 largestOfThree = largest;
    if (largest - scale.z < 0.0f) largestOfThree = scale.z;

    return radius * largestOfThree;
}

// The box of a centre turned by the transform and a radius either way (the tail of 0xB755C0 and 0xBBA200)
BoxWords aroundCentre(Gear::Vec3 center, f32 radius, const LyN::Math::TrMatrix& transform) {
    const Gear::Vec3 turned = LyN::Math::mulVector(transform, center);

    BoxWords box{};
    box[0] = center.x;
    box[1] = center.y;
    box[2] = center.z;

    const f32 negative = -radius;
    box[3] = negative + turned.x;
    box[4] = negative + turned.y;
    box[5] = negative + turned.z;
    box[6] = radius + turned.x;
    box[7] = radius + turned.y;
    box[8] = radius + turned.z;
    return box;
}

}  // namespace

BoxWords boxTurned(Gear::Vec3 low, Gear::Vec3 high, const LyN::Math::TrMatrix& transform) {
    // 0xB76AE0: the eight corners (the bit 0 of the corner picks x: set the low one, clear the high one; bit 1 y, bit
    // 2 z) turned by the transform's axes, and the lowest and highest of each coordinate kept
    BoxWords box{};
    box[3] = kBoxStartLow;
    box[4] = kBoxStartLow;
    box[5] = kBoxStartLow;
    box[6] = kBoxStartHigh;
    box[7] = kBoxStartHigh;
    box[8] = kBoxStartHigh;

    for (u32 corner = 0; corner < kCorners; corner++) {
        const Gear::Vec3 point{(corner & 1) == 0 ? high.x : low.x, (corner & 2) == 0 ? high.y : low.y,
                               (corner & 4) == 0 ? high.z : low.z};
        const Gear::Vec3 turned = LyN::Math::mulVector(transform, point);

        if (turned.x - box[3] < 0.0f) box[3] = turned.x;
        if (turned.y - box[4] < 0.0f) box[4] = turned.y;
        if (turned.z - box[5] < 0.0f) box[5] = turned.z;
        if (box[6] - turned.x < 0.0f) box[6] = turned.x;
        if (box[7] - turned.y < 0.0f) box[7] = turned.y;
        if (box[8] - turned.z < 0.0f) box[8] = turned.z;
    }

    return box;
}

BoxWords sphereBox(Gear::Vec3 center, f32 radius, const LyN::Math::TrMatrix& transform, bool scaleRadius) {
    // 0xB755C0: the radius' absolute value, scaled when asked
    f32 size = std::fabs(radius);
    if (scaleRadius) size = radiusScaled(size, transform);

    return aroundCentre(center, size, transform);
}

BoxWords ellipsoidBox(Gear::Vec3 center, Gear::Vec3 radii, const LyN::Math::TrMatrix& transform, bool scaleRadius) {
    // 0xBBA200: the largest radius (x first on a tie with y, then that against z), scaled when asked
    f32 largest = radii.y;
    if (0.0f <= radii.x - radii.y) largest = radii.x;

    f32 size = radii.z;
    if (0.0f <= largest - radii.z) size = largest;

    if (scaleRadius) size = radiusScaled(size, transform);

    return aroundCentre(center, size, transform);
}

}  // namespace LyN::SweepAndPrune
