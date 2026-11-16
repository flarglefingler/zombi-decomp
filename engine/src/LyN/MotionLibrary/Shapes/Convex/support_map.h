#pragma once

#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"
#include "MotionLibrary/Shapes/Convex/Quickhull.h"

// A hull's support map (the hull's +0x8C..+0xA4; docs/formats/motion_library.md 8.1): the unit
// directions' cube cut into resolution³ cells, each holding the vertices that can be the furthest
// along a direction in it. 0x8FA840(resolution) builds it from each vertex's fan of outward
// triangle normals (its Gauss map patch); the hull's support point, vt+0x24 0x8F66B0 (and
// vt+0x20 0x8F66F0, the same with w cleared, which MPR 0x91ACF0 calls), is the furthest of its
// cell's vertices (0x8F6720).
namespace LyN::MotionLibrary {

class SupportMap {
public:
    // 0x8FA840(1), as 0x881980 (its one caller) builds it: one cell. `average` is the vertices'
    // (0x8F87B0), which the triangle normals are turned away from.
    void build(const Vec3* points, u16 count, const HullTriangle* triangles, u32 triangleCount, Vec3 average);

    // 0x8F6720: the index of the vertex furthest along `direction` (the first of equals in its
    // cell's list); over all `count` points from the first when there are no cells
    u32 support(const Vec3* points, u32 count, Vec3 direction) const;

    std::vector<u32> cells;  // +0x8C: per cell, bit 0 clear: the vertex (×2); set: its list's start (×2)
    std::vector<u32> lists;  // +0x94: the lists' entries, the vertex ×2, bit 0 on the last of a list
    i32 last = 0;            // +0x9C: resolution − 1
    i32 resolution = 0;      // +0xA0
    f32 half = 0.0f;         // +0xA4: resolution / 2
};

}  // namespace LyN::MotionLibrary
