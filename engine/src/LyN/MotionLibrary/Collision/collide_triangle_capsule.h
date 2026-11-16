#pragma once

#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/v4.h"

// 0x8B8E20: a capsule (its segment p0..p1 in the mesh's frame, d = p1 − p0, its half length and
// radius) against one triangle of a mesh. The triangle's normal is (b − a) × (c − b); the segment's
// ends are measured against its plane:
// - both on one side (0x8B9630): each end whose projection falls inside the triangle (within 1e−5
//   of its edges) gives a contact from its projection; when an end falls outside, the segment's
//   closest points to the nearest edge (or the two nearest when both ends do) give the others;
// - crossing the plane (0x8B9000): one contact, from the closest points of the segment and the
//   triangle's edges, or, when the segment pierces the triangle (0x8D9BF0), from the end nearest
//   the plane to its projection.
// The contacts (feature id 0) go to `out`, at most `max`; returns their count.
namespace LyN::MotionLibrary {

struct CapsuleSegment {
    V4 p0, p1;  // the ends
    V4 d;       // p1 − p0
};

u32 collideTriangleCapsule(const CapsuleSegment& seg, f32 halfLength, f32 radius, V4 a, V4 b, V4 c, const Frame& mesh,
                           Contact* out, u32 max, u32 key);

}  // namespace LyN::MotionLibrary
