#pragma once

#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/Collision/Polytope.h"
#include "MotionLibrary/Math.h"

// PolytopeContacts (header): SegmentPoint, SegmentAxis.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   polytope_contacts.h                (no class of its own)
//   polytope_segment.h                 SegmentPoint, SegmentAxis

namespace LyN::MotionLibrary {

// The contacts of two convex polytopes from their separating axis (docs/formats/motion_library.md
// 8.4): a face's (its plane, the other's most opposed face clipped by its side planes, the points
// below it), or an edge pair's (their closest points).
// 0x8934F0: the side planes of `a`'s face `face` in the world (frame `fa`): each of its edges
// (from its last point to its first, then in order) × the face's normal, normalised; returns their
// count (the face's point count)
u32 polytopeSidePlanes(ClipPlane* out, const Frame& fa, const Polytope& a, u32 face);

// 0x893B30: by the axis' type: 0 A's face (0x894190), 1 B's (the same with A and B exchanged and
// the contacts turned back), 2 the edge pair (0x893BC0); none when separated. `reduce` (the pair's
// +0x88 switch) keeps four of a face's points. Up to `max` contacts; returns their count.
u32 polytopeContacts(Contact* out, u32 max, const Frame& frameA, const Polytope& a, const Frame& frameB,
                     const Polytope& b, const SatResult& axis, bool reduce);

// A convex polytope (a box's, 0x92A530, or a hull's, 0x92E840) against a capsule's core segment
// when they touch or cross (docs/formats/motion_library.md 8.4): the separating axis among the
// polytope's faces and its edges against the segment, and a face's or an edge's contacts. The
// polytope is in its frame `f`, the segment's ends in the world, `radius` the capsule's (splat).
// `swapped`: the polytope is the pair's B (the hull–capsule routine's), the contacts turned to go
// from the capsule to the polytope.
// A point of the clipped segment: its position (w cleared) and the feature id its w lane carries
// (0x80000000 | the face for the segment's first end, 0x81000000 | the face for its second)
struct SegmentPoint {
    V4 p;
    u32 feature = 0;
};

// The segment's two points against a plane (inside: n·p ≤ d), as 0x92A530 inlines it four times
// (0x92A7F8, 0x92AA09, 0x92ACB6, 0x92AF2D, the last with 0x8CB110's distances) and 0x92C0D0 and
// 0x92E840 loop it (0x92C2D8, 0x92EC28): each point inside kept in order, then, when they're
// strictly on either side, the crossing p0 + (p1 − p0)·d0 / (d0 − d1) with the feature id of the
// point outside; returns the count (0 to 2)
u32 clipSegment(SegmentPoint out[2], const SegmentPoint in[2], V4 n, f32 d);

// The segment's points clipped by each plane in turn (0x92C0D0's and 0x92E840's loops): two
// points through clipSegment, a single one kept when its distance isn't positive; `points` holds
// the result. Returns the count.
u32 clipSegmentByPlanes(SegmentPoint points[2], const ClipPlane* planes, u32 planeCount);

// 0x92C5D0: the face's axis when it's positive (0x92CAB0); else the edge's (0x92C770) when it's
// positive or beats the face's × 0.98 + 0.01. Type 0 a face (a), 2 an edge (a; b the segment's,
// always 0)
struct SegmentAxis {
    i32 type = 0;
    i32 a = -1, b = -1;
    f32 separation = 0;
};

SegmentAxis segmentAxis(const Frame& f, const Polytope& poly, V4 p0, V4 p1);

// 0x92C0D0: the face's contacts (with the segment clipped by its side planes)
u32 segmentFaceContacts(Contact* out, const Frame& f, const Polytope& poly, const V4 seg[2], V4 radius, u32 face,
                        bool swapped);

// 0x92BB30: the edge's contact (the closest points of the edge and the segment)
u32 segmentEdgeContact(Contact* out, const Frame& f, const Polytope& poly, const V4 seg[2], V4 radius, u32 edge,
                       bool swapped);

}  // namespace LyN::MotionLibrary
