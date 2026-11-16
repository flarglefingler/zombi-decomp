#pragma once

#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"

// Quickhull as MOTION's library builds a convex hull shape's triangles (0x8F5BC0, called by
// 0x881980 for a .mtn hull; docs/formats/motion_library.md 8.1). The points are first mapped into
// their unit box, and every distance (the tolerance's included) is measured there.
namespace LyN::MotionLibrary {

// A hull triangle: its vertices' indices (6 bytes, outward by the right-hand rule)
struct HullTriangle {
    u16 v[3] = {0, 0, 0};
};

// 0x8F5BC0 (its 0x60-byte state 0x8F3E40 / 0x8F3F00, the work 0x8F41B0): the hull of `count`
// points. Returns 0 with the hull's vertices (the points still on it, in their order) and its
// triangles, or −0x5B (fewer than 4 points), −0x5D (a side of the points' box no longer than
// 1e−4, or no fourth point off the first three's plane), −0x5E (the points on a line).
i32 quickHull(const Vec3* points, u32 count, f32 tolerance, std::vector<Vec3>& vertices,
              std::vector<HullTriangle>& triangles);

}  // namespace LyN::MotionLibrary
