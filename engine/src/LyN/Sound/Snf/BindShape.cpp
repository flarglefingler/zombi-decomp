#include "Sound/Snf/BindShape.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Sound/Snf/BindGeometry.h"
#include "Sound/Snf/BindPerimeter.h"

// BindShape (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   BindShape.cpp                      (no class of its own)
//   AreaRay.cpp                        (no class of its own)

namespace LyN::Sound {

// The exe's single-precision operation order, without fused multiply-adds (CMakeLists.txt).
namespace {

using namespace Bindgeo;

// 0x84DD90 (types 2 and 6)
bool insideDoorQuad(const SoundField::Bind& s, Gear::Vec3 local) {
    const V3 p = flat(local);
    const V3 p0 = flat(point(s, 0)), p1 = flat(point(s, 1)), p2 = flat(point(s, 2)), p3 = flat(point(s, 3));
    if (inQuad(p, p0, p1, p3, p2)) return true;
    const V3 nA = sideNormal(p0, p1);
    const V3 e0 = offset(p0, nA, at(s.depths, 0)), e1 = offset(p1, nA, at(s.depths, 1));
    if (inQuad(p, p0, e0, e1, p1)) return true;
    const V3 nB = sideNormal(p3, p2);
    const V3 e2 = offset(p2, nB, at(s.depths, 2)), e3 = offset(p3, nB, at(s.depths, 3));
    if (inQuad(p, e2, p2, p3, e3)) return true;
    if (inSector(p, p0, e0, at(s.depths, 0), at(s.angles, 0))) return true;
    if (inSector(p, p1, e1, at(s.depths, 1), -at(s.angles, 1))) return true;
    if (inSector(p, p2, e2, at(s.depths, 2), -at(s.angles, 2))) return true;

    return inSector(p, p3, e3, at(s.depths, 3), at(s.angles, 3));
}

// 0x856910 (type 7)
bool insideMidLine(const SoundField::Bind& s, Gear::Vec3 local) {
    const V3 p = flat(local);
    if (inQuad(p, v3(point(s, 0)), v3(point(s, 1)), v3(point(s, 2)), v3(point(s, 3)))) return true;
    const f32 d0[3] = {at(s.depths, 0), at(s.depths, 1), at(s.depths, 2)};
    if (halfEllipse(p, v3(point(s, 0)), v3(point(s, 1)), d0, nullptr) > 0.0f) return true;
    const f32 d1[3] = {at(s.depths, 3), at(s.depths, 4), at(s.depths, 5)};

    return halfEllipse(p, v3(point(s, 2)), v3(point(s, 3)), d1, nullptr) > 0.0f;
}

// 0x852FB0 (type 5)
bool insideLine(const SoundField::Bind& s, Gear::Vec3 local) {
    const V3 p = v3(local), a = v3(point(s, 0)), b = v3(point(s, 1));
    V3 dir{b.x - a.x, b.y - a.y, b.z - a.z};
    const f32 len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);  // 0x498C00

    if (len != 0.0f) {
        const f32 inv = 1.0f / len;
        dir = {inv * dir.x, inv * dir.y, inv * dir.z};
    } else {
        dir = {};
    }

    const V3 rel{p.x - a.x, p.y - a.y, p.z - a.z};

    // 0x498B10: rel × dir
    const V3 c{rel.y * dir.z - dir.y * rel.z, dir.x * rel.z - rel.x * dir.z, dir.y * rel.x - rel.y * dir.x};
    const f32 d0 = at(s.depths, 0);
    if (!(lengthSq(c) < d0 * d0)) return false;
    const f32 t = alongFraction(p, a, b);

    return 0.0f < t && t < 1.0f;
}

// 0x84CA00 (type 0)
bool insideSegments(const SoundField::Bind& s, Gear::Vec3 local) {
    const V3 p = flat(local);
    V3 a, b;
    if (!zeroSegment(s, p, a, b)) return false;
    const f32 t = alongFraction(p, a, b);

    return !(t < 0.0f || 1.0f < t);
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
    f32 l = openLevel;
    if (l - 1e-06f < 0.0f) l = 1e-06f;
    const f32 f = (1.0f / l) * (progression - 0.5f) + 0.5f;
    f32 r = f;
    if (f - 0.0f < 0.0f) r = 0.0f;
    if (1.0f - f < 0.0f) r = 1.0f;

    return r;
}

f32 bindShapeOpenLevel(f32 level) {
    // 0x779A90
    const f32 low = level - 0.0f < 0.0f ? 0.0f : level;
    return 1.0f - level < 0.0f ? 1.0f : low;
}

// Built with -ffp-contract=off (CMakeLists.txt): the points go through the exe's frame in its operation order.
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
