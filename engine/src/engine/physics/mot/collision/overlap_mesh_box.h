#pragma once

#include "mot/collision/collision_pair.h"

// 0x91EE90: whether a triangle mesh (the pair's A) overlaps a box (its B), the pair routine a
// box query reaches for a mesh in its candidates' shapes (the box-mesh pair's vt+8, 0x908860,
// swaps the pair into it; docs/formats/motion_library.md 9.3). The box in the mesh's frame (the
// box's frame composed with the inverse of the mesh's, 0x8E1E30, 0x88C560) gives its box, divided
// by the mesh's scale, which the mesh's tree is asked for the triangles under (0x886F40); each
// triangle that passes the query's material masks (a mesh with per-triangle materials only: the
// material's queriesFlags share a bit with `materialAny` and hold all of `materialAll`) has its
// points scaled, taken into the world (the mesh's frame), relative to the box's centre and into
// the box's frame, and 0x8CD280 (overlap_triangle_box.h) tests it. The first triangle that
// overlaps ends the test.
//
// [I] The tree isn't built (docs/deviations.md T52): every triangle is asked, in index order, and
// 0x886F40's 0x80-entry first pass and the full second pass (the result is the same triangles)
// aren't two calls.
namespace mot {

bool overlapMeshBox(const CollisionPair& pair, u32 materialAny, u32 materialAll);

}  // namespace mot
