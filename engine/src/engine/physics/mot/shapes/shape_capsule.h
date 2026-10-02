#pragma once

#include "mot/shapes/shape.h"

// The capsule (type 0x8004, vtable 0xCB23B8, 0x20 bytes: +0x18 the half length of its cylinder,
// +0x1C the radius; its axis is the local Y; made by 0x87A800 from the .mtn's capsule shape).
namespace mot {

class ShapeCapsule final : public Shape {
public:
    ShapeCapsule(f32 halfLength, f32 radius) : Shape(Capsule), halfLength(halfLength), radius(radius) {}
    Aabb aabb(const Transform& world) const override;  // 0x8EE4A0
    f32 volume() const override;                       // 0x879F20
    Matrix3 unitInertia() const override;              // 0x879A60

    f32 halfLength;  // +0x18
    f32 radius;      // +0x1C
};

}  // namespace mot
