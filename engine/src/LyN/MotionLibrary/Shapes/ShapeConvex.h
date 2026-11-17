#pragma once

#include <memory>
#include <vector>

#include "MotionLibrary/Collision/Polytope.h"
#include "MotionLibrary/Shapes/Convex/convex_polytope.h"
#include "MotionLibrary/Shapes/Convex/face_planes.h"
#include "MotionLibrary/Shapes/Convex/Quickhull.h"
#include "MotionLibrary/Shapes/Convex/support_map.h"
#include "MotionLibrary/Shapes/ShapesShape.h"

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
namespace LyN::MotionLibrary {

class ShapeConvex final : public Shape {
public:
    // 0x881980's library part: null when quickhull fails (*error its code), as 0x881980 then makes
    // no shape
    static std::unique_ptr<ShapeConvex> build(const Vec3* points, u32 count, f32 tolerance, i32* error = nullptr);

    Aabb aabb(const Transform& world) const override;  // 0x8F6450
    f32 volume() const override { return volume_; }     // 0x881720
    Vec3 centerOfMass() const override { return centre_; }  // 0x881690
    Matrix3 unitInertia() const override { return inertia_; }  // 0x8816E0

    // vt+0x24 0x8F66B0: the vertex furthest along `direction` (0x8F6720)
    Vec3 supportPoint(Vec3 direction) const;

    // vt+0x20 0x8F66F0: the same with its w lane cleared (what MPR walks)
    V4 support(V4 dir) const override { return V4::from(supportPoint(dir.xyz())); }
    // 0x8F6AE0 (MotionLibrary/Queries/ray_hull.cpp)
    bool castRay(const QueryRecord& q, ShapeHits& hits) const override;
    bool anyRayHit(const QueryRecord& q) const override;                 // 0x8F6960

    // +0xB0: the polytope the convex routines take
    const Polytope& polytope() const { return polytope_.view(); }

    std::vector<Vec3> points;              // +0x18: the hull's vertices (+0x1C their count + 1)
    std::vector<HullTriangle> triangles;   // +0x20 / +0x24
    f32 diameter = 0.0f;                   // +0x70 (0x8F8970)
    Aabb box;                              // +0x74: the vertices' (0x8F5D10)
    SupportMap supportMap;                 // +0x8C .. +0xA4
    std::vector<FacePlane> facePlanes;     // +0xA8 / +0xAC (0x8F9300)
    Vec3 average;                          // +0xF0: the vertices' average (0x8F87B0)

private:
    ShapeConvex() : Shape(kConvex) {}

    f32 volume_ = 0.0f;      // +0x28
    Vec3 centre_;            // +0x2C
    Matrix3 inertia_;        // +0x40 / +0x50 / +0x60
    ConvexPolytope polytope_;  // +0xB0
};

}  // namespace LyN::MotionLibrary
