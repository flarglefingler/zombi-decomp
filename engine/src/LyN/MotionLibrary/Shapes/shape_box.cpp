#include "MotionLibrary/Shapes/shape_box.h"

#include <cmath>

#include "MotionLibrary/RigidBody.h"

namespace LyN::MotionLibrary {

Aabb ShapeBox::aabb(const Transform& w) const {
    // 0x8ED420: per world axis (|X_i|·hx + |Y_i|·hy) + |Z_i|·hz round the centre
    const Vec3& h = halfExtents;
    const Vec3 e{(std::fabs(w.x.x) * h.x + std::fabs(w.y.x) * h.y) + std::fabs(w.z.x) * h.z,
                 (std::fabs(w.x.y) * h.x + std::fabs(w.y.y) * h.y) + std::fabs(w.z.y) * h.z,
                 (std::fabs(w.x.z) * h.x + std::fabs(w.y.z) * h.y) + std::fabs(w.z.z) * h.z};

    return {w.t - e, w.t + e};
}

void setBoxHalfExtents(Body& body, u32 entry, Vec3 halfExtents) {
    // 0x87A510
    static_cast<ShapeBox&>(*body.entries()[entry].shape).halfExtents = halfExtents;
    if (body.kind() == Body::kRigid) static_cast<RigidBody&>(body).keyframedMassProperties();
    body.changed();
}

bool ShapeBox::containsPoint(Vec3 p) const {
    // 0x879560: |x| − hx, |y| − hy and |z| − hz each not above 0 (COMISS, JC: a NaN compares unordered, outside)
    return std::fabs(p.x) - halfExtents.x <= 0.0f && std::fabs(p.y) - halfExtents.y <= 0.0f &&
           std::fabs(p.z) - halfExtents.z <= 0.0f;
}

f32 ShapeBox::volume() const {
    // 0x879EF0: ((hx·8)·hy)·hz
    return ((halfExtents.x * 8.0f) * halfExtents.y) * halfExtents.z;
}

Matrix3 ShapeBox::unitInertia() const {
    // 0x8799B0: c = V·0.33333334; (hz² + hy²)·c, (hz² + hx²)·c, (hy² + hx²)·c
    const f32 x2 = halfExtents.x * halfExtents.x, y2 = halfExtents.y * halfExtents.y,
              z2 = halfExtents.z * halfExtents.z;
    const f32 c = volume() * 0.33333334f;

    return {{{(z2 + y2) * c, 0, 0}, {0, (z2 + x2) * c, 0}, {0, 0, (y2 + x2) * c}}};
}

V4 ShapeBox::support(V4 dir) const {
    // 0x879CA0: each half extent (w masked) negated where the direction's component is below 0
    // (CMPLTPS, ANDPS / ANDNPS / ORPS)
    const V4 h = V4::from(halfExtents);
    return {dir.x < 0.0f ? -h.x : h.x, dir.y < 0.0f ? -h.y : h.y, dir.z < 0.0f ? -h.z : h.z, dir.w < 0.0f ? -h.w : h.w};
}

}  // namespace LyN::MotionLibrary
