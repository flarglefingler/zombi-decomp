#include "MotionLibrary/Queries/Rays.h"

#include <cmath>
#include <algorithm>

#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/ContactMeshQueries.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"

// Rays (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ray_box.cpp                       (no class of its own)
//   ray_capsule.cpp                   (no class of its own)
//   ray_hull.cpp                      (no class of its own)
//   ray_mesh.cpp                      (no class of its own)
//   ray_near.cpp                      (no class of its own)
//   ray_sphere.cpp                    (no class of its own)

namespace LyN::MotionLibrary {

// The box's ray casts (vt+0xC 0x8EDAF0, vt+0x10 0x8ED550; docs/formats/motion_library.md 9.3):
// slabs, the direction nudged by a tiny epsilon off zero, an axis the ray runs (nearly) parallel
// to tested against its slab first. A ray starting inside doesn't hit (the flags' 0x2, the exit,
// isn't transcribed: the engine's queries leave the flags 0). Scalar SSE, in the exe's order; each
// comparison keeps its COMISS / jump's sense (a NaN takes the branch an unordered compare takes).
namespace {

// The slabs both casts share (0x8EDB47..0x8EDF92 / 0x8ED5A6..0x8ED9E9): false when the ray misses
struct Slabs {
    f32 eps = 0, ex = 0, ey = 0, ez = 0;        // [ebp-0x30], [ebp-0xc], [ebp-0x14], [ebp-0x18]
    f32 dx = 0, dy = 0, dz = 0;                  // l − u per axis: [ebp-0x20], [ebp-0x40], [ebp-0x24]
    f32 nearX = 0, nearY = 0, nearZ = 0;         // the entries, clamped at 0
    f32 farX = 0, farY = 0, farZ = 0;            // the exits, clamped at the length
    f32 tNear = 0, tFar = 0;

