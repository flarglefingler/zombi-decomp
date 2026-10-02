#include "snd/snf/bind_shape.h"

#include <algorithm>
#include <cmath>
#include <vector>

// The exe's single-precision operation order, without fused multiply-adds (CMakeLists.txt).
namespace snd {

namespace {

struct V3 {
    f32 x = 0, y = 0, z = 0;
};

V3 v3(core::Vec3 v) { return {v.x, v.y, v.z}; }
V3 flat(core::Vec3 v) { return {v.x, v.y, 0.0f}; }

// The shape's arrays as the exe reads them (+0x14 the points, +0x38 the depths, +0x40 the angles).
// [I] An index past the data's array reads 0 (the exe would read past it; the shipped shapes have
// every entry their type reads).
f32 at(const std::vector<f32>& a, size_t i) { return i < a.size() ? a[i] : 0.0f; }
core::Vec3 point(const SoundField::Bind& s, size_t i) { return i < s.vects.size() ? s.vects[i] : core::Vec3{}; }

// 0xBBFBB0: (b − a) × (d − c) in the plane
f32 cross2(const V3& a, const V3& b, const V3& c, const V3& d) {
    return (b.x - a.x) * (d.y - c.y) - (b.y - a.y) * (d.x - c.x);
}

// 0xBBF7F0: p inside the quad a b c d (either winding, 1e-7 of slack)
bool inQuad(const V3& p, const V3& a, const V3& b, const V3& c, const V3& d) {
    const f32 f0 = cross2(p, a, p, b), f1 = cross2(p, b, p, c), f2 = cross2(p, c, p, d), f3 = cross2(p, d, p, a);
    return (-1e-07f <= f0 && -1e-07f <= f1 && -1e-07f <= f2 && -1e-07f <= f3) ||
           (f0 <= 1e-07f && f1 <= 1e-07f && f2 <= 1e-07f && f3 <= 1e-07f);
}

// 0x478EA0: the squared length
f32 lengthSq(const V3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

// 0x498B10 with 0xDB9350 = (0, 0, 1) (set by 0xC5A6D0): z × v
V3 upCross(const V3& v) {
    constexpr V3 z{0.0f, 0.0f, 1.0f};
    return {z.y * v.z - v.y * z.z, v.x * z.z - z.x * v.z, v.y * z.x - z.y * v.x};
}

// 0x47EBF0: p + n · d
V3 offset(const V3& p, const V3& n, f32 d) { return {p.x + n.x * d, p.y + n.y * d, p.z + n.z * d}; }

// The side normal 0x84DD90 builds for an edge: z × (to − from) / |to − from| (a null edge's length
// taken as 1e-5; 0x4E9920 multiplies by the reciprocal)
V3 sideNormal(const V3& from, const V3& to) {
    V3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    f32 len = std::sqrt(lengthSq(d));
    if (len == 0.0f) len = 1e-05f;
    const f32 inv = len != 0.0f ? 1.0f / len : 0.0f;
    d = {d.x * inv, d.y * inv, d.z * inv};
    return upCross(d);
}

// 0xBBF910: p within `radius` of c, in the sector from c's edge (e − c) to that edge turned by
// `angle` (the other way for a negative one; an angle beyond ±π inverts the test)
bool inSector(const V3& p, const V3& c, const V3& e, f32 radius, f32 angle) {
    if (!(1e-07f < radius)) return false;
    const f32 dx = p.x - c.x, dy = p.y - c.y;
    const f32 dist = std::sqrt(dy * dy + dx * dx);  // 0x4A6B20
    if (dist > radius) return false;
    int inside = 1;
    f32 sign = 1.0f;
    if (angle > 3.1415927f || -3.1415927f > angle) {
        inside = 0;
        sign = -1.0f;
    }
    // [I] sinf / cosf are the system's (the exe's __libm_sse2_sinf / cosf, 0xAA2080 / 0xAA20CC,
    // may differ in the last bit)
    const f32 sn = std::sin(angle), cs = std::cos(angle);
    f32 ex = e.x - c.x, ey = e.y - c.y;
    f32 rx = ex * cs - ey * sn, ry = ex * sn + ey * cs;
    if (0.0f > angle) {
        std::swap(ex, rx);
        std::swap(ey, ry);
    }
    const f32 n0x = -ey * sign, n0y = ex * sign;  // the first edge's inward normal
    const f32 n1x = ry * sign, n1y = -rx * sign;   // the second's
    const f32 s0 = n0x * dx + n0y * dy;
    const f32 s1 = n1x * dx + n1y * dy;
    if (s0 < -1e-07f || s1 < -1e-07f) return 1 - inside != 0;
    return inside != 0;
}

// 0x84DD90 (types 2 and 6)
bool insideDoorQuad(const SoundField::Bind& s, core::Vec3 local) {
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

// 0x856A20: the half-ellipse's radius (half-axes a across, b along) in the direction of slope t
f32 ellipseRadius(f32 a, f32 b, f32 t) {
    // [I] atanf / cosf are the system's (0xAA20A2 / 0xAA20CC)
    const f32 theta = std::atan(t);
    const f32 x1 = 1.0f / (a * a);
    const f32 x0 = (t * t) / (b * b);
    const f32 r = std::sqrt(1.0f / (x1 + x0));
    return r / std::cos(theta);
}

// 0x856EF0 (without its out point): how far inside the half-ellipse on the face a→b's normal side
// (z × (b − a)) p is, 1 at the face's middle down to 0 at its edge; 0 outside. Depths: [0] along
// towards a, [1] across, [2] along towards b.
f32 halfEllipse(const V3& p, const V3& a, const V3& b, const f32* dep) {
    V3 dir{b.x - a.x, b.y - a.y, 0.0f};
    const V3 mid{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, 0.0f};
    const f32 inv = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);  // 0x4B5CB0
    dir = {inv * dir.x, inv * dir.y, inv * dir.z};
    const V3 n = upCross(dir);  // 0x4CF210 on 0xDB9350
    const V3 rel{p.x - mid.x, p.y - mid.y, 0.0f - 0.0f};
    const f32 across = n.x * rel.x + n.y * rel.y + n.z * rel.z;
    if (!(0.0f <= across && across <= dep[1])) return 0.0f;
    const f32 along = dir.x * rel.x + dir.y * rel.y + dir.z * rel.z;
    if (!(std::fabs(across) <= 1e-07f)) {
        if (along < 0.0f && -along <= dep[0]) {
            const f32 r = ellipseRadius(dep[1], dep[0], along / across);
            return 1.0f - std::sqrt(rel.x * rel.x + rel.y * rel.y) / r;
        }
        if (0.0f < along && along <= dep[2]) {
            const f32 r = ellipseRadius(dep[1], dep[2], along / across);
            return 1.0f - std::sqrt(rel.x * rel.x + rel.y * rel.y) / r;
        }
        return 0.0f;
    }
    if (along < 0.0f && -along <= dep[0]) return along / dep[0] + 1.0f;
    if (0.0f < along && along <= dep[2]) return 1.0f - along / dep[2];
    return 0.0f;
}

// 0x856910 (type 7)
bool insideMidLine(const SoundField::Bind& s, core::Vec3 local) {
    const V3 p = flat(local);
    if (inQuad(p, v3(point(s, 0)), v3(point(s, 1)), v3(point(s, 2)), v3(point(s, 3)))) return true;
    const f32 d0[3] = {at(s.depths, 0), at(s.depths, 1), at(s.depths, 2)};
    if (halfEllipse(p, v3(point(s, 0)), v3(point(s, 1)), d0) > 0.0f) return true;
    const f32 d1[3] = {at(s.depths, 3), at(s.depths, 4), at(s.depths, 5)};
    return halfEllipse(p, v3(point(s, 2)), v3(point(s, 3)), d1) > 0.0f;
}

// 0x779910: p's position along a→b, as a fraction of its length
f32 alongFraction(const V3& p, const V3& a, const V3& b) {
    const V3 d{b.x - a.x, b.y - a.y, b.z - a.z};
    const f32 inv = 1.0f / std::sqrt(lengthSq(d));
    return ((p.x - a.x) * d.x * inv + (p.y - a.y) * d.y * inv + (p.z - a.z) * d.z * inv) * inv;
}

// 0x852FB0 (type 5)
bool insideLine(const SoundField::Bind& s, core::Vec3 local) {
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

// 0x84C170: the segment a type-0 shape tests a point against
bool zeroSegment(const SoundField::Bind& s, const V3& p, V3& a, V3& b) {
    const size_t pairs = s.vects.size() / 2;  // +0x10, mu_VectCount
    if (pairs < 2) {
        // [I] Without a pair the exe leaves the caller's points as they were: no segment
        if (pairs == 0) return false;
        a = v3(point(s, 0));
        b = v3(point(s, 1));
        return true;
    }
    auto mid = [&](size_t i) {
        const core::Vec3 u = point(s, 2 * i), w = point(s, 2 * i + 1);
        return V3{(u.x + w.x) * 0.5f, (u.y + w.y) * 0.5f, (u.z + w.z) * 0.5f};
    };
    struct Key {
        f32 distance;
        size_t index;
    };
    std::vector<Key> keys;
    for (size_t i = 0; i < pairs; i++) {
        const V3 m = mid(i);
        keys.push_back({(p.y - m.y) * (p.y - m.y) + (p.x - m.x) * (p.x - m.x) + (p.z - m.z) * (p.z - m.z), i});  // 0x499390
    }
    // qsort with 0x84CAA0 (within 1e-7: equal). [I] MSVC's qsort isn't stable: equal keys keep
    // their order here
    std::stable_sort(keys.begin(), keys.end(), [](const Key& l, const Key& r) {
        return !(1e-07f > std::fabs(l.distance - r.distance)) && !(0.0f <= l.distance - r.distance);
    });
    const size_t n = keys[0].index;
    const core::Vec3 n0 = point(s, 2 * n), n1 = point(s, 2 * n + 1);
    const V3 d0{n1.x - n0.x, n1.y - n0.y, n1.z - n0.z};
    const V3 m0 = mid(n);
    for (size_t c = 1; c < pairs; c++) {
        const size_t j = keys[c].index;
        const core::Vec3 j0 = point(s, 2 * j), j1 = point(s, 2 * j + 1);
        const V3 dj{j1.x - j0.x, j1.y - j0.y, j1.z - j0.z};
        if (!(0.0f <= d0.x * dj.x + d0.y * dj.y + d0.z * dj.z)) continue;
        const f32 f = alongFraction(p, m0, mid(j));
        if (!(0.0f <= f)) continue;
        // 0x4BC970: the nearest pair's points times 1 − f, plus the other's times f
        const f32 g = 1.0f - f;
        a = {n0.x * g + j0.x * f, n0.y * g + j0.y * f, n0.z * g + j0.z * f};
        b = {n1.x * g + j1.x * f, n1.y * g + j1.y * f, n1.z * g + j1.z * f};
        return true;
    }
    a = v3(n0);
    b = v3(n1);
    return true;
}

// 0x84CA00 (type 0)
bool insideSegments(const SoundField::Bind& s, core::Vec3 local) {
    const V3 p = flat(local);
    V3 a, b;
    if (!zeroSegment(s, p, a, b)) return false;
    const f32 t = alongFraction(p, a, b);
    return !(t < 0.0f || 1.0f < t);
}

}  // namespace

bool bindShapeInside(const SoundField::Bind& shape, core::Vec3 local) {
    switch (shape.type) {
        case 0: return insideSegments(shape, local);
        case 2:
        case 6: return insideDoorQuad(shape, local);
        case 5: return insideLine(shape, local);
        case 7: return insideMidLine(shape, local);
        default: return false;
    }
}

bool bindShapeHolds(const SoundField::Bind& shape, core::Vec3 local) {
    // 0x6DDF80: below the floor, or outside the box in x or y, isn't held (inclusive)
    if (shape.boxMin.z > local.z) return false;
    if (shape.boxMin.x > local.x || local.x > shape.boxMax.x || shape.boxMin.y > local.y || local.y > shape.boxMax.y)
        return false;
    return bindShapeInside(shape, local);
}

bool bindShapeHolds(const SoundField::Bind& shape, core::Vec3 local, f32 height) {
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

}  // namespace snd
