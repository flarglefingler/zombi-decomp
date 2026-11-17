#pragma once

#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Collision/Polytope.h"
#include "MotionLibrary/Math.h"

// PolytopeContacts (header): the contacts of convex polytopes, found from a separating axis.
//   - polytopeContacts / polytopeSidePlanes: two polytopes (a box, a hull, a triangle) against each other: a face's
//     contacts (the reference face's plane, the other's incident face clipped by its side planes) or an edge pair's.
//   - SegmentPoint / clipSegment / clipSegmentByPlanes: a capsule's core segment clipped by planes, each point
//     carrying the feature id it was cut from.
//   - SegmentAxis / segmentAxis / segmentFaceContacts / segmentEdgeContact: a polytope against a capsule's core
//     segment: the separating axis and the contacts it gives.
// Was: polytope_contacts.h (the two-polytope contacts), polytope_segment.h (SegmentPoint, SegmentAxis and the
// segment routines).
// Specified by docs/formats/motion_library.md 8.4 (and known-bugs.md #99, #100 for the box and hull against a
// capsule).

namespace LyN::MotionLibrary {

// The feature ids the segment routines tag the segment's two ends with (the face in the low bits)
constexpr u32 kSegmentFirstEndFeature = 0x80000000u;   // the segment's first end: 0x80000000 | the face
constexpr u32 kSegmentSecondEndFeature = 0x81000000u;  // the segment's second end: 0x81000000 | the face
constexpr u32 kFeatureFaceMask = 0xFFF;                // the face index's low 12 bits in a feature id

// The contacts of two convex polytopes from their separating axis (docs/formats/motion_library.md
// 8.4): a face's (its plane, the other's most opposed face clipped by its side planes, the points
// below it), or an edge pair's (their closest points).
// 0x8934F0: the side planes of `a`'s face `face` in the world (frame `fa`): each of its edges
// (from its last point to its first, then in order) × the face's normal, normalised; returns their
// count (the face's point count)
u32 polytopeSidePlanes(ClipPlane* planes, const Frame& frameA, const Polytope& polytopeA, u32 face);

// 0x893B30: by the axis' type: 0 A's face (0x894190), 1 B's (the same with A and B exchanged and
// the contacts turned back), 2 the edge pair (0x893BC0); none when separated. `reduce` (the pair's
// +0x88 switch) keeps four of a face's points. Up to `maxContacts` contacts; returns their count.
u32 polytopeContacts(Contact* out, u32 maxContacts, const Frame& frameA, const Polytope& polytopeA, const Frame& frameB,
                     const Polytope& polytopeB, const SatResult& axis, bool reduce);

// A convex polytope (a box's, 0x92A530, or a hull's, 0x92E840) against a capsule's core segment
// when they touch or cross (docs/formats/motion_library.md 8.4): the separating axis among the
// polytope's faces and its edges against the segment, and a face's or an edge's contacts. The
// polytope is in its frame `frame`, the segment's ends in the world, `radius` the capsule's (splat).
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
u32 clipSegment(SegmentPoint clipped[2], const SegmentPoint segment[2], V4 planeNormal, f32 planeDistance);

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

SegmentAxis segmentAxis(const Frame& frame, const Polytope& polytope, V4 segmentStart, V4 segmentEnd);

// 0x92C0D0: the face's contacts (with the segment clipped by its side planes)
u32 segmentFaceContacts(Contact* out, const Frame& frame, const Polytope& polytope, const V4 segment[2], V4 radius,
                        u32 face, bool swapped);

// 0x92BB30: the edge's contact (the closest points of the edge and the segment)
u32 segmentEdgeContact(Contact* out, const Frame& frame, const Polytope& polytope, const V4 segment[2], V4 radius,
                       u32 edgeIndex, bool swapped);

}  // namespace LyN::MotionLibrary