    bool run(const Vec3& h, const QueryRecord& q) {
        const Vec3 o = q.ray.origin, d = q.ray.dir;

        // the extent's largest half (y against x, then z) sets the epsilons
        f32 m = h.y;
        if (!(h.y - h.x >= 0.0f)) m = h.x;
        f32 big = h.z;
        if (!(h.z - m >= 0.0f)) big = m;
        eps = (big * 2.0f) * 1e-05f;
        const f32 tiny = eps * 1e-15f;
        ex = eps - std::fabs(d.x);
        ey = eps - std::fabs(d.y);
        ez = eps - std::fabs(d.z);
        if (!(0.0f > ex && 0.0f > ey && 0.0f > ez)) {
            // an axis the ray is parallel to: outside its slab, no hit
            const f32 sx = -o.x - h.x >= 0.0f ? ex : -1.0f;
            const f32 sy = -o.y - h.y >= 0.0f ? ey : -1.0f;
            const f32 sz = -o.z - h.z >= 0.0f ? ez : -1.0f;

            if (!(0.0f > sx) || !(0.0f > sy) || !(0.0f > sz)) return false;
            const f32 tx = o.x - h.x >= 0.0f ? ex : -1.0f;
            const f32 ty = o.y - h.y >= 0.0f ? ey : -1.0f;
            const f32 tz = o.z - h.z >= 0.0f ? ez : -1.0f;

            if (!(0.0f > tx) || !(0.0f > ty) || !(0.0f > tz)) return false;
        }

        const f32 ix = 1.0f / (d.x + tiny), iy = 1.0f / (d.y + tiny), iz = 1.0f / (d.z + tiny);
        const f32 lx = (-h.x - o.x) * ix, ly = (-h.y - o.y) * iy, lz = (-h.z - o.z) * iz;
        const f32 ux = (h.x - o.x) * ix, uy = (h.y - o.y) * iy, uz = (h.z - o.z) * iz;

        dx = lx - ux;
        dy = ly - uy;
        dz = lz - uz;
        nearX = dx >= 0.0f ? ux : lx;
        nearY = dy >= 0.0f ? uy : ly;
        nearZ = dz >= 0.0f ? uz : lz;
        farX = dx >= 0.0f ? lx : ux;
        farY = dy >= 0.0f ? ly : uy;
        farZ = dz >= 0.0f ? lz : uz;
        const f32 L = q.ray.length;
        if (!(nearZ >= 0.0f)) nearZ = 0.0f;
        if (!(nearY >= 0.0f)) nearY = 0.0f;
        if (!(nearX >= 0.0f)) nearX = 0.0f;
        if (farZ - L >= 0.0f) farZ = L;
        if (farY - L >= 0.0f) farY = L;
        if (farX - L >= 0.0f) farX = L;
        tNear = nearY - nearX >= 0.0f ? nearY : nearX;
        if (nearZ - tNear >= 0.0f) tNear = nearZ;
        tFar = farY - farX >= 0.0f ? farX : farY;
        if (!(farZ - tFar >= 0.0f)) tFar = farZ;

        // apart, unless the direction is (nearly) zero on every axis
        if (!(tFar - tNear >= 0.0f) && (!(ex >= 0.0f) || !(ey >= 0.0f) || !(ez >= 0.0f))) return false;
        return true;
    }
};

bool startsInside(const Vec3& h, const QueryRecord& q) {
    const Vec3 o = q.ray.origin;
    return !(q.flags & 2) && h.x > std::fabs(o.x) && h.y > std::fabs(o.y) && h.z > std::fabs(o.z);
}

}  // namespace

bool ShapeBox::castRay(const QueryRecord& q, ShapeHits& hits) const {
    // 0x8EDAF0
    if (startsInside(halfExtents, q)) return false;
    Slabs s;
    if (!s.run(halfExtents, q)) return false;

    // an entry ahead on an axis the ray isn't parallel to: the entering hit
    const f32 cx = s.nearX - s.eps >= 0.0f ? s.ex : 1.0f;
    const f32 cy = s.nearY - s.eps >= 0.0f ? s.ey : 1.0f;
    const f32 cz = s.nearZ - s.eps >= 0.0f ? s.ez : 1.0f;
    const f32 nearEps = s.tNear - s.eps;

    hits.clear();
    if (!(cx >= 0.0f) || !(cy >= 0.0f) || !(cz >= 0.0f)) {
        // 0x8EE025
        const Vec3 o = q.ray.origin, d = q.ray.dir;
        const Vec3 p{o.x + d.x * s.tNear, d.y * s.tNear + o.y, o.z + d.z * s.tNear};
        ShapeHit h;

        h.distance = s.tNear;

        // the faces whose entry is the hit's (within the epsilon), signed against the direction
        f32 nx = s.dx >= 0.0f ? 1.0f : -1.0f;
        f32 ny = s.dy >= 0.0f ? 1.0f : -1.0f;
        f32 nz = s.dz >= 0.0f ? 1.0f : -1.0f;

        if (!(s.nearX - nearEps >= 0.0f)) nx = 0.0f;
        if (!(s.nearY - nearEps >= 0.0f)) ny = 0.0f;
        if (!(s.nearZ - nearEps >= 0.0f)) nz = 0.0f;
        const f32 inv = 1.0f / std::sqrt((ny * ny + nx * nx) + nz * nz);
        h.normal = {nx * inv, ny * inv, nz * inv};
        h.point = p;
        h.material = hitMaterial();
        h.subIndex = ~0u;
        hits.push_back(h);
    }

    // (the exit, with the flags' 0x2: 0x8EE1BF)
    return !hits.empty();
}

bool ShapeBox::anyRayHit(const QueryRecord& q) const {
    // 0x8ED550
    if (startsInside(halfExtents, q)) return false;
    Slabs s;
    if (!s.run(halfExtents, q)) return false;

    // the exit before the end on an axis the ray isn't parallel to
    const f32 Le = q.ray.length - s.eps;
    const f32 gx = s.farX - Le >= 0.0f ? 1.0f : s.ex;
    const f32 gy = s.farY - Le >= 0.0f ? 1.0f : s.ey;
    const f32 gz = s.farZ - Le >= 0.0f ? 1.0f : s.ez;

    if (!(gx >= 0.0f) || !(gy >= 0.0f) || !(gz >= 0.0f)) return true;

    // or the entry ahead (as the cast's)
    const f32 cx = s.nearX - s.eps >= 0.0f ? s.ex : 1.0f;
    const f32 cy = s.nearY - s.eps >= 0.0f ? s.ey : 1.0f;
    const f32 cz = s.nearZ - s.eps >= 0.0f ? s.ez : 1.0f;

    return !(cx >= 0.0f) || !(cy >= 0.0f) || !(cz >= 0.0f);
}

// The capsule's ray casts (vt+0xC 0x8EE890, vt+0x10 0x8EE550; docs/formats/motion_library.md
// 9.3), the axis along local Y from (0, −h, 0) to (0, h, 0). The cast brings the ray near first
// (0x8EF1D0), then tests the end sphere it meets first (0x8EEE50: the top one when the ray runs
// down), the cylinder (the segment against the infinite cylinder, its ends cut at the axis'
// ends; the hit kept within h plus an epsilon of the middle), and the other end sphere when
// neither gave a hit; a ray starting inside doesn't hit. The any-hit test is the distance
// between the ray's segment and the axis against the radius (the closest points of two
// segments). The flags' 0x2 (the exits) isn't transcribed: the engine's queries leave them 0.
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

// The convex hull's ray casts (vt+0xC 0x8F6AE0, vt+0x10 0x8F6960; docs/formats/motion_library.md
// 9.3): Cyrus–Beck against its distinct face planes (+0xA8), in fractions of the ray's length; an
// entering hit needs a fraction above 0 (a ray starting inside doesn't hit), its sub-index the
// face. The flags' 0x2 (the exit) isn't transcribed: the engine's queries leave them 0.
namespace {

// The clip both casts share: false when the ray leaves the hull before it enters it, or runs
// parallel outside a face's plane
struct Clip {
    f32 tEnter = 0.0f, tExit = 1.0f;
    Vec3 enterNormal;
    u32 enterFace = ~0u;

