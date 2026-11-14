#pragma once

#include "mot/collision/collision_pair.h"

// 0x91CF20: whether a triangle mesh (the pair's A) overlaps a sphere (its B), the pair routine a
// query reaches for a mesh in its candidates' shapes (the sphere-mesh pair's vt+8, 0xCB30E0; the
// sphere-then-mesh order's wrapper, whose call is at 0x908DC9, copies the pair with the frames and
// shapes exchanged and passes the query's two material masks on; docs/formats/motion_library.md
// 9.3). The sphere in the mesh's frame (the sphere's frame composed with the inverse of the mesh's,
// 0x8E1E30, 0x88C560) gives its box (0x8EF400), divided by the mesh's scale, which the mesh's tree
// is asked for the triangles under (0x886F40); each triangle that passes the query's material
// masks (a mesh with per-triangle materials only: the material's queriesFlags share a bit with
// `materialAny` and hold all of `materialAll`) has its points scaled, the point of it nearest the
// sphere's centre found (0x8CB7D0, closest_point_triangle.h), and the pair overlaps when the
// centre's distance to it, squared (y² + x²) + z², is at most the radius squared. The first
// triangle that overlaps ends the test.
//
// [I] The tree isn't built (docs/deviations.md T52): every triangle is asked, in index order, and
// 0x886F40's 0x80-entry first pass and the full second pass (the result is the same triangles)
// aren't two calls.
namespace mot {

bool overlapMeshSphere(const CollisionPair& pair, u32 materialAny, u32 materialAll);

}  // namespace mot
