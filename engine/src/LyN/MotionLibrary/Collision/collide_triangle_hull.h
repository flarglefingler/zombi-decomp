#pragma once

#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/Collision/polytope.h"
#include "MotionLibrary/v4.h"

// 0x922790: a hull's polytope (the shape's +0xB0, at `frame`) against a triangle (its points in the
// world), from the hull to the triangle. The triangle's polytope as the box's routine (0x8B8830)
// makes it; the separating axis (0x922610: the faces' queries 0x9233D0, A's beating B's × 0.98 +
// 0.01) and the face clipping (0x921940 -> 0x922270 with 0x9217F0, 0x9215A0, then 0x90F920,
// 0x90FC70, four kept with `reduce`) are the polytope pairs' algorithm compiled in scalar code: the
// same sums, except that a point goes into the world as ((r0·x + r1·y) + r2·z) + T. Up to `max`
// contacts; returns their count.
//
// [I] The edge pairs (0x922A80, 0x9219D0, with `edges`, the pair's +0x89 switch) aren't
// transcribed: the switch comes from a body's .mtn flag 0x1000, which no .mtn in the data sets.
namespace LyN::MotionLibrary {

u32 collideTriangleHull(const Polytope& hull, const Frame& frame, Vec3 a, Vec3 b, Vec3 c, Contact* out, u32 max,
                        bool reduce, bool edges);

}  // namespace LyN::MotionLibrary
