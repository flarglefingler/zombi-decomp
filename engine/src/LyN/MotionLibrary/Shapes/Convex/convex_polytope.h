#pragma once

#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/Collision/polytope.h"
#include "MotionLibrary/math.h"
#include "MotionLibrary/Shapes/Convex/Quickhull.h"

// A convex hull's polytope (0x917500, the hull's +0xB0; docs/formats/motion_library.md 8.1): its
// points, its faces (one per triangle, then coplanar neighbours merged into convex polygons), its
// edges and the faces' points, as the library's convex routines read them (MotionLibrary/Collision/
// polytope.h). The exe keeps it in one block (the 0x18-byte header, then the points, faces, edges
// and indices); the vectors here hold the same arrays, and view() the header.
namespace LyN::MotionLibrary {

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

}  // namespace LyN::MotionLibrary
