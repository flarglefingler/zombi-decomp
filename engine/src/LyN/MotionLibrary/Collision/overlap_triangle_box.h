#pragma once

#include "MotionLibrary/Math.h"

// 0x8CD280: whether a triangle overlaps a box, the separating-axis test the library's mesh-against-
// box overlap (0x91EE90, MotionLibrary/Collision/overlap_mesh_box.h) runs on each triangle it keeps
// (docs/formats/motion_library.md 8.5). The points are in the box's frame, the box centred on the
// origin with half extents `half`. In the exe's order: the three edges against the X axis (the
// first with the triangle's first and last point only: its first edge is perpendicular to the axis),
// the Y axis, the Z axis (the box's axes crossed with the edges, 0x8D0B10), the box's own three
// axes (the triangle's extent in each against the half extent), then the triangle's plane (the
// distance of its first point from the origin against the box's reach along the normal). Every
// comparison is strict where a separation is declared (a touching triangle overlaps).
namespace LyN::MotionLibrary {

bool overlapTriangleBox(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 half);

}  // namespace LyN::MotionLibrary
