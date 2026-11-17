#pragma once

#include <vector>

#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Queries/contact_shapes.h"
#include "MotionLibrary/Math.h"

// The CCD pass' box cast against a polytope face (docs/formats/motion_library.md 7.1): the box in the
// target's frame as the five vectors 0x8DEE60 hands to 0x8C6A00 (its axes, its centre and its half
// extents, the w lanes cleared), against a face as a plane and its side planes (contact_polytope.h).
// Unlike the sphere's and the capsule's it doesn't read the cast's direction: the contacts are the
// box's six silhouette edges seen along the face's normal, clipped to the face and measured above it.
namespace LyN::MotionLibrary {

struct BoxCast {
    V4 x, y, z;       // the axes (rows of the box's frame in the target's)
    V4 centre;        // +0x30 of the five vectors
    V4 halfExtents;
};

struct BoxEdge {
    V4 p0, p1;
};

// 0x8BA300: the box's corners (the signs of the table 0xD25180 ... 0xCB2860 times the half extents,
// through the axes, plus the centre), the two furthest along `n` (the strictly greater first: the
// first of equals), and the edges of the table 0xCB2750 that touch neither of them, in the table's
// order. Returns their number (at most 12)
u32 silhouetteEdges(const BoxCast& box, V4 n, BoxEdge out[12]);

// 0x894640: each silhouette edge along `n` clipped by the side planes (as the capsule's axis is,
// contact_polytope.h) and, with both ends left, measured above the face plane (0x8E0DA0, radius
// `radius`); stops at the record's limit. Appends to `out`; returns its size (the count a caller
// compared with the size before)
size_t boxAgainstFace(const CastMotion& motion, const BoxCast& box, V4 normal, const V4* sides, u32 count, V4 plane,
                      f32 radius, std::vector<Contact>& out);

}  // namespace LyN::MotionLibrary
