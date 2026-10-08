#pragma once

#include "mot/shapes/shape.h"

// The sphere (type 0x8002, vtable 0xCB2400, 0x1C bytes: +0x18 the radius; made by 0x87A970 from the
// .mtn's sphere shape).
namespace mot {

class ShapeSphere final : public Shape {
public:
    explicit ShapeSphere(f32 radius) : Shape(Sphere), radius(radius) {}
    Aabb aabb(const Transform& world) const override;  // 0x8EF400
    f32 volume() const override;                       // 0x879F60
    Matrix3 unitInertia() const override;              // 0x879BB0
    V4 support(V4 dir) const override;                 // 0x879E80
    bool castRay(const QueryRecord& q, ShapeHits& hits) const override;  // 0x8EF5A0 (mot/queries/ray_sphere.cpp)
    bool anyRayHit(const QueryRecord& q) const override;                 // 0x8EF470

    f32 radius;  // +0x18
};

}  // namespace mot
