#pragma once

#include "MotionLibrary/Collision/gjk.h"

// The GJK distance (gjk.h) between a convex hull (A, its frame in the world) and a point or a
// segment (B, in the world): the hull's support point through its support map (0x8F6920 ->
// 0x8F6720, the direction turned into the hull's frame; its feature the vertex's index), starting
// from its first vertex; the point's the point (feature 0); the segment's its end further along
// (its second when (p1 − p0)·d > 0), starting from its first. The result's onA is the hull's point.
namespace LyN::MotionLibrary {

class ShapeConvex;

// 0x89ED50 (the sphere–hull routine's)
GjkResult gjkHullPoint(const Frame& hullFrame, const ShapeConvex& hull, V4 point, i32 maxIterations);

// 0x8A1220 (the capsule–hull routine's)
GjkResult gjkHullSegment(const Frame& hullFrame, const ShapeConvex& hull, const V4 segment[2], i32 maxIterations);

}  // namespace LyN::MotionLibrary
