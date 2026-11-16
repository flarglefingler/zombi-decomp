#include "Sound/Snf/BindShape.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Sound/Snf/BindGeometry.h"
#include "Sound/Snf/BindPerimeter.h"

// The exe's single-precision operation order, without fused multiply-adds (CMakeLists.txt).
namespace LyN::Sound {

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

}  // namespace LyN::Sound
