#pragma once

#include "MotionLibrary/Collision/polytope.h"
#include "MotionLibrary/v4.h"

// The separating-axis test of two convex polytopes in their frames (docs/formats/motion_library.md
// 8.4): A's faces, B's faces, then (with the edge switch) the pairs of edges whose arcs cross on
// the Gauss map, the best of them chosen with a bias toward faces.
namespace LyN::MotionLibrary {

// 0x8CC1F0: A's faces against B: for each face of A (its plane into the world by A's frame), B's
// point furthest along the face's inverted normal (in B's frame, the first of equals), its
// separation from the plane; the first positive one ends the search; else the largest
struct FaceQuery {
    f32 separation = -3.4028235e38f;
    i32 face = -1;
};

FaceQuery queryFaces(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b);

// 0x8CBC80: the pairs of edges (in B's frame: A's frame through B's inverse, 0x8DF2E0, 0x88C560)
// whose arcs on the Gauss map cross (both tests above 1e−6 in magnitude), their axis (the edges'
// cross product, normalised, out of A by A's two faces' normals; none below 0.001 long) and the
// separation along it; the largest negative one
struct EdgeQuery {
    f32 separation = -3.4028235e38f;
    i32 edgeA = -1, edgeB = -1;
};

EdgeQuery queryEdges(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b);

// 0x8B86B0: the axis: 3 separated (A's face, or B's when A's isn't), 2 an edge pair (with the
// edge switch, when the edges' separation beats both faces' × 0.98 + 0.01), 0 A's face (when it
// beats B's × 0.98 + 0.01), 1 B's face
struct SatResult {
    i32 type = 0;
    i32 a = -1;  // A's face (types 0, 3) or edge (2)
    i32 b = -1;  // B's face (types 1, 3) or edge (2)
    f32 separation = 0;
};

SatResult querySat(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b, bool edges);

}  // namespace LyN::MotionLibrary
