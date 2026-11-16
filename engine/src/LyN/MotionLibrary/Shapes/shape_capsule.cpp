#include "MotionLibrary/Shapes/shape_capsule.h"

#include <cmath>

#include "MotionLibrary/RigidBody.h"

namespace LyN::MotionLibrary {

void setCapsuleHalfLength(Body& body, u32 entry, f32 halfLength) {
    // 0x87A5B0
    static_cast<ShapeCapsule&>(*body.entries()[entry].shape).halfLength = halfLength;
    if (body.kind() == Body::kRigid) static_cast<RigidBody&>(body).keyframedMassProperties();
    body.changed();
}

Aabb ShapeCapsule::aabb(const Transform& w) const {
    // 0x8EE4A0: per world axis |Y_i·l| + r round the centre
    const Vec3 e{std::fabs(w.y.x * halfLength) + radius, std::fabs(w.y.y * halfLength) + radius,
                 std::fabs(w.y.z * halfLength) + radius};
    return {w.t - e, w.t + e};
}

f32 ShapeCapsule::volume() const {
    // 0x879F20: (l·6.2831855 + r·4.1887903)·(r·r)
    return (halfLength * 6.2831855f + radius * 4.1887903f) * (radius * radius);
}

Matrix3 ShapeCapsule::unitInertia() const {
    // 0x879A60: the volume split between the sphere and the cylinder by 4r : 3L (L = 2l), each
    // part's inertia about the centre (the operation order of the assembly)
    const f32 r = radius, L = halfLength * 2.0f;
    const f32 r2 = r * r, L2 = L * L;
    const f32 V = volume();
    const f32 inv = 1.0f / (L * 3.0f + r * 4.0f);
    const f32 mSphere = ((V * 4.0f) * r) * inv;
    const f32 mCylinder = ((V * 3.0f) * L) * inv;
    const f32 ixx =
        (((r * 0.375f) * L + r2 * 0.4f) + L2 * 0.25f) * mSphere + (L2 * 0.083333336f + r2 * 0.25f) * mCylinder;
    const f32 iyy = (mSphere * 0.4f + mCylinder * 0.5f) * r2;

    return {{{ixx, 0, 0}, {0, iyy, 0}, {0, 0, ixx}}};
}

V4 ShapeCapsule::support(V4 dir) const {
    // 0x879D70: the direction scaled to the radius, (r / |d|) × d (no test for a zero direction),
    // then the half length added along Y, its sign the direction's Y's (−h when d.y < 0)
    const V4 n = dir * (V4::splat(radius) / sqrt4(dot4(dir, dir)));
    const f32 h = dir.y < 0.0f ? -halfLength : halfLength;

    return {n.x, h + n.y, n.z, n.w};
}

}  // namespace LyN::MotionLibrary
