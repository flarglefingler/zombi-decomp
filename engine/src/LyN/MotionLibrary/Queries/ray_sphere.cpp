// The sphere's ray casts (vt+0xC 0x8EF5A0, vt+0x10 0x8EF470; docs/formats/motion_library.md 9.3):
// the ray brought near the centre first (0x8EF8B0), then the analytic crossing; the normal
// outward. A ray starting inside doesn't hit (the flags' 0x2, the exit, isn't transcribed: the
// engine's queries leave the flags 0).
#include <cmath>

#include "MotionLibrary/Queries/Rays.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

namespace LyN::MotionLibrary {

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
