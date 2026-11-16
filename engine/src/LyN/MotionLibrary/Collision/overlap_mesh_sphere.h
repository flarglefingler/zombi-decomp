#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/overlap_mesh_filter.h"

// 0x91CF20: whether a triangle mesh (the pair's A) overlaps a sphere (its B), the pair routine a
// query reaches for a mesh in its candidates' shapes (the sphere-mesh pair's vt+8, 0xCB30E0; the
// sphere-then-mesh order's wrapper, whose call is at 0x908DC9, copies the pair with the frames and
// shapes exchanged and passes the query's two material masks on; docs/formats/motion_library.md
// 9.3). The sphere in the mesh's frame (the sphere's frame composed with the inverse of the mesh's,
// 0x8E1E30, 0x88C560) gives its box (0x8EF400), divided by the mesh's scale, which the mesh's tree
// is asked for the triangles under (0x886F40); each triangle that passes the filter
// (a mesh with per-triangle materials only) has its points scaled, the point of it nearest the
// sphere's centre found (0x8CB7D0, closest_point_triangle.h), and the pair overlaps when the
// centre's distance to it, squared (y² + x²) + z², is at most the radius squared. The first
// triangle that overlaps ends the test.
//
// The tree's walk (MotionLibrary/Shapes/MeshTree.h) gives the triangles in its order; the exe's 0x80-entry
// first pass and its full second pass (when the first fills: the same list, longer) are one call here.
// Whose triangles it tests depends on the pair's entry (overlap_mesh_filter.h): vt+8 0x91CF20, a
// query's, by the query's material masks; vt+4 0x91C940, a zone's, by the materials' groups and
// rules. Checked bit for bit against the exe (tools/motion_mesh_golden.py, regress motion_mesh).
namespace LyN::MotionLibrary {

bool overlapMeshSphere(const CollisionPair& pair, const MeshOverlapFilter& filter);

}  // namespace LyN::MotionLibrary
