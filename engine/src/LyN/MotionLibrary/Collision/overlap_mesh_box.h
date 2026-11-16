#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/overlap_mesh_filter.h"

// 0x91EE90: whether a triangle mesh (the pair's A) overlaps a box (its B), the pair routine a
// box query reaches for a mesh in its candidates' shapes (the box-mesh pair's vt+8, 0x908860,
// swaps the pair into it; docs/formats/motion_library.md 9.3). The box in the mesh's frame (the
// box's frame composed with the inverse of the mesh's, 0x8E1E30, 0x88C560) gives its box, divided
// by the mesh's scale, which the mesh's tree is asked for the triangles under (0x886F40); each
// triangle that passes the filter (a mesh with per-triangle materials only) has its
// points scaled, taken into the world (the mesh's frame), relative to the box's centre and into
// the box's frame, and 0x8CD280 (overlap_triangle_box.h) tests it. The first triangle that
// overlaps ends the test.
//
// The tree's walk (MotionLibrary/Shapes/MeshTree.h) gives the triangles in its order; the exe's 0x80-entry
// first pass and its full second pass (when the first fills: the same list, longer) are one call here.
// Whose triangles it tests depends on the pair's entry (overlap_mesh_filter.h): vt+8 0x91EE90, a
// query's, by the query's material masks; vt+4 0x91E730, a zone's, by the materials' groups and
// rules. Checked bit for bit against the exe (tools/motion_mesh_golden.py, regress motion_mesh).
namespace LyN::MotionLibrary {

bool overlapMeshBox(const CollisionPair& pair, const MeshOverlapFilter& filter);

}  // namespace LyN::MotionLibrary
