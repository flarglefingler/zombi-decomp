#pragma once

#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/Collision/polygon_clip.h"
#include "MotionLibrary/Collision/polytope.h"
#include "MotionLibrary/v4.h"

// A convex polytope (a box's, 0x92A530, or a hull's, 0x92E840) against a capsule's core segment
// when they touch or cross (docs/formats/motion_library.md 8.4): the separating axis among the
// polytope's faces and its edges against the segment, and a face's or an edge's contacts. The
// polytope is in its frame `f`, the segment's ends in the world, `radius` the capsule's (splat).
// `swapped`: the polytope is the pair's B (the hull–capsule routine's), the contacts turned to go
// from the capsule to the polytope.
namespace LyN::MotionLibrary {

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
