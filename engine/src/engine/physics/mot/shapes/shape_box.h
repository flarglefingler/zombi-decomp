#pragma once

#include "mot/shapes/shape.h"

// The box (type 0x8003, vtable 0xCB2370, 0x28 bytes: +0x18 the half extents; made by 0x87A690
// from the .mtn's box shape).
namespace mot {

class ShapeBox final : public Shape {
public:
    explicit ShapeBox(Vec3 halfExtents) : Shape(Box), halfExtents(halfExtents) {}
    Aabb aabb(const Transform& world) const override;  // 0x8ED420
    f32 volume() const override;                       // 0x879EF0
    Matrix3 unitInertia() const override;              // 0x8799B0
    V4 support(V4 dir) const override;                 // 0x879CA0
    bool castRay(const QueryRecord& q, ShapeHits& hits) const override;  // 0x8EDAF0 (mot/queries/ray_box.cpp)
    bool anyRayHit(const QueryRecord& q) const override;                 // 0x8ED550

    Vec3 halfExtents;  // +0x18
};

}  // namespace mot
