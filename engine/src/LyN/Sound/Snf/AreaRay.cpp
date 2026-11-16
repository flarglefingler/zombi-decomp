// Built with -ffp-contract=off (CMakeLists.txt): the points go through the exe's frame in its operation order.
#include "Sound/Snf/AreaRay.h"

#include <cmath>

namespace LyN::Sound {

LyN::Math::TrMatrix fieldFrame(const SoundField& field) {
    f32 p[16];
    for (int i = 0; i < 16; i++) p[i] = field.matrix[i];

    // 0x4B5D20
    const f32 y1 = p[0] * p[10] - p[8] * p[2];
    const f32 x1 = p[9] * p[2] - p[1] * p[10];
    p[5] = y1;
    const f32 z1 = p[1] * p[8] - p[9] * p[0];
    p[4] = x1;
    p[6] = z1;
    p[9] = x1 * p[2] - p[0] * z1;
    p[8] = p[1] * z1 - p[2] * y1;
    p[10] = p[0] * y1 - p[1] * x1;
    for (int row = 0; row < 12; row += 4) {
        const f32 length = std::sqrt((p[row] * p[row] + p[row + 1] * p[row + 1]) + p[row + 2] * p[row + 2]);
        const f32 inverse = 1.0f / length;
        p[row] = p[row] * inverse;
        p[row + 1] = p[row + 1] * inverse;
        p[row + 2] = p[row + 2] * inverse;
    }

    LyN::Math::TrMatrix frame;
    for (int i = 0; i < 16; i++) frame.r[i] = p[i];
    for (int i = 0; i < 16; i++) frame.m[i] = p[i];  // 0x4B5EF0, 0x476350: unscaled, the rows are both
    frame.t = field.offset;
    frame.flags = 0;

    return frame;
}

Gear::Vec3 fieldToWorld(const SoundWorld::Field& f, Gear::Vec3 point) { return LyN::Math::mulPoint(f.matrix, point); }

Gear::Vec3 worldToField(const SoundWorld::Field& f, Gear::Vec3 point) { return LyN::Math::mulPoint(f.inverse, point); }

namespace {

// 0x7A6370: the field's cast through its mesh, with its cached triangle (+0x2DC distance, +0x2E0 element, +0x2E4
// triangle: what the record started with; a hit leaves its own there, a miss none)
std::optional<AreaRay> cast(const SoundWorld::Field& f, Gear::Vec3 origin) {
    if (!f.mesh) return std::nullopt;

    // 0x63D130: a record for the vector (0, 0, -depth) the field keeps at +0x274 (0x7A48D0: the file's ray depth,
    // negated), flags 0
    LyN::K3D::RayRecord ray = LyN::K3D::RayRecord::start(0, {0.0f, 0.0f, -f.field.rayDepth});
    ray.cachedDistance = f.rayCachedDistance;
    ray.cachedElement = f.rayCachedElement;
    ray.cachedTriangle = f.rayCachedTriangle;

    // 0x512940 with the field's matrix, the unit direction (0, 0, -1) the field keeps at +0x280
    const bool hit = f.mesh->cast(f.matrix, origin, {0.0f, 0.0f, -1.0f}, ray);
    if (!hit) {
        f.rayCachedDistance = 0;
        f.rayCachedElement = 0xFFFFFFFF;
        f.rayCachedTriangle = 0xFFFFFFFF;
        return std::nullopt;
    }

    f.rayCachedDistance = 0;  // the record's +0x44, which nothing sets
    f.rayCachedElement = ray.element;
    f.rayCachedTriangle = ray.triangle;

    // the triangle's tag (0x511E00): layer 0 in its low half, layer 1 in its high half
    const u32 tag = f.mesh->triangleTag(ray.element, ray.triangle);
    AreaRay out;
    out.area[0] = u16(tag & 0xFFFF);
    out.area[1] = u16(tag >> 16);
    out.world = ray.position;
    out.fieldPoint = worldToField(f, ray.position);

    return out;
}

}  // namespace

std::optional<AreaRay> castFromField(const SoundWorld::Field& f, Gear::Vec3 point) {
    return cast(f, fieldToWorld(f, point));
}

std::optional<AreaRay> castFromWorld(const SoundWorld::Field& f, Gear::Vec3 point) { return cast(f, point); }

}  // namespace LyN::Sound
