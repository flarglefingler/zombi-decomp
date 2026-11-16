#pragma once

#include "MotionLibrary/Queries/query_record.h"

// A ray brought near a shape before its cast, so a far origin doesn't cost the cast its precision
// (0x8EF8B0 for the sphere, 0x8EF1D0 for the capsule; docs/formats/motion_library.md 9.3): when the
// origin is at least ten times the shape's `extent` from the shape's centre (the sphere's diameter,
// the capsule's (radius + half length) × 2), the ray starts where it comes within `extent` of the
// centre along its direction (no earlier than its origin) and ends `extent` past it (no later than
// its end); the cast adds the offset back to its hits' distances.
namespace LyN::MotionLibrary {

// `out` the ray to cast, the offset its origin moved along the direction (0 when it didn't)
f32 bringRayNear(const RayDescriptor& ray, f32 extent, RayDescriptor& out);

}  // namespace LyN::MotionLibrary
