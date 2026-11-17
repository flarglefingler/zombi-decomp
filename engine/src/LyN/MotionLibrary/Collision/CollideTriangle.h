#pragma once

#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Collision/Polytope.h"

// CollideTriangle (header): CapsuleSegment.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   collide_triangle_box.h             (no class of its own)
//   collide_triangle_capsule.h         CapsuleSegment
//   collide_triangle_hull.h            (no class of its own)
//   collide_triangle_sphere.h          (no class of its own)
//   closest_point_triangle.h           (no class of its own)

namespace LyN::MotionLibrary {

// 0x8B8830: a box (at `frame`) against a triangle (its points in the world): both as polytopes (the
// box's eight points, six faces and twelve edges; the triangle's three points, its two faces, n and
// −n, and three edges, in the identity frame), the separating axis (0x8B86B0, the edges with
// `edges`) and its contacts (0x893B30, four of a face's kept with `reduce`), from the box to the
// triangle. Up to `max` contacts; returns their count.
u32 collideTriangleBox(const ShapeBox& box, const Frame& frame, Vec3 a, Vec3 b, Vec3 c, Contact* out, u32 max,
                       bool reduce, bool edges);

// 0x8B8E20: a capsule (its segment p0..p1 in the mesh's frame, d = p1 − p0, its half length and
// radius) against one triangle of a mesh. The triangle's normal is (b − a) × (c − b); the segment's
// ends are measured against its plane:
// - both on one side (0x8B9630): each end whose projection falls inside the triangle (within 1e−5
//   of its edges) gives a contact from its projection; when an end falls outside, the segment's
//   closest points to the nearest edge (or the two nearest when both ends do) give the others;
// - crossing the plane (0x8B9000): one contact, from the closest points of the segment and the
//   triangle's edges, or, when the segment pierces the triangle (0x8D9BF0), from the end nearest
//   the plane to its projection.
// The contacts (feature id 0) go to `out`, at most `max`; returns their count.
struct CapsuleSegment {
    V4 p0, p1;  // the ends
    V4 d;       // p1 − p0
};

u32 collideTriangleCapsule(const CapsuleSegment& seg, f32 halfLength, f32 radius, V4 a, V4 b, V4 c, const Frame& mesh,
                           Contact* out, u32 max, u32 key);

// 0x922790: a hull's polytope (the shape's +0xB0, at `frame`) against a triangle (its points in the
// world), from the hull to the triangle. The triangle's polytope as the box's routine (0x8B8830)
// makes it; the separating axis (0x922610: the faces' queries 0x9233D0, A's beating B's × 0.98 +
// 0.01) and the face clipping (0x921940 -> 0x922270 with 0x9217F0, 0x9215A0, then 0x90F920,
// 0x90FC70, four kept with `reduce`) are the polytope pairs' algorithm compiled in scalar code: the
// same sums, except that a point goes into the world as ((r0·x + r1·y) + r2·z) + T. Up to `max`
// contacts; returns their count.
//
// [I] The edge pairs (0x922A80, 0x9219D0, with `edges`, the pair's +0x89 switch) aren't
// transcribed: the switch comes from a body's .mtn flag 0x1000, which no .mtn in the data sets.
u32 collideTriangleHull(const Polytope& hull, const Frame& frame, Vec3 a, Vec3 b, Vec3 c, Contact* out, u32 max,
                        bool reduce, bool edges);

// 0x8BA0B0: a sphere (its centre in the mesh's frame, its radius) against one triangle of a mesh.
// At most one contact: from the triangle's nearest point to the centre (the triangle's normal
// (b − c) × (c − a) when the centre lies on it), when that distance is at most the radius; the
// points and normal turned into the world by `mesh` (the mesh's frame), feature id 0.
u32 collideTriangleSphere(V4 centre, f32 radius, V4 a, V4 b, V4 c, const Frame& mesh, u32 key, Contact& out);

// 0x8CB7D0: the point of the triangle (a, b, c) nearest to p, by its Voronoi regions (the vertices,
// then the edges ab, bc and ca, then the face by barycentric weights), in the packed operation
// order of the exe.
V4 closestPointOnTriangle(V4 p, V4 a, V4 b, V4 c);

}  // namespace LyN::MotionLibrary
