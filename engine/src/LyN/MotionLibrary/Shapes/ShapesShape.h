#pragma once

#include "Gear/Core/Types.h"
#include "MotionLibrary/material.h"
#include "MotionLibrary/math.h"
#include "MotionLibrary/Queries/query_record.h"
#include "MotionLibrary/v4.h"

// A library shape (docs/formats/motion_library.md 8.1). Every shape starts with a 0x18-byte header:
// +0 the vtable, +4 −1, +8 the engine's shape wrapper, +0x10 its material, +0x14 a u16 type whose
// bit 0x8000 marks a volumetric shape (it has mass and collides on a dynamic body). The shapes the
// data uses are the sphere (0x8002), the box (0x8003), the capsule (0x8004), the convex hull (0x8005)
// and the triangle mesh (6), one file each.
namespace LyN::MotionLibrary {

class Shape {
public:
    enum Type : u16 { kSphere = 0x8002, kBox = 0x8003, kCapsule = 0x8004, kConvex = 0x8005, kTriMesh = 6 };

    explicit Shape(Type type) : type_(type) {}
    virtual ~Shape() = default;
    Shape(const Shape&) = delete;
    Shape& operator=(const Shape&) = delete;

    Type type() const { return type_; }
    bool volumetric() const { return type_ & 0x8000; }  // +0x14 & 0x8000

    // vt+8: the box round the shape at `world` (the shape's frame in the world: its body's transform
    // composed with the entry's local one, 0x8E6D60)
    virtual Aabb aabb(const Transform& world) const = 0;

    // vt+0x30: the volume (0 for a mesh); vt+0x34 the centre of mass in the shape's frame; vt+0x38
    // the inertia of the volume at unit density about it, a diagonal 3x3 for the primitives
    virtual f32 volume() const { return 0.0f; }
    virtual Vec3 centerOfMass() const { return {}; }  // 0x8797A0 for the primitives: the origin
    virtual Matrix3 unitInertia() const { return {}; }

    // vt+0x20: the shape's point farthest along `dir` (in the shape's frame), which MPR (0x91ACF0)
    // and the GJK routines walk; [I] none for a mesh (the meshes' pairs have their own routines)
    virtual V4 support(V4 dir) const { return {}; }

    // vt+0xC: the record's ray (in the shape's frame) against the shape, its hits appended to
    // `hits` (cleared first by the primitives); whether it hit. vt+0x10: the any-hit test (a cast
    // with room for no hit). The casts are mot/queries/ray_*.cpp; none for type 7, which no data
    // has (docs/formats/motion_library.md 9.3)
    virtual bool castRay(const QueryRecord& q, ShapeHits& hits) const { return false; }
    virtual bool anyRayHit(const QueryRecord& q) const { return false; }

    // vt+0x2C (0x8796E0 sphere, 0x879560 box): whether a point in the shape's frame is inside it, the
    // boundary included (a NaN is outside); false for a shape that has none (the zones use the sphere
    // and the box)
    virtual bool containsPoint(Vec3 p) const { return false; }

    // The material a hit gives (+0x10: the default one, 0x8797C0, when it has none of its own)
    const Material* hitMaterial() const;

    const Material* material = nullptr;  // +0x10 (null: the default material, 0x8797C0)

private:
    Type type_;
};

inline const Material* Shape::hitMaterial() const { return material ? material : &Material::defaultMaterial(); }

}  // namespace LyN::MotionLibrary
