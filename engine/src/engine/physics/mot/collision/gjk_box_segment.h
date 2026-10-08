#pragma once

#include "core/types.h"
#include "mot/v4.h"

// 0x899D40: the distance between a box and a segment by GJK (docs/formats/motion_library.md 8.4):
// the box's support inlined (its corner by the signs of the direction in its frame), the segment's
// (the end further along), a simplex of up to four points solved by Voronoi regions (the newest
// point's regions only), a cache of the support features seen, at most `maxIterations` steps.
// The box is its frame and half extents (the support object 0x8CEF10 builds: the frame's 0x40
// bytes, then the half extents), the segment its two ends in the world.
namespace mot {

struct GjkBoxSegmentResult {
    V4 distance;   // +0: splat
    V4 onBox;      // +0x10: the closest point on the box
    V4 onSegment;  // +0x20: and on the segment (the same point when they overlap)
};

GjkBoxSegmentResult gjkBoxSegment(const Frame& boxFrame, V4 halfExtents, const V4 segment[2], i32 maxIterations);

}  // namespace mot
