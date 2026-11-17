#include "Sound/Snf/BindShape.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Sound/Snf/BindGeometry.h"
#include "Sound/Snf/BindPerimeter.h"

// The bind shapes' dispatch and the field's ray (BindShape.h): the inside test (vt+4) by the shape's type, the box test
// of a layer's bind (0x6DDF80, 0x6DE010), the open level's two clamps (0x84C080, 0x779A90), then the field's frame, its
// two conversions (0x6DF590, 0x6DF500) and the ray cast down onto its area mesh (0x7A6370). The shapes' small
// geometry is in BindGeometry.cpp, the type 4 perimeter in BindPerimeter.cpp, the progressions in BindProgress.cpp.
// Was: BindShape.cpp (the shapes' dispatch and open level), AreaRay.cpp (the field's frame and the ray cast).
// Specified in docs/formats/sound.md (Sound fields, Bind shapes, Runtime).

namespace LyN::Sound {

// The exe's single-precision operation order, without fused multiply-adds (CMakeLists.txt).
namespace {

using namespace Bindgeo;

// The smallest open level the progression's steepening divides by (0x84C080: 1 / max(level, 1e-6))
constexpr f32 kMinimumOpenLevel = 1e-06f;

// The size of the matrix the field's frame is made of: 16 floats, the rotation being the first three rows of four
constexpr int kFrameFloatCount = 16;
constexpr int kRotationFloatCount = 12;
constexpr int kRowStride = 4;

// What the field's cached triangle holds when there is none (the exe's -1, FieldRuntime.h kNoRayCache)
constexpr u32 kNoRayCache = SoundWorld::Field::kNoRayCache;

// A triangle's area tag (0x511E00): layer 0's area UID in its low half, layer 1's in its high half
constexpr u32 kAreaUidMask = 0xFFFF;
constexpr u32 kLayer1UidShift = 16;

// 0x84DD90 (types 2 and 6)
bool insideDoorQuad(const SoundField::Bind& shape, Gear::Vec3 local) {
    const V3 position = flat(local);

    // The quad's corners, p0 p1 on the first face and p2 p3 on the second (the quad in order is p0 p1 p3 p2)
    const V3 corner0 = flat(point(shape, 0));
    const V3 corner1 = flat(point(shape, 1));
    const V3 corner2 = flat(point(shape, 2));
    const V3 corner3 = flat(point(shape, 3));

    if (inQuad(position, corner0, corner1, corner3, corner2)) return true;

    // The transition zone beyond the first face, by depths 0 and 1
    const V3 firstFaceNormal = sideNormal(corner0, corner1);
    const V3 zoneEnd0 = offset(corner0, firstFaceNormal, at(shape.depths, 0));
    const V3 zoneEnd1 = offset(corner1, firstFaceNormal, at(shape.depths, 1));

    if (inQuad(position, corner0, zoneEnd0, zoneEnd1, corner1)) return true;

    // The one beyond the second face, by depths 2 and 3
    const V3 secondFaceNormal = sideNormal(corner3, corner2);
    const V3 zoneEnd2 = offset(corner2, secondFaceNormal, at(shape.depths, 2));
    const V3 zoneEnd3 = offset(corner3, secondFaceNormal, at(shape.depths, 3));

    if (inQuad(position, zoneEnd2, corner2, corner3, zoneEnd3)) return true;

    // The four corner sectors (the angles of corners 1 and 2 negated)
    if (inSector(position, corner0, zoneEnd0, at(shape.depths, 0), at(shape.angles, 0))) return true;
    if (inSector(position, corner1, zoneEnd1, at(shape.depths, 1), -at(shape.angles, 1))) return true;
    if (inSector(position, corner2, zoneEnd2, at(shape.depths, 2), -at(shape.angles, 2))) return true;

    return inSector(position, corner3, zoneEnd3, at(shape.depths, 3), at(shape.angles, 3));
}

// 0x856910 (type 7)
bool insideMidLine(const SoundField::Bind& shape, Gear::Vec3 local) {
    const V3 position = flat(local);
    if (inQuad(position, v3(point(shape, 0)), v3(point(shape, 1)), v3(point(shape, 2)), v3(point(shape, 3))))
        return true;

    // The half-ellipse of the first face (p0 p1, depths 0..2), then of the second (p2 p3, depths 3..5)
    const f32 firstFaceDepths[3] = {at(shape.depths, 0), at(shape.depths, 1), at(shape.depths, 2)};
    if (halfEllipse(position, v3(point(shape, 0)), v3(point(shape, 1)), firstFaceDepths, nullptr) > 0.0f) return true;

    const f32 secondFaceDepths[3] = {at(shape.depths, 3), at(shape.depths, 4), at(shape.depths, 5)};

    return halfEllipse(position, v3(point(shape, 2)), v3(point(shape, 3)), secondFaceDepths, nullptr) > 0.0f;
}

// 0x852FB0 (type 5)
bool insideLine(const SoundField::Bind& shape, Gear::Vec3 local) {
    const V3 position = v3(local);
    const V3 start = v3(point(shape, 0));
    const V3 end = v3(point(shape, 1));

    // The unit direction of the line (a null line gives the null vector)
    V3 direction{end.x - start.x, end.y - start.y, end.z - start.z};
    const f32 length =
        std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);  // 0x498C00

