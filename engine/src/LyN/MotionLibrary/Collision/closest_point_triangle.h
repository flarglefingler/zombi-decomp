#pragma once

#include "MotionLibrary/v4.h"

// 0x8CB7D0: the point of the triangle (a, b, c) nearest to p, by its Voronoi regions (the vertices,
// then the edges ab, bc and ca, then the face by barycentric weights), in the packed operation
// order of the exe.
namespace LyN::MotionLibrary {

V4 closestPointOnTriangle(V4 p, V4 a, V4 b, V4 c);

}  // namespace LyN::MotionLibrary
