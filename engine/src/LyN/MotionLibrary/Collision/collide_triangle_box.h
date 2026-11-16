#pragma once

#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/v4.h"

// 0x8B8830: a box (at `frame`) against a triangle (its points in the world): both as polytopes (the
// box's eight points, six faces and twelve edges; the triangle's three points, its two faces, n and
// −n, and three edges, in the identity frame), the separating axis (0x8B86B0, the edges with
// `edges`) and its contacts (0x893B30, four of a face's kept with `reduce`), from the box to the
// triangle. Up to `max` contacts; returns their count.
namespace LyN::MotionLibrary {

u32 collideTriangleBox(const ShapeBox& box, const Frame& frame, Vec3 a, Vec3 b, Vec3 c, Contact* out, u32 max,
                       bool reduce, bool edges);

}  // namespace LyN::MotionLibrary