    if (length != 0.0f) {
        const f32 inverseLength = 1.0f / length;
        direction = {inverseLength * direction.x, inverseLength * direction.y, inverseLength * direction.z};
    } else {
        direction = {};
    }

    const V3 relative{position.x - start.x, position.y - start.y, position.z - start.z};

    // 0x498B10: relative × direction, its length the position's distance from the line
    const V3 crossed{relative.y * direction.z - direction.y * relative.z,
                     direction.x * relative.z - relative.x * direction.z,
                     direction.y * relative.x - relative.y * direction.x};
    const f32 depth = at(shape.depths, 0);

    if (!(lengthSq(crossed) < depth * depth)) return false;

    // Strictly between the line's ends
    const f32 fraction = alongFraction(position, start, end);

    return 0.0f < fraction && fraction < 1.0f;
}

// 0x84CA00 (type 0)
bool insideSegments(const SoundField::Bind& shape, Gear::Vec3 local) {
    const V3 position = flat(local);
    V3 start;
    V3 end;

    if (!zeroSegment(shape, position, start, end)) return false;

    // Between the segment's ends, inclusive
    const f32 fraction = alongFraction(position, start, end);

    return !(fraction < 0.0f || 1.0f < fraction);
}

}  // namespace

bool bindShapeInside(const SoundField::Bind& shape, Gear::Vec3 local) {
    switch (shape.type) {
        case 0:
            return insideSegments(shape, local);
        case 2:
        case 6:
            return insideDoorQuad(shape, local);
        case 4:
            return perimeterInside(shape, local);
        case 5:
            return insideLine(shape, local);
        case 7:
            return insideMidLine(shape, local);
        default:
            return false;
    }
}

bool bindShapeHolds(const SoundField::Bind& shape, Gear::Vec3 local) {
    // 0x6DDF80: below the floor, or outside the box in x or y, isn't held (inclusive)
    if (shape.boxMin.z > local.z) return false;
    if (shape.boxMin.x > local.x || local.x > shape.boxMax.x || shape.boxMin.y > local.y || local.y > shape.boxMax.y)
        return false;

    return bindShapeInside(shape, local);
}

bool bindShapeHolds(const SoundField::Bind& shape, Gear::Vec3 local, f32 height) {
    // 0x6DE010
    if (shape.boxMin.z > local.z) return false;
    if (local.z > shape.boxMax.z + height) return false;
    if (shape.boxMin.x > local.x || local.x > shape.boxMax.x || shape.boxMin.y > local.y || local.y > shape.boxMax.y)
        return false;

    return bindShapeInside(shape, local);
}

f32 bindShapeOpenProgression(f32 progression, f32 openLevel) {
    // 0x84C080
    f32 level = openLevel;
    if (level - kMinimumOpenLevel < 0.0f) level = kMinimumOpenLevel;

    // The progression steepened about 0.5 by the reciprocal of the level, then clamped to 0..1
    const f32 steepened = (1.0f / level) * (progression - 0.5f) + 0.5f;
    f32 result = steepened;
    if (steepened - 0.0f < 0.0f) result = 0.0f;
    if (1.0f - steepened < 0.0f) result = 1.0f;

    return result;
}

f32 bindShapeOpenLevel(f32 level) {
    // 0x779A90
    const f32 low = level - 0.0f < 0.0f ? 0.0f : level;

    return 1.0f - level < 0.0f ? 1.0f : low;
}

