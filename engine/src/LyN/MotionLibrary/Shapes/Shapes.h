#pragma once

#include <memory>
#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Queries/QueryRecord.h"
#include "MotionLibrary/Collision/Polytope.h"
#include "MotionLibrary/Shapes/Convex/ConvexPolytope.h"
#include "MotionLibrary/Shapes/Convex/Quickhull.h"

// Shapes (header): the library's shapes, the geometry a body is made of (the triangle mesh is in ShapeMesh.h).
//   Shape         the base class: the 0x18-byte header (type, material) and the virtual calls every shape answers
//                 (box in the world, volume, centre of mass, inertia, support point, ray casts, point inside)
//   ShapeConvex   the convex hull (type 0x8005), built from a .geo's points by quickhull
//   ShapeBox,
//   ShapeCapsule,
//   ShapeSphere   the primitives (types 0x8003, 0x8004, 0x8002), with the engine's setters of their size
// Was: ShapesShape.h (Shape), ShapeConvex.h, shape_box.h, shape_capsule.h, shape_sphere.h.
// Specified in docs/formats/motion_library.md 8.1.
// Many files include this header: change only parameter names, comments and constants here.

namespace LyN::MotionLibrary {

class Body;

// A library shape (docs/formats/motion_library.md 8.1). Every shape starts with a 0x18-byte header:
// +0 the vtable, +4 −1, +8 the engine's shape wrapper, +0x10 its material, +0x14 a u16 type whose
// bit 0x8000 marks a volumetric shape (it has mass and collides on a dynamic body). The shapes the
// data uses are the sphere (0x8002), the box (0x8003), the capsule (0x8004), the convex hull (0x8005)
// and the triangle mesh (6, in ShapeMesh.h), one class each.
class Shape {
public:
    enum Type : u16 { kSphere = 0x8002, kBox = 0x8003, kCapsule = 0x8004, kConvex = 0x8005, kTriMesh = 6 };

    // The type's bit that marks a volumetric shape (+0x14 & 0x8000)
    static constexpr u16 kVolumetricBit = 0x8000;

    explicit Shape(Type type) : type_(type) {}
    virtual ~Shape() = default;
    Shape(const Shape&) = delete;
    Shape& operator=(const Shape&) = delete;

    Type type() const { return type_; }
    bool volumetric() const { return type_ & kVolumetricBit; }  // +0x14 & 0x8000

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
    // with room for no hit). The casts are in MotionLibrary/Queries/Rays.cpp (was
    // mot/queries/ray_*.cpp); none for type 7, which no data has
    // (docs/formats/motion_library.md 9.3)
    virtual bool castRay(const QueryRecord& record, ShapeHits& hits) const { return false; }
    virtual bool anyRayHit(const QueryRecord& record) const { return false; }

    // vt+0x2C (0x8796E0 sphere, 0x879560 box): whether a point in the shape's frame is inside it, the
    // boundary included (a NaN is outside); false for a shape that has none (the zones use the sphere
    // and the box)
    virtual bool containsPoint(Vec3 point) const { return false; }

    // The material a hit gives (+0x10: the default one, 0x8797C0, when it has none of its own)
    const Material* hitMaterial() const;

    const Material* material = nullptr;  // +0x10 (null: the default material, 0x8797C0)

private:
    Type type_;
};

inline const Material* Shape::hitMaterial() const { return material ? material : &Material::defaultMaterial(); }

// The convex hull (type 0x8005, vtable 0xCB2AF8, 0x140 bytes; docs/formats/motion_library.md 8.1),
// as 0x881980 makes it from a .geo's points: quickhull (0x8F5BC0) within a tolerance (0.03 from
// the .mtn, 0x7366E0), the shape from its vertices and triangles (0x8F7B40 -> 0x8F5D10: the box,
// the polytope 0x917500, the face planes 0x8F9300), then 0x8FA840(1) (the mass properties and the
// support map). Its vtable: vt+4 0x8F6E30 (the query kinds it answers, 1 and 5), vt+8 0x8F6450
// (the box), vt+0xC / +0x10 0x8F6AE0 / 0x8F6960 (ray casts against the face planes), vt+0x14
// 0x8F6E50 (the deserialiser), vt+0x18 0x8F6160 (a copy), vt+0x1C 0x8E8D80 (the material to
// another shape), vt+0x20 / +0x24 0x8F66F0 / 0x8F66B0 (the support point), vt+0x28 / +0x2C
// 0x8815C0 / 0x881540 (a point inside the face planes), vt+0x30 / +0x34 / +0x38 the volume, the
// centre of mass and the inertia, vt+0x3C / +0x40 0x8816B0 and vt+0x44 0x8816C0 the diameter.
class ShapeConvex final : public Shape {
public:
    // 0x881980's library part: null when quickhull fails (*error its code), as 0x881980 then makes
    // no shape
    static std::unique_ptr<ShapeConvex> build(const Vec3* sourcePoints, u32 count, f32 tolerance, i32* error = nullptr);

    Aabb aabb(const Transform& world) const override;           // 0x8F6450
    f32 volume() const override { return volume_; }             // 0x881720
    Vec3 centerOfMass() const override { return centre_; }      // 0x881690
    Matrix3 unitInertia() const override { return inertia_; }   // 0x8816E0

