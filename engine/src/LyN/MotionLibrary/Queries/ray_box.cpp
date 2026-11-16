// The box's ray casts (vt+0xC 0x8EDAF0, vt+0x10 0x8ED550; docs/formats/motion_library.md 9.3):
// slabs, the direction nudged by a tiny epsilon off zero, an axis the ray runs (nearly) parallel
// to tested against its slab first. A ray starting inside doesn't hit (the flags' 0x2, the exit,
// isn't transcribed: the engine's queries leave the flags 0). Scalar SSE, in the exe's order; each
// comparison keeps its COMISS / jump's sense (a NaN takes the branch an unordered compare takes).
#include <cmath>

#include "MotionLibrary/Shapes/shape_box.h"

namespace LyN::MotionLibrary {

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

}  // namespace LyN::MotionLibrary
