#include "Sound/Snf/BindGeometry.h"

#include <algorithm>
#include <cmath>
#include <vector>

// The exe's single-precision operation order, without fused multiply-adds (CMakeLists.txt).
namespace LyN::Sound::Bindgeo {

f32 at(const std::vector<f32>& a, size_t i) { return i < a.size() ? a[i] : 0.0f; }
Gear::Vec3 point(const SoundField::Bind& s, size_t i) { return i < s.vects.size() ? s.vects[i] : Gear::Vec3{}; }

// 0xBBFBB0: (b − a) × (d − c) in the plane
static f32 cross2(const V3& a, const V3& b, const V3& c, const V3& d) {
    return (b.x - a.x) * (d.y - c.y) - (b.y - a.y) * (d.x - c.x);
}

bool inQuad(const V3& p, const V3& a, const V3& b, const V3& c, const V3& d) {
    const f32 f0 = cross2(p, a, p, b), f1 = cross2(p, b, p, c), f2 = cross2(p, c, p, d), f3 = cross2(p, d, p, a);
    return (-1e-07f <= f0 && -1e-07f <= f1 && -1e-07f <= f2 && -1e-07f <= f3) ||
           (f0 <= 1e-07f && f1 <= 1e-07f && f2 <= 1e-07f && f3 <= 1e-07f);
}

f32 lengthSq(const V3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

V3 upCross(const V3& v) {
    constexpr V3 z{0.0f, 0.0f, 1.0f};
    return {z.y * v.z - v.y * z.z, v.x * z.z - z.x * v.z, v.y * z.x - z.y * v.x};
}

V3 normalized(const V3& v) {
    const f32 len = std::sqrt(lengthSq(v));
    if (len == 0.0f) return {};
    const f32 inv = 1.0f / len;
    return {inv * v.x, inv * v.y, inv * v.z};
}

V3 normalizedUnchecked(const V3& v) {
    const f32 inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {inv * v.x, inv * v.y, inv * v.z};
}

V3 cross(const V3& a, const V3& b) { return {a.y * b.z - b.y * a.z, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y}; }

f32 dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

f32 length2D(f32 x, f32 y) { return std::sqrt(y * y + x * x); }

f32 signedAngle(const V3& a, const V3& b) {
    const f32 product = lengthSq(a) * lengthSq(b);
    f32 cosine = 0.0f;
    if (-product < 0.0f) cosine = dot(a, b) / std::sqrt(product);
    cosine = std::clamp(cosine, -1.0f, 1.0f);
    f32 angle = std::acos(cosine);
    const V3 turn = cross(a, b);
    if (dot(turn, V3{0, 0, 1}) < 0.0f) angle = -angle;

    return angle;
}

V3 offset(const V3& p, const V3& n, f32 d) { return {p.x + n.x * d, p.y + n.y * d, p.z + n.z * d}; }

// (a null edge's length taken as 1e-5; 0x4E9920 multiplies by the reciprocal)
V3 sideNormal(const V3& from, const V3& to) {
    V3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    f32 len = std::sqrt(lengthSq(d));
    if (len == 0.0f) len = 1e-05f;
    const f32 inv = len != 0.0f ? 1.0f / len : 0.0f;
    d = {d.x * inv, d.y * inv, d.z * inv};

    return upCross(d);
}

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

f32 distance(const V3& a, const V3& b) {
    const V3 d{a.x - b.x, a.y - b.y, a.z - b.z};
    return std::sqrt(lengthSq(d));
}

f32 alongFraction(const V3& p, const V3& a, const V3& b) {
    const V3 d{b.x - a.x, b.y - a.y, b.z - a.z};
    const f32 inv = 1.0f / std::sqrt(lengthSq(d));
    return ((p.x - a.x) * d.x * inv + (p.y - a.y) * d.y * inv + (p.z - a.z) * d.z * inv) * inv;
}

// 0x856A20: the half-ellipse's radius (half-axes a across, b along) in the direction of slope t
static f32 ellipseRadius(f32 a, f32 b, f32 t) {
    // [I] atanf / cosf are the system's (0xAA20A2 / 0xAA20CC)
    const f32 theta = std::atan(t);
    const f32 x1 = 1.0f / (a * a);
    const f32 x0 = (t * t) / (b * b);
    const f32 r = std::sqrt(1.0f / (x1 + x0));

    return r / std::cos(theta);
}

f32 halfEllipse(const V3& p, const V3& a, const V3& b, const f32* dep, V3* out) {
    V3 dir{b.x - a.x, b.y - a.y, 0.0f};
    const V3 mid{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, 0.0f};
    const f32 inv = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);  // 0x4B5CB0

    dir = {inv * dir.x, inv * dir.y, inv * dir.z};
    const V3 n = upCross(dir);  // 0x4CF210 on 0xDB9350
    const V3 rel{p.x - mid.x, p.y - mid.y, 0.0f - 0.0f};
    const f32 across = n.x * rel.x + n.y * rel.y + n.z * rel.z;

    if (!(0.0f <= across && across <= dep[1])) return 0.0f;
    const f32 along = dir.x * rel.x + dir.y * rel.y + dir.z * rel.z;
    const f32 half = distance(b, a) * 0.5f;
    const V3 onLine{mid.x + dir.x * along, mid.y + dir.y * along, 0.0f + dir.z * along};

    if (!(std::fabs(across) <= 1e-07f)) {
        if (along < 0.0f && -along <= dep[0]) {
            const f32 r = ellipseRadius(dep[1], dep[0], along / across);
            if (out) *out = -along < half ? onLine : a;
            return 1.0f - std::sqrt(rel.x * rel.x + rel.y * rel.y) / r;
        }

        if (0.0f < along && along <= dep[2]) {
            const f32 r = ellipseRadius(dep[1], dep[2], along / across);
            if (out) *out = along < half ? onLine : b;
            return 1.0f - std::sqrt(rel.x * rel.x + rel.y * rel.y) / r;
        }

        return 0.0f;
    }

    if (along < 0.0f && -along <= dep[0]) {
        if (out) *out = {mid.x, mid.y, 0.0f};
        return along / dep[0] + 1.0f;
    }

    if (0.0f < along && along <= dep[2]) {
        if (out) *out = {mid.x, mid.y, 0.0f};
        return 1.0f - along / dep[2];
    }

    return 0.0f;
}

void quadCoordinates(const V3& a, const V3& b, const V3& c, const V3& d, const V3& p, f32& s, f32& t) {
    const f32 f0 = p.x - a.x, f1 = p.y - a.y;
    const f32 e1x = b.x - a.x, e1y = b.y - a.y, e1z = b.z - a.z;
    const f32 e3x = d.x - a.x, e3y = d.y - a.y;
    const f32 wx = c.x - d.x, wy = c.y - d.y, wz = c.z - d.z;
    const f32 qa = (wx - e1x) * e1y - (wy - e1y) * e1x;
    const f32 qb = ((e1y * e3x - e1x * e3y) + (wy - e1y) * f0) - (wx - e1x) * f1;
    const f32 qc = f0 * e3y - f1 * e3x;

    if (!(std::fabs(qa) <= 0.0001f)) {
        const f32 disc = qb * qb - qa * 4.0f * qc;
        const f32 sq = std::sqrt(disc);
        const f32 r1 = (-qb + sq) / (qa * 2.0f);
        const f32 r2 = (-qb - sq) / (qa * 2.0f);

        s = r2;
        if (0.0f <= r1 && r1 <= 1.0f) s = r1;
    } else {
        s = -qc / qb;
    }

    const f32 denom = (wx - e1x) * s + e3x;
    if (!(std::fabs(denom) <= 0.0001f)) {
        t = (f0 - s * e1x) / denom;
        return;
    }

    // the degenerate column: the ratio of the lengths along the quad's other direction
    const V3 q1{a.x + e1x * s, a.y + e1y * s, a.z + e1z * s};
    const V3 q2{d.x + wx * s, d.y + wy * s, d.z + wz * s};
    const f32 dx = p.x - q1.x, dy = p.y - q1.y;
    const f32 vx = q2.x - q1.x, vy = q2.y - q1.y;

    t = std::sqrt(dy * dy + dx * dx) / std::sqrt(vy * vy + vx * vx);  // 0x4A6B20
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
        const Gear::Vec3 u = point(s, 2 * i), w = point(s, 2 * i + 1);
        return V3{(u.x + w.x) * 0.5f, (u.y + w.y) * 0.5f, (u.z + w.z) * 0.5f};
    };

