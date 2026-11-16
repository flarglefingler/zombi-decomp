// The capsule's ray casts (vt+0xC 0x8EE890, vt+0x10 0x8EE550; docs/formats/motion_library.md
// 9.3), the axis along local Y from (0, −h, 0) to (0, h, 0). The cast brings the ray near first
// (0x8EF1D0), then tests the end sphere it meets first (0x8EEE50: the top one when the ray runs
// down), the cylinder (the segment against the infinite cylinder, its ends cut at the axis'
// ends; the hit kept within h plus an epsilon of the middle), and the other end sphere when
// neither gave a hit; a ray starting inside doesn't hit. The any-hit test is the distance
// between the ray's segment and the axis against the radius (the closest points of two
// segments). The flags' 0x2 (the exits) isn't transcribed: the engine's queries leave them 0.
#include <cmath>

#include "MotionLibrary/Queries/Rays.h"
#include "MotionLibrary/Shapes/shape_capsule.h"

namespace LyN::MotionLibrary {

namespace {

// 0x8EEE50: the end sphere at y = h (`top`) or −h, its entering hit when it lies beyond the
// cylinder (the flags-0 path: no exit)
void capHit(const ShapeCapsule& c, const RayDescriptor& r, ShapeHits& hits, bool top, f32 offset) {
    const f32 h = c.halfLength;
    const f32 cy = top ? h : -h;
    const Vec3 o = r.origin, d = r.dir;
    const f32 oy = o.y - cy;
    const f32 b = (d.x * o.x + d.y * oy) + d.z * o.z;
    const f32 cc = ((oy * oy + o.x * o.x) + o.z * o.z) - c.radius * c.radius;

    if (cc > 0.0f && b > 0.0f) return;
    const f32 disc = b * b - cc;
    if (0.0f > disc) return;
    const f32 s = std::sqrt(disc);
    const f32 t = -b - s;
    if (t > r.length) return;
    if (!(t >= 0.0f)) return;  // (the exit, s − b, with the flags' 0x2: 0x8EF094)
    const Vec3 p{o.x + d.x * t, o.y + d.y * t, o.z + d.z * t};
    const bool beyond = top ? p.y >= h : -h >= p.y;
    if (!beyond) return;
    ShapeHit hit;
    hit.distance = t + offset;
    const f32 inv = 1.0f / c.radius;
    hit.normal = {p.x * inv, (p.y - cy) * inv, p.z * inv};
    hit.point = p;
    hit.material = c.hitMaterial();
    hit.subIndex = ~0u;
    hits.push_back(hit);
    // (a grazing hit, disc 0, exactly at the cylinder's end returns; otherwise the flags-0 path
    // ends here too: 0x8EF026..0x8EF10F)
}

}  // namespace

bool ShapeCapsule::castRay(const QueryRecord& q, ShapeHits& hits) const {
    // 0x8EE890, in its order
    hits.clear();
    const bool inside = (q.flags >> 1) & 1;
    RayDescriptor r;
    const f32 offset = bringRayNear(q.ray, (radius + halfLength) * 2.0f, r);
    const Vec3 o = r.origin, d = r.dir;
    const f32 h = halfLength;

    if (!inside) {
        // starting inside: no hit
        f32 ay = std::fabs(o.y) - h;
        if (-ay >= 0.0f) ay = 0.0f;
        if (radius * radius >= (ay * ay + o.x * o.x) + o.z * o.z) return false;
    }

    const u32 need = inside ? 2u : 1u;
    const bool topFirst = 0.0f > d.y;
    capHit(*this, r, hits, topFirst, offset);
    if (hits.size() == need) return true;

    // the cylinder: p = (0, h, 0) to q = (0, −h, 0), the segment from o along d·L
    const f32 L = r.length;
    const f32 my = o.y - h;
    const f32 k = h * -2.0f;
    const f32 sx = d.x * L, sz = d.z * L, sy = d.y * L;
    const f32 md = (my * k + o.x * 0.0f) + o.z * 0.0f;
    const f32 nd = (sy * k + sx * 0.0f) + sz * 0.0f;
    const f32 dd = k * k;
    bool cylinder = true;

    if (0.0f > md && 0.0f > nd + md) cylinder = false;
    if (cylinder && md > dd && nd + md > dd) cylinder = false;
    if (cylinder) {
        const f32 nn = (sy * sy + sx * sx) + sz * sz;
        const f32 a = nn * dd - nd * nd;
        const f32 mm = (my * my + o.x * o.x) + o.z * o.z;
        const f32 cc = (mm - radius * radius) * dd - md * md;
        const f32 eps = ((radius + halfLength) * 2.0f) * 1e-05f;  // vt+0x40 (0x8798E0) × 1e−5

        if (!(std::fabs(a) >= eps)) {
            // parallel to the axis: outside the cylinder, no hit (and no second cap: 0x8EEDEB)
            if (cc > 0.0f) return false;
        } else {
            const f32 mn = (sy * my + sx * o.x) + sz * o.z;
            const f32 b = mn * dd - nd * md;
            const f32 disc = b * b - cc * a;

            if (0.0f > disc) return false;  // (0x8EEB82: no second cap either)
            const f32 s = std::sqrt(disc);
            const f32 ia = 1.0f / a;
            const f32 t = (-b - s) * ia;

            if (t >= 0.0f && 1.0f >= t) {
                const f32 lt = L * t;
                const Vec3 p{o.x + d.x * lt, o.y + d.y * lt, o.z + d.z * lt};
                if (h + eps > std::fabs(p.y)) {
                    ShapeHit hit;
                    hit.distance = lt + offset;
                    const f32 inv = 1.0f / radius;
                    hit.normal = {inv * p.x, inv * 0.0f, inv * p.z};
                    hit.point = p;
                    hit.material = hitMaterial();
                    hit.subIndex = ~0u;
                    hits.push_back(hit);
                }
            }
            // (the exit root with the flags' 0x2: 0x8EECD8)
        }
    }

    if (hits.size() == need) return true;
    capHit(*this, r, hits, !topFirst, offset);
    return !hits.empty();
}

bool ShapeCapsule::anyRayHit(const QueryRecord& q) const {
    // 0x8EE550, in its order: the closest points of the axis (u, from (0, −h, 0) along (0, 2h, 0))
    // and the ray's segment (v), as Sunday's segment–segment distance with w = the axis' start −
    // the ray's origin
    RayDescriptor r;
    bringRayNear(q.ray, (radius + halfLength) * 2.0f, r);
    const Vec3 o = r.origin, d = r.dir;
    const f32 h = halfLength;
    if (!(q.flags & 2)) {
        f32 ay = std::fabs(o.y) - h;
        if (-ay >= 0.0f) ay = 0.0f;
        if (radius * radius >= (o.x * o.x + ay * ay) + o.z * o.z) return false;
    }

    const f32 L = r.length;
    const f32 vx = d.x * L, vy = d.y * L, vz = d.z * L;
    const f32 k = h * 2.0f;
    const f32 wx = -o.x, wy = -h - o.y, wz = -o.z;
    const f32 e = k * k;                                    // u·u
    const f32 b = (vy * k + vx * 0.0f) + vz * 0.0f;         // u·v
    const f32 a = (vy * vy + vx * vx) + vz * vz;            // v·v
    const f32 f = (wy * k + wx * 0.0f) + wz * 0.0f;         // u·w
    const f32 c = (wy * vy + wx * vx) + wz * vz;            // v·w
    const f32 D = a * e - b * b;
    f32 sN, sD, tN, tD;

    if (D == 0.0f) {
        sN = 0.0f, sD = a, tN = c, tD = a;
    } else {
        sN = c * b - f * a;
        tN = c * e - f * b;
        sD = D, tD = D;
        if (0.0f > sN) {
            sN = 0.0f, tN = c, tD = a;
        } else if (sN > D) {
            sN = D, tN = c + b, tD = a;
        }
    }

    f32 sc, tc;
    if (0.0f > tN) {
        tc = 0.0f;
        const f32 nf = -f;
        if (0.0f > nf)
            sc = 0.0f;
        else if (nf > e)
            sc = 1.0f;
        else
            sc = -(f / e);
    } else if (tN > tD) {
        tc = 1.0f;
        const f32 g = b - f;
        if (0.0f > g)
            sc = 0.0f;
        else if (g > e)
            sc = 1.0f;
        else
            sc = g / e;
    } else {
        tc = tN / tD;
        sc = sN / sD;
    }

    const f32 dy = (wy + k * sc) - vy * tc;
    const f32 dz = (wz + sc * 0.0f) - vz * tc;
    const f32 dx = (wx + sc * 0.0f) - vx * tc;

    return radius * radius >= (dy * dy + dx * dx) + dz * dz;
}

}  // namespace LyN::MotionLibrary