    bool run(const std::vector<FacePlane>& planes, const RayDescriptor& r, bool keepFaces) {
        const Vec3 o = r.origin;
        const Vec3 D{r.dir.x * r.length, r.dir.y * r.length, r.dir.z * r.length};
        for (u32 i = 0; i < planes.size(); i++) {
            const Vec3 n = planes[i].normal, p = planes[i].point;
            const f32 den = (n.y * D.y + n.x * D.x) + n.z * D.z;
            const f32 num = ((p.y * n.y + p.x * n.x) + p.z * n.z) - ((o.x * n.x + o.y * n.y) + o.z * n.z);

            if (den == 0.0f) {
                if (0.0f > num) return false;
                continue;
            }

            const f32 t = num / den;
            if (0.0f > den) {
                if (t > tEnter) {
                    tEnter = t;
                    if (keepFaces) {
                        enterNormal = n;
                        enterFace = i;
                    }
                }
            } else if (tExit > t) {
                tExit = t;
            }

            if (tEnter > tExit) return false;
        }

        return true;
    }
};

}  // namespace

bool ShapeConvex::castRay(const QueryRecord& q, ShapeHits& hits) const {
    // 0x8F6AE0
    Clip c;
    if (!c.run(facePlanes, q.ray, true)) return false;
    hits.clear();
    if (c.tEnter > 0.0f) {
        const Vec3 o = q.ray.origin, d = q.ray.dir;
        ShapeHit h;
        h.distance = q.ray.length * c.tEnter;
        h.normal = c.enterNormal;
        h.point = {d.x * h.distance + o.x, o.y + d.y * h.distance, o.z + d.z * h.distance};
        h.material = hitMaterial();
        h.subIndex = c.enterFace;
        hits.push_back(h);
    }

    // (the exit, with the flags' 0x2: 0x8F6D4E)
    return !hits.empty();
}

bool ShapeConvex::anyRayHit(const QueryRecord& q) const {
    // 0x8F6960
    Clip c;
    if (!c.run(facePlanes, q.ray, false)) return false;
    return (q.flags & 2) || c.tEnter > 0.0f;
}

// The triangle mesh's ray casts (vt+0xC 0x8F3B30 -> 0x8881A0 -> 0x888910, vt+0x10 0x8F3B10 ->
// 0x8883A0; docs/formats/motion_library.md 9.3): the tree's segment walk (0x886F60) gives the
// triangles the segment may cross, in its order, each one (filtered by its own material when the mesh has
// per-triangle materials) tested by Möller–Trumbore (0x888DB0, its barycentric slack 1e−5); the
// cast keeps every crossing whose triangle faces the ray (its normal, (P1 − P0) × (P2 − P1)
// normalised, at most 0 along the direction), one hit each, its sub-index the triangle's
// original index; the any-hit test stops at the first crossing facing it strictly (below 0). The
// record's flag 0x80 (+0x10) takes the back faces too (0x888CB7, 0x88883F): the sound
// propagation's ray sets it (docs/formats/sound.md, Field cutoff and propagation).
namespace {

struct Triangle {
    Vec3 p0, p1, p2;  // scaled by the shape's scale
    Vec3 normal;      // unit
};

// 0x888910's (and 0x8883A0's) triangle: the points scaled lane by lane, the normal e1 × e2 with
// e1 = P1 − P0, e2 = P2 − P1, normalised by 1 / √((ny² + nx²) + nz²)
Triangle triangleOf(const MeshData& m, u32 k, Vec3 s) {
    const auto& t = m.triangles()[k];
    const Vec3 a = m.points()[t[0]], b = m.points()[t[1]], c = m.points()[t[2]];
    Triangle r;

    r.p0 = {a.x * s.x, a.y * s.y, a.z * s.z};
    r.p1 = {b.x * s.x, b.y * s.y, b.z * s.z};
    r.p2 = {c.x * s.x, c.y * s.y, c.z * s.z};
    const f32 e1x = r.p1.x - r.p0.x, e1y = r.p1.y - r.p0.y, e1z = r.p1.z - r.p0.z;
    const f32 e2x = r.p2.x - r.p1.x, e2y = r.p2.y - r.p1.y, e2z = r.p2.z - r.p1.z;
    const f32 nx = e2z * e1y - e2y * e1z;
    const f32 ny = e2x * e1z - e2z * e1x;
    const f32 nz = e2y * e1x - e2x * e1y;
    const f32 inv = 1.0f / std::sqrt((ny * ny + nx * nx) + nz * nz);

    r.normal = {nx * inv, ny * inv, nz * inv};
    return r;
}

// 0x888DB0: the ray (origin, delta) against the triangle; the distance along the unit direction
bool rayTriangle(const Triangle& tri, Vec3 o, Vec3 delta, f32& t) {
    const f32 eps = 1e-05f;  // the triangle's +0x54 (0x3727C5AC)
    const Vec3 P0 = tri.p0, P1 = tri.p1, P2 = tri.p2;
    const f32 e2y = P2.y - P0.y, e2z = P2.z - P0.z, e1x = P1.x - P0.x, e1y = P1.y - P0.y;
    const f32 e2x = P2.x - P0.x, e1z = P1.z - P0.z;
    const f32 inv = 1.0f / std::sqrt((delta.y * delta.y + delta.x * delta.x) + delta.z * delta.z);
    const f32 ux = delta.x * inv, uy = delta.y * inv, uz = delta.z * inv;
    const f32 px = uy * e2z - uz * e2y;
    const f32 py = uz * e2x - ux * e2z;
    const f32 pz = ux * e2y - uy * e2x;
    const f32 det = (py * e1y + px * e1x) + pz * e1z;

    if (det == 0.0f) return false;
    const f32 sx = o.x - P0.x, sz = o.z - P0.z;
    const f32 id = 1.0f / det;
    const f32 sy = o.y - P0.y;
    const f32 u = ((sy * py + sx * px) + sz * pz) * id;
    const f32 neps = -eps;

    if (neps > u) return false;
    const f32 lim = eps + 1.0f;
    if (u > lim) return false;
    const f32 qx = sy * e1z - sz * e1y;
    const f32 qy = sz * e1x - sx * e1z;
    const f32 qz = sx * e1y - sy * e1x;
    const f32 v = ((qy * uy + qx * ux) + qz * uz) * id;

    if (neps > v) return false;
    if (v + u > lim) return false;
    t = ((qx * e2x + qy * e2y) + qz * e2z) * id;
    const f32 dd = (delta.x * delta.x + delta.y * delta.y) + delta.z * delta.z;

    return t >= 0.0f && dd >= t * t;
}

// The triangles the segment may cross (the tree's walk 0x886F60, no extents; ContactMeshQueries.h), in the
// walk's order
template <class Fn>
void candidates(const ShapeMesh& m, const RayDescriptor& r, Fn&& fn) {
    for (u16 k : segmentCandidates(m, r.origin, r.dir, r.length, Vec3{0, 0, 0}))
        if (!fn(u32(k))) return;
}

// The per-triangle material filter (0x888A1C): the triangle's own material's queriesFlags
// against the record's materials' masks; the mesh's material when it has no per-triangle ones
// (the per-body filter tested that, 0x8D41F0)
const Material* filteredMaterial(const ShapeMesh& m, const QueryRecord& q, u32 k, bool& pass) {
    pass = true;
    if (m.triangleMaterial.empty()) return m.hitMaterial();
    const Material* mat = m.materialOf(k);
    if (!mat) mat = &Material::defaultMaterial();
    pass = (q.materialAny & mat->queriesFlags) != 0 && (mat->queriesFlags & q.materialAll) == q.materialAll;

    return mat;
}

}  // namespace

bool ShapeMesh::castRay(const QueryRecord& q, ShapeHits& hits) const {
    // 0x888910
    const RayDescriptor& r = q.ray;
    const Vec3 o = r.origin;
    const Vec3 delta{r.dir.x * r.length, r.dir.y * r.length, r.dir.z * r.length};

    hits.clear();
    candidates(*this, r, [&](u32 k) {
        bool pass = true;
        const Material* mat = filteredMaterial(*this, q, k, pass);
        if (!pass) return true;
        const Triangle tri = triangleOf(*data, k, scale);
        f32 t = 0.0f;
        if (!rayTriangle(tri, o, delta, t)) return true;
        const Vec3 n = tri.normal, d = r.dir;
        if ((d.y * n.y + d.x * n.x) + d.z * n.z > 0.0f && !(q.flags & 0x80)) return true;  // a back face
        ShapeHit h;
        h.distance = t;
        h.point = {o.x + d.x * t, o.y + d.y * t, d.z * t + o.z};
        h.normal = n;
        h.material = mat;
        h.subIndex = data->originalIndex(k);
        hits.push_back(h);

        return true;
    });

    return !hits.empty();
}

bool ShapeMesh::anyRayHit(const QueryRecord& q) const {
    // 0x8883A0
    const RayDescriptor& r = q.ray;
    const Vec3 o = r.origin;
    const Vec3 delta{r.dir.x * r.length, r.dir.y * r.length, r.dir.z * r.length};
    bool hit = false;

    candidates(*this, r, [&](u32 k) {
        bool pass = true;
        filteredMaterial(*this, q, k, pass);
        if (!pass) return true;
        const Triangle tri = triangleOf(*data, k, scale);
        f32 t = 0.0f;
        if (!rayTriangle(tri, o, delta, t)) return true;
        const Vec3 n = tri.normal, d = r.dir;
        if ((n.y * d.y + n.x * d.x) + n.z * d.z >= 0.0f && !(q.flags & 0x80)) return true;  // a back face (or edge-on)
        hit = true;

        return false;
    });

    return hit;
}

f32 bringRayNear(const RayDescriptor& r, f32 e, RayDescriptor& out) {
    // 0x8EF8B0 / 0x8EF1D0, in their order
    const Vec3 o = r.origin, d = r.dir;
    const f32 oo = (o.x * o.x + o.y * o.y) + o.z * o.z;
    const f32 far = e * 10.0f;

    if (!(oo >= far * far)) {
        out = r;
        return 0.0f;
    }

    const f32 s = -((d.x * o.x + d.y * o.y) + d.z * o.z);
    f32 a = s - e;
    if (-a >= 0.0f) a = 0.0f;  // (COMISS −a, 0; JB keeps a)
    f32 b = s + e;
    if (!(r.length - b >= 0.0f)) b = r.length;
    out.origin = {o.x + d.x * a, o.y + d.y * a, o.z + d.z * a};
    out.dir = d;
    out.length = b - a;

    return a;
}

// The sphere's ray casts (vt+0xC 0x8EF5A0, vt+0x10 0x8EF470; docs/formats/motion_library.md 9.3):
// the ray brought near the centre first (0x8EF8B0), then the analytic crossing; the normal
// outward. A ray starting inside doesn't hit (the flags' 0x2, the exit, isn't transcribed: the
// engine's queries leave the flags 0).
bool ShapeSphere::castRay(const QueryRecord& q, ShapeHits& hits) const {
    // 0x8EF5A0, in its order
    RayDescriptor r;
    const f32 offset = bringRayNear(q.ray, radius * 2.0f, r);
    const Vec3 o = r.origin, d = r.dir;
    const f32 oo = (o.y * o.y + o.x * o.x) + o.z * o.z;
    const f32 rr = radius * radius;

    if (!(q.flags & 2) && rr > oo) return false;  // starting inside
    const f32 b = (o.x * d.x + o.y * d.y) + o.z * d.z;
    if (oo > rr && b > 0.0f) return false;  // outside and moving away
    const f32 disc = (b * b - oo) + rr;
    if (0.0f > disc) return false;
    const f32 s = std::sqrt(disc);
    const f32 t = -b - s;
    if (t > r.length) return false;
    hits.clear();
    if (t >= 0.0f) {
        const Vec3 p{o.x + d.x * t, o.y + d.y * t, o.z + d.z * t};
        ShapeHit h;
        h.distance = t + offset;
        const f32 inv = 1.0f / radius;
        h.normal = {p.x * inv, p.y * inv, p.z * inv};
        h.point = p;
        h.material = hitMaterial();
        h.subIndex = ~0u;
        hits.push_back(h);
    }

    // (the exit at s − b, with the flags' 0x2: 0x8EF7A8)
    return !hits.empty();
}

bool ShapeSphere::anyRayHit(const QueryRecord& q) const {
    // 0x8EF470, in its order
    RayDescriptor r;
    bringRayNear(q.ray, radius * 2.0f, r);
    const Vec3 o = r.origin, d = r.dir;
    const f32 oo = (o.y * o.y + o.x * o.x) + o.z * o.z;
    const f32 rr = radius * radius;

    if (!(q.flags & 2) && rr > oo) return false;
    const f32 b = (o.y * d.y + o.x * d.x) + o.z * d.z;
    if (oo > rr && b > 0.0f) return false;
    const f32 b2 = b * b;
    const f32 disc = (b2 - oo) + rr;
    if (0.0f > disc) return false;
    const f32 e = r.length + b, e2 = e * e;
    if (b > 0.0f) return e2 >= disc;
    if (0.0f > e) return disc >= e2 && b2 >= disc;

    return b2 >= disc || e2 >= disc;
}

}  // namespace LyN::MotionLibrary
