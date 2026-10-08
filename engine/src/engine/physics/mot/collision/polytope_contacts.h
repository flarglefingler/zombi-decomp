#pragma once

#include "mot/collision/contact.h"
#include "mot/collision/polytope.h"
#include "mot/collision/polytope_sat.h"
#include "mot/v4.h"

// The contacts of two convex polytopes from their separating axis (docs/formats/motion_library.md
// 8.4): a face's (its plane, the other's most opposed face clipped by its side planes, the points
// below it), or an edge pair's (their closest points).
namespace mot {

// A clip plane: the inside is n·p ≤ d
struct ClipPlane {
    Vec3 n;
    f32 d = 0;
};

// 0x8934F0: the side planes of `a`'s face `face` in the world (frame `fa`): each of its edges
// (from its last point to its first, then in order) × the face's normal, normalised; returns their
// count (the face's point count)
u32 polytopeSidePlanes(ClipPlane* out, const Frame& fa, const Polytope& a, u32 face);

// 0x893B30: by the axis' type: 0 A's face (0x894190), 1 B's (the same with A and B exchanged and
// the contacts turned back), 2 the edge pair (0x893BC0); none when separated. `reduce` (the pair's
// +0x88 switch) keeps four of a face's points. Up to `max` contacts; returns their count.
u32 polytopeContacts(Contact* out, u32 max, const Frame& frameA, const Polytope& a, const Frame& frameB,
                     const Polytope& b, const SatResult& axis, bool reduce);

}  // namespace mot