    // vt+0x24 0x8F66B0: the vertex furthest along `direction` (0x8F6720)
    Vec3 supportPoint(Vec3 direction) const;

    // vt+0x20 0x8F66F0: the same with its w lane cleared (what MPR walks)
    V4 support(V4 dir) const override { return V4::from(supportPoint(dir.xyz())); }

    // 0x8F6AE0 (MotionLibrary/Queries/Rays.cpp)
    bool castRay(const QueryRecord& record, ShapeHits& hits) const override;
    bool anyRayHit(const QueryRecord& record) const override;  // 0x8F6960

    // +0xB0: the polytope the convex routines take
    const Polytope& polytope() const { return polytope_.view(); }

    std::vector<Vec3> points;             // +0x18: the hull's vertices (+0x1C their count + 1)
    std::vector<HullTriangle> triangles;  // +0x20 / +0x24
    f32 diameter = 0.0f;                  // +0x70 (0x8F8970)
    Aabb box;                             // +0x74: the vertices' (0x8F5D10)
    SupportMap supportMap;                // +0x8C .. +0xA4
    std::vector<FacePlane> facePlanes;    // +0xA8 / +0xAC (0x8F9300)
    Vec3 average;                         // +0xF0: the vertices' average (0x8F87B0)

private:
    ShapeConvex() : Shape(kConvex) {}

    f32 volume_ = 0.0f;        // +0x28
    Vec3 centre_;              // +0x2C
    Matrix3 inertia_;          // +0x40 / +0x50 / +0x60
    ConvexPolytope polytope_;  // +0xB0
};

// The box (type 0x8003, vtable 0xCB2370, 0x28 bytes: +0x18 the half extents; made by 0x87A690
// from the .mtn's box shape).
class ShapeBox final : public Shape {
public:
    explicit ShapeBox(Vec3 halfExtents) : Shape(kBox), halfExtents(halfExtents) {}
    Aabb aabb(const Transform& world) const override;  // 0x8ED420
    f32 volume() const override;                       // 0x879EF0
    Matrix3 unitInertia() const override;              // 0x8799B0
    V4 support(V4 dir) const override;                 // 0x879CA0

    // 0x8EDAF0 (MotionLibrary/Queries/Rays.cpp)
    bool castRay(const QueryRecord& record, ShapeHits& hits) const override;
    bool anyRayHit(const QueryRecord& record) const override;  // 0x8ED550
    bool containsPoint(Vec3 point) const override;             // 0x879560

    Vec3 halfExtents;  // +0x18
};

// The engine's shape wrapper vt+0x98 on a box (0x736590 -> 0x87A510): the entry's half extents (+0x18..+0x20)
// written, then as setSphereRadius
void setBoxHalfExtents(class Body& body, u32 entry, Vec3 halfExtents);

// The capsule (type 0x8004, vtable 0xCB23B8, 0x20 bytes: +0x18 the half length of its cylinder,
// +0x1C the radius; its axis is the local Y; made by 0x87A800 from the .mtn's capsule shape).
class ShapeCapsule final : public Shape {
public:
    ShapeCapsule(f32 halfLength, f32 radius) : Shape(kCapsule), halfLength(halfLength), radius(radius) {}
    Aabb aabb(const Transform& world) const override;  // 0x8EE4A0
    f32 volume() const override;                       // 0x879F20
    Matrix3 unitInertia() const override;              // 0x879A60
    V4 support(V4 dir) const override;                 // 0x879D70

    // 0x8EE890 (MotionLibrary/Queries/Rays.cpp)
    bool castRay(const QueryRecord& record, ShapeHits& hits) const override;
    bool anyRayHit(const QueryRecord& record) const override;  // 0x8EE550

    f32 halfLength;  // +0x18
    f32 radius;      // +0x1C
};

// 0x87A5B0: the half length of `body`'s entry `entry` (a capsule); on a rigid body its mass
// properties as RigidBody::keyframedMassProperties (waiting while it's keyframed: +0x6E bit 4),
// then the box and the world's notice (0x8E68A0(0), Body::changed)
void setCapsuleHalfLength(Body& body, u32 entry, f32 halfLength);

// The sphere (type 0x8002, vtable 0xCB2400, 0x1C bytes: +0x18 the radius; made by 0x87A970 from the
// .mtn's sphere shape).
class ShapeSphere final : public Shape {
public:
    explicit ShapeSphere(f32 radius) : Shape(kSphere), radius(radius) {}
    Aabb aabb(const Transform& world) const override;  // 0x8EF400
    f32 volume() const override;                       // 0x879F60
    Matrix3 unitInertia() const override;              // 0x879BB0
    V4 support(V4 dir) const override;                 // 0x879E80

    // 0x8EF5A0 (MotionLibrary/Queries/Rays.cpp)
    bool castRay(const QueryRecord& record, ShapeHits& hits) const override;
    bool anyRayHit(const QueryRecord& record) const override;  // 0x8EF470
    bool containsPoint(Vec3 point) const override;             // 0x8796E0

    f32 radius;  // +0x18
};

// The engine's shape wrapper vt+0x98 on a sphere (0x736070 -> 0x87A5B0, the same body as the capsule's half length:
// the entry's +0x18 written, a volumetric shape's mass properties taken again)
void setSphereRadius(class Body& body, u32 entry, f32 radius);

}  // namespace LyN::MotionLibrary
