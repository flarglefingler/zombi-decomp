#pragma once

#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"
#include "MotionLibrary/Shapes/Convex/Quickhull.h"

// A hull's distinct face planes (0x8F9300, the hull's +0xA8 with its u16 count at +0xAC;
// docs/formats/motion_library.md 8.1): each triangle's unit normal with its first vertex, unless
// an earlier one's normal matches within 1e−5 per component. The hull's ray casts (vt+0xC
// 0x8F6AE0, vt+0x10 0x8F6960) and point tests (vt+0x28 0x8815C0, vt+0x2C 0x881540) read them.
namespace LyN::MotionLibrary {

struct FacePlane {
    Vec3 normal;  // +0
    Vec3 point;   // +0xC: a point on it
};

// `indexCount` is the triangles' index count (3 each), a u16 as the exe passes it
std::vector<FacePlane> distinctFacePlanes(const Vec3* points, const HullTriangle* triangles, u16 indexCount);

}  // namespace LyN::MotionLibrary
