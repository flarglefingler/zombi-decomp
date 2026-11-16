#include "MotionLibrary/Shapes/shape_sphere.h"

#include "MotionLibrary/RigidBody.h"

namespace LyN::MotionLibrary {

void setSphereRadius(Body& body, u32 entry, f32 radius) {
    // 0x87A5B0 (as setCapsuleHalfLength)
    static_cast<ShapeSphere&>(*body.entries()[entry].shape).radius = radius;
    if (body.kind() == Body::kRigid) static_cast<RigidBody&>(body).keyframedMassProperties();
    body.changed();
}

bool ShapeSphere::containsPoint(Vec3 p) const {
    // 0x8796E0: r·r against (x·x + y·y) + z·z (COMISS, SETNC: not below it; a NaN compares unordered, outside)
    const f32 sum = (p.x * p.x + p.y * p.y) + p.z * p.z;
    return radius * radius >= sum;
}

Aabb ShapeSphere::aabb(const Transform& w) const {
    // 0x8EF400: the centre ± the radius
    return {{w.t.x - radius, w.t.y - radius, w.t.z - radius}, {w.t.x + radius, w.t.y + radius, w.t.z + radius}};
}

f32 ShapeSphere::volume() const {
    // 0x879F60: (r·r)·(r·4.1887903)
    return (radius * radius) * (radius * 4.1887903f);
}

Matrix3 ShapeSphere::unitInertia() const {
    // 0x879BB0: V·((r·r)·0.4) on the diagonal
    const f32 i = volume() * ((radius * radius) * 0.4f);
    return {{{i, 0, 0}, {0, i, 0}, {0, 0, i}}};
}

V4 ShapeSphere::support(V4 dir) const {
    // 0x879E80: the direction scaled to the radius, (r / |d|) × d, when |d| > 0 (its lanes x, y,
    // z); else (r, 0, 0)
    const V4 len = sqrt4(dot4(dir, dir));
    if (0.0f < len.x && 0.0f < len.y && 0.0f < len.z) return dir * (V4::splat(radius) / len);

    return {radius, 0, 0, 0};
}

}  // namespace LyN::MotionLibrary
