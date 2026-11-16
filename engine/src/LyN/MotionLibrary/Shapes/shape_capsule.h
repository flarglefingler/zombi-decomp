#pragma once

#include "MotionLibrary/Shapes/ShapesShape.h"

// The capsule (type 0x8004, vtable 0xCB23B8, 0x20 bytes: +0x18 the half length of its cylinder,
// +0x1C the radius; its axis is the local Y; made by 0x87A800 from the .mtn's capsule shape).
namespace LyN::MotionLibrary {

class ShapeCapsule final : public Shape {
public:
    ShapeCapsule(f32 halfLength, f32 radius) : Shape(kCapsule), halfLength(halfLength), radius(radius) {}
    Aabb aabb(const Transform& world) const override;  // 0x8EE4A0
    f32 volume() const override;                       // 0x879F20
    Matrix3 unitInertia() const override;              // 0x879A60
    V4 support(V4 dir) const override;                 // 0x879D70
    // 0x8EE890 (MotionLibrary/Queries/ray_capsule.cpp)
    bool castRay(const QueryRecord& q, ShapeHits& hits) const override;
    bool anyRayHit(const QueryRecord& q) const override;                 // 0x8EE550

    f32 halfLength;  // +0x18
    f32 radius;      // +0x1C
};

class Body;

// 0x87A5B0: the half length of `body`'s entry `entry` (a capsule); on a rigid body its mass
// properties as RigidBody::keyframedMassProperties (waiting while it's keyframed: +0x6E bit 4),
// then the box and the world's notice (0x8E68A0(0), Body::changed)
void setCapsuleHalfLength(Body& body, u32 entry, f32 halfLength);

}  // namespace LyN::MotionLibrary