    struct Key {
        f32 distance;
        size_t index;
    };

    std::vector<Key> keys;
    for (size_t i = 0; i < pairs; i++) {
        const V3 m = mid(i);

        // 0x499390
        keys.push_back({(p.y - m.y) * (p.y - m.y) + (p.x - m.x) * (p.x - m.x) + (p.z - m.z) * (p.z - m.z), i});
    }

    // qsort with 0x84CAA0 (within 1e-7: equal). [I] MSVC's qsort isn't stable: equal keys keep
    // their order here
    std::stable_sort(keys.begin(), keys.end(), [](const Key& l, const Key& r) {
        return !(1e-07f > std::fabs(l.distance - r.distance)) && !(0.0f <= l.distance - r.distance);
    });

    const size_t n = keys[0].index;
    const Gear::Vec3 n0 = point(s, 2 * n), n1 = point(s, 2 * n + 1);
    const V3 d0{n1.x - n0.x, n1.y - n0.y, n1.z - n0.z};
    const V3 m0 = mid(n);

    for (size_t c = 1; c < pairs; c++) {
        const size_t j = keys[c].index;
        const Gear::Vec3 j0 = point(s, 2 * j), j1 = point(s, 2 * j + 1);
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

}  // namespace LyN::Sound::Bindgeo
