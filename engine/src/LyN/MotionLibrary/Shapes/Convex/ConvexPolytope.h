#pragma once

#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Collision/Polytope.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Shapes/Convex/Quickhull.h"

// ConvexPolytope (header): ConvexPolytope, FacePlane, SupportMap, HullMass.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   convex_polytope.h                 ConvexPolytope
//   face_planes.h                     FacePlane
//   point_box.h                       (no class of its own)
//   support_map.h                     SupportMap
//   mass_properties.h                 HullMass

namespace LyN::MotionLibrary {

// A convex hull's polytope (0x917500, the hull's +0xB0; docs/formats/motion_library.md 8.1): its
// points, its faces (one per triangle, then coplanar neighbours merged into convex polygons), its
// edges and the faces' points, as the library's convex routines read them (MotionLibrary/Collision/
// polytope.h). The exe keeps it in one block (the 0x18-byte header, then the points, faces, edges
// and indices); the vectors here hold the same arrays, and view() the header.
class ConvexPolytope {
public:
    ConvexPolytope() = default;
    ConvexPolytope(const Vec3* points, u16 pointCount, const HullTriangle* triangles, u16 triangleCount);
    ConvexPolytope(const ConvexPolytope&) = delete;
    ConvexPolytope& operator=(const ConvexPolytope&) = delete;
    ConvexPolytope(ConvexPolytope&&) = default;  // the vectors keep their buffers: the view stays good
    ConvexPolytope& operator=(ConvexPolytope&&) = default;

    const Polytope& view() const { return view_; }

    std::vector<Vec3> points;
    std::vector<PolytopeFace> faces;
    std::vector<PolytopeEdge> edges;
    std::vector<u16> indices;

private:
    Polytope view_;
};

// A hull's distinct face planes (0x8F9300, the hull's +0xA8 with its u16 count at +0xAC;
// docs/formats/motion_library.md 8.1): each triangle's unit normal with its first vertex, unless
// an earlier one's normal matches within 1e−5 per component. The hull's ray casts (vt+0xC
// 0x8F6AE0, vt+0x10 0x8F6960) and point tests (vt+0x28 0x8815C0, vt+0x2C 0x881540) read them.
struct FacePlane {
    Vec3 normal;  // +0
    Vec3 point;   // +0xC: a point on it
};

// `indexCount` is the triangles' index count (3 each), a u16 as the exe passes it
std::vector<FacePlane> distinctFacePlanes(const Vec3* points, const HullTriangle* triangles, u16 indexCount);

// The box round a run of points as the hull's code walks it (quickhull's bounds 0x8F42F0, the
// shape's box in 0x8F5D10): from the first point, a later one lowers a minimum unless
// v − min ≥ 0 and raises a maximum when v − max ≥ 0 (the comparisons on the differences, so a NaN
// lowers a minimum and never raises a maximum).
inline void pointBox(const Vec3* p, u32 count, Vec3& min, Vec3& max) {
    min = max = p[0];
    for (u32 i = 1; i < count; i++) {
        const Vec3 v = p[i];
        if (!(v.x - min.x >= 0.0f)) min.x = v.x;
        if (!(v.y - min.y >= 0.0f)) min.y = v.y;
        if (!(v.z - min.z >= 0.0f)) min.z = v.z;
        if (v.x - max.x >= 0.0f) max.x = v.x;
        if (v.y - max.y >= 0.0f) max.y = v.y;
        if (v.z - max.z >= 0.0f) max.z = v.z;
    }
}

// A hull's support map (the hull's +0x8C..+0xA4; docs/formats/motion_library.md 8.1): the unit
// directions' cube cut into resolution³ cells, each holding the vertices that can be the furthest
// along a direction in it. 0x8FA840(resolution) builds it from each vertex's fan of outward
// triangle normals (its Gauss map patch); the hull's support point, vt+0x24 0x8F66B0 (and
// vt+0x20 0x8F66F0, the same with w cleared, which MPR 0x91ACF0 calls), is the furthest of its
// cell's vertices (0x8F6720).
class SupportMap {
public:
    // 0x8FA840(1), as 0x881980 (its one caller) builds it: one cell. `average` is the vertices'
    // (0x8F87B0), which the triangle normals are turned away from.
    void build(const Vec3* points, u16 count, const HullTriangle* triangles, u32 triangleCount, Vec3 average);

    // 0x8F6720: the index of the vertex furthest along `direction` (the first of equals in its
    // cell's list); over all `count` points from the first when there are no cells
    u32 support(const Vec3* points, u32 count, Vec3 direction) const;

    std::vector<u32> cells;  // +0x8C: per cell, bit 0 clear: the vertex (×2); set: its list's start (×2)
    std::vector<u32> lists;  // +0x94: the lists' entries, the vertex ×2, bit 0 on the last of a list
    i32 last = 0;            // +0x9C: resolution − 1
    i32 resolution = 0;      // +0xA0
    f32 half = 0.0f;         // +0xA4: resolution / 2
};

// A hull's geometric properties from its vertices and triangles, as 0x8FA840 computes them right
// after the shape is made (docs/formats/motion_library.md 8.1).
// 0x8F87B0 (+0xF0): the vertices' average (summed in order, times 1/count)
Vec3 vertexAverage(const Vec3* points, u16 count);

// 0x8F8970 (+0x70): the largest distance between two vertices (vt+0x3C / +0x40 / +0x44 read it)
f32 vertexDiameter(const Vec3* points, u16 count);

// 0x8F8C30: the volume (+0x28, vt+0x30), the centre of mass (+0x2C, vt+0x34) and the inertia of
// the volume at unit density about it (+0x40 / +0x50 / +0x60, vt+0x38), by the divergence
// theorem over the triangles (each one's normal turned away from `average`)
struct HullMass {
    f32 volume = 0.0f;
    Vec3 centre;
    Matrix3 inertia;
};

HullMass hullMass(const Vec3* points, const HullTriangle* triangles, u32 triangleCount, Vec3 average);

}  // namespace LyN::MotionLibrary