// Built with -ffp-contract=off (CMakeLists.txt): the points go through the exe's frame in its operation order.
LyN::Math::TrMatrix fieldFrame(const SoundField& field) {
    f32 values[kFrameFloatCount];
    for (int i = 0; i < kFrameFloatCount; i++) values[i] = field.matrix[i];

    // 0x4B5D20: the second row from the third and the first, the third from the first two
    const f32 secondY = values[0] * values[10] - values[8] * values[2];
    const f32 secondX = values[9] * values[2] - values[1] * values[10];
    values[5] = secondY;
    const f32 secondZ = values[1] * values[8] - values[9] * values[0];
    values[4] = secondX;
    values[6] = secondZ;
    values[9] = secondX * values[2] - values[0] * secondZ;
    values[8] = values[1] * secondZ - values[2] * secondY;
    values[10] = values[0] * secondY - values[1] * secondX;

    // Each of the three rows made one unit long
    for (int row = 0; row < kRotationFloatCount; row += kRowStride) {
        const f32 length = std::sqrt((values[row] * values[row] + values[row + 1] * values[row + 1]) +
                                     values[row + 2] * values[row + 2]);
        const f32 inverse = 1.0f / length;

        values[row] = values[row] * inverse;
        values[row + 1] = values[row + 1] * inverse;
        values[row + 2] = values[row + 2] * inverse;
    }

    LyN::Math::TrMatrix frame;
    for (int i = 0; i < kFrameFloatCount; i++) frame.r[i] = values[i];
    for (int i = 0; i < kFrameFloatCount; i++)
        frame.m[i] = values[i];  // 0x4B5EF0, 0x476350: unscaled, the rows are both
    frame.t = field.offset;
    frame.flags = 0;

    return frame;
}

Gear::Vec3 fieldToWorld(const SoundWorld::Field& worldField, Gear::Vec3 position) {
    return LyN::Math::mulPoint(worldField.matrix, position);
}

Gear::Vec3 worldToField(const SoundWorld::Field& worldField, Gear::Vec3 position) {
    return LyN::Math::mulPoint(worldField.inverse, position);
}

namespace {

// 0x7A6370: the field's cast through its mesh, with its cached triangle (+0x2DC distance, +0x2E0 element, +0x2E4
// triangle: what the record started with; a hit leaves its own there, a miss none)
std::optional<AreaRay> cast(const SoundWorld::Field& worldField, Gear::Vec3 origin) {
    if (!worldField.mesh) return std::nullopt;

    // 0x63D130: a record for the vector (0, 0, -depth) the field keeps at +0x274 (0x7A48D0: the file's ray depth,
    // negated), flags 0
    LyN::K3D::RayRecord ray = LyN::K3D::RayRecord::start(0, {0.0f, 0.0f, -worldField.field.rayDepth});
    ray.cachedDistance = worldField.rayCachedDistance;
    ray.cachedElement = worldField.rayCachedElement;
    ray.cachedTriangle = worldField.rayCachedTriangle;

    // 0x512940 with the field's matrix, the unit direction (0, 0, -1) the field keeps at +0x280
    const bool hit = worldField.mesh->cast(worldField.matrix, origin, {0.0f, 0.0f, -1.0f}, ray);
    if (!hit) {
        worldField.rayCachedDistance = 0;
        worldField.rayCachedElement = kNoRayCache;
        worldField.rayCachedTriangle = kNoRayCache;

        return std::nullopt;
    }

    worldField.rayCachedDistance = 0;  // the record's +0x44, which nothing sets
    worldField.rayCachedElement = ray.element;
    worldField.rayCachedTriangle = ray.triangle;

    // the triangle's tag (0x511E00): layer 0 in its low half, layer 1 in its high half
    const u32 tag = worldField.mesh->triangleTag(ray.element, ray.triangle);
    AreaRay found;
    found.area[0] = u16(tag & kAreaUidMask);
    found.area[1] = u16(tag >> kLayer1UidShift);
    found.world = ray.position;
    found.fieldPoint = worldToField(worldField, ray.position);

    return found;
}

}  // namespace

std::optional<AreaRay> castFromField(const SoundWorld::Field& worldField, Gear::Vec3 position) {
    return cast(worldField, fieldToWorld(worldField, position));
}

std::optional<AreaRay> castFromWorld(const SoundWorld::Field& worldField, Gear::Vec3 position) {
    return cast(worldField, position);
}

}  // namespace LyN::Sound
