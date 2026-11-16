#pragma once

#include "MotionLibrary/Collision/gjk.h"

// 0x899D40: the distance between a box (A) and a segment (B) by GJK (gjk.h), the supports inlined:
// the box's corner by the signs of the direction in its frame, the segment's end further along.
// The box is its frame and half extents (the support object 0x8CEF10 builds: the frame's 0x40
// bytes, then the half extents), the segment its two ends in the world. The result's onA is the
// box's point, onB the segment's.
namespace LyN::MotionLibrary {

GjkResult gjkBoxSegment(const Frame& boxFrame, V4 halfExtents, const V4 segment[2], i32 maxIterations);

}  // namespace LyN::MotionLibrary
