#pragma once

#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Collision/Polytope.h"

// CollideTriangle (header): one triangle of a mesh against a box, a capsule, a hull or a sphere (the leaves of the
// mesh-against-shape collisions, each returning the contacts it found), and the point of a triangle nearest to a
// given point. CapsuleSegment is the capsule's core segment as the capsule routine takes it.
// Was: collide_triangle_box.h (collideTriangleBox), collide_triangle_capsule.h (CapsuleSegment,
// collideTriangleCapsule), collide_triangle_hull.h (collideTriangleHull), collide_triangle_sphere.h
// (collideTriangleSphere), closest_point_triangle.h (closestPointOnTriangle).
// Specified by docs/formats/motion_library.md 8.4 (the polytope routines, the hull-triangle and capsule-triangle
// entries).

namespace LyN::MotionLibrary {

// 0x8B8830: a box (at `boxFrame`) against a triangle (its points in the world): both as polytopes (the
// box's eight points, six faces and twelve edges; the triangle's three points, its two faces, n and
// −n, and three edges, in the identity frame), the separating axis (0x8B86B0, the edges with
// `edges`) and its contacts (0x893B30, four of a face's kept with `reduce`), from the box to the
// triangle. Up to `maxContacts` contacts; returns their count.
u32 collideTriangleBox(const ShapeBox& box, const Frame& boxFrame, Vec3 vertexA, Vec3 vertexB, Vec3 vertexC,
                       Contact* contacts, u32 maxContacts, bool reduce, bool edges);

// A capsule's core segment in the mesh's frame
struct CapsuleSegment {
    V4 p0, p1;  // the ends
    V4 d;       // p1 − p0
};

// 0x8B8E20: a capsule (its segment p0..p1 in the mesh's frame, d = p1 − p0, its half length and
// radius) against one triangle of a mesh. The triangle's normal is (b − a) × (c − b); the segment's
// ends are measured against its plane:
// - both on one side (0x8B9630): each end whose projection falls inside the triangle (within 1e−5
//   of its edges) gives a contact from its projection; when an end falls outside, the segment's
//   closest points to the nearest edge (or the two nearest when both ends do) give the others;
// - crossing the plane (0x8B9000): one contact, from the closest points of the segment and the
//   triangle's edges, or, when the segment pierces the triangle (0x8D9BF0), from the end nearest
//   the plane to its projection.
// The contacts (feature id 0) go to `contacts`, at most `maxContacts`; returns their count.
u32 collideTriangleCapsule(const CapsuleSegment& segment, f32 halfLength, f32 radius, V4 vertexA, V4 vertexB,
                           V4 vertexC, const Frame& mesh, Contact* contacts, u32 maxContacts, u32 key);

// 0x922790: a hull's polytope (the shape's +0xB0, at `hullFrame`) against a triangle (its points in the
// world), from the hull to the triangle. The triangle's polytope as the box's routine (0x8B8830)
// makes it; the separating axis (0x922610: the faces' queries 0x9233D0, A's beating B's × 0.98 +
// 0.01) and the face clipping (0x921940 -> 0x922270 with 0x9217F0, 0x9215A0, then 0x90F920,
// 0x90FC70, four kept with `reduce`) are the polytope pairs' algorithm compiled in scalar code: the
// same sums, except that a point goes into the world as ((r0·x + r1·y) + r2·z) + T. Up to
// `maxContacts` contacts; returns their count.
//
// [I] The edge pairs (0x922A80, 0x9219D0, with `edges`, the pair's +0x89 switch) aren't
// transcribed: the switch comes from a body's .mtn flag 0x1000, which no .mtn in the data sets.
u32 collideTriangleHull(const Polytope& hull, const Frame& hullFrame, Vec3 vertexA, Vec3 vertexB, Vec3 vertexC,
                        Contact* contacts, u32 maxContacts, bool reduce, bool edges);

// 0x8BA0B0: a sphere (its centre in the mesh's frame, its radius) against one triangle of a mesh.
// At most one contact: from the triangle's nearest point to the centre (the triangle's normal
// (b − c) × (c − a) when the centre lies on it), when that distance is at most the radius; the
// points and normal turned into the world by `mesh` (the mesh's frame), feature id 0.
u32 collideTriangleSphere(V4 centre, f32 radius, V4 vertexA, V4 vertexB, V4 vertexC, const Frame& mesh, u32 key,
                          Contact& contact);

// 0x8CB7D0: the point of the triangle (a, b, c) nearest to p, by its Voronoi regions (the vertices,
// then the edges ab, bc and ca, then the face by barycentric weights), in the packed operation
// order of the exe.
V4 closestPointOnTriangle(V4 point, V4 vertexA, V4 vertexB, V4 vertexC);

}  // namespace LyN::MotionLibrary
