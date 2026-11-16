#pragma once

#include "MotionLibrary/Shapes/ShapesShape.h"

// The sphere (type 0x8002, vtable 0xCB2400, 0x1C bytes: +0x18 the radius; made by 0x87A970 from the
// .mtn's sphere shape).
namespace LyN::MotionLibrary {

class ShapeSphere final : public Shape {
public:
    explicit ShapeSphere(f32 radius) : Shape(kSphere), radius(radius) {}
    Aabb aabb(const Transform& world) const override;  // 0x8EF400
    f32 volume() const override;                       // 0x879F60
    Matrix3 unitInertia() const override;              // 0x879BB0
    V4 support(V4 dir) const override;                 // 0x879E80
    // 0x8EF5A0 (MotionLibrary/Queries/ray_sphere.cpp)
    bool castRay(const QueryRecord& q, ShapeHits& hits) const override;
    bool anyRayHit(const QueryRecord& q) const override;                 // 0x8EF470
    bool containsPoint(Vec3 p) const override;                           // 0x8796E0

    f32 radius;  // +0x18
};

// The engine's shape wrapper vt+0x98 on a sphere (0x736070 -> 0x87A5B0, the same body as the capsule's half length:
// the entry's +0x18 written, a volumetric shape's mass properties taken again)
void setSphereRadius(class Body& body, u32 entry, f32 radius);

}  // namespace LyN::MotionLibrary
