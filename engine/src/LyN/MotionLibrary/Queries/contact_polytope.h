#pragma once

#include <vector>

#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Queries/contact_shapes.h"
#include "MotionLibrary/Math.h"

// The contact queries' polytope routines (docs/formats/motion_library.md 7.1): a face of a convex
// polytope (a box's, a hull's, a triangle's) as a plane (n.xyz, d in w: points above it have
// n·p − d > 0) and the planes of its sides (outward, a point inside the face's outline is below them
// all), against a sphere or a capsule's axis.
namespace LyN::MotionLibrary {

// 0x8D0970: the face of a box (half extents `he`) a point is nearest to among the slabs it is
// outside of (the least excess |p| − he above 0; the x axis when it is inside all three, then the
// first of equals) and its four side planes (the other two axes, + then −, d = Σ he·dir², the sum
// (y + x) + z); `normal` is the face's axis turned to the point's side (each lane by the sign of
// p·axis, so a lane of 0 gives −0)
struct BoxFace {
    V4 normal;
    V4 sides[4];
    u32 count = 0;
};

BoxFace boxFace(V4 p, V4 he);

// A face plane from a unit normal and its offset on the box: Σ he·n², the products (n·he)·n summed
// z + (x + y) (0x8BA990, 0x8BAB70, 0x8BA730)
V4 boxFacePlane(V4 normal, V4 he);

// 0x894450: a sphere (its centre in the face's frame, the radius) swept along the cast's direction:
// the time t at which the ray from the centre meets the face plane, (d − p·n) / (dir·n) (no contact
// when the ray is parallel, |dir·n| ≤ 1e−5, when t is under the radius or past the cast's length,
// or when the point p + dir·t is above any side plane). The contact: the normal the direction, the
// separation t − radius, the sphere's point p + dir·radius at +0x10 and the face's p + dir·t at
// +0x20. Appends to `out`
void sphereAgainstFace(const CastMotion& motion, V4 centre, const V4* sides, u32 count, V4 face, f32 radius,
                       std::vector<Contact>& out);

// 0x894950 with 0x8E0DA0: the capsule's axis p0–p1 clipped by the side planes (the points inside
// kept, a crossing point replacing the one outside), and, when both ends are left, a contact for each
// end above the face plane by more than the radius: the normal −n, the separation s − radius (s the
// end's height above the face), the end's surface point p − n·radius at +0x10 and its foot on the
// face p − n·s at +0x20. Returns whether a contact was added
bool segmentAgainstFace(const CastMotion& motion, V4 p0, V4 p1, const V4* sides, u32 count, V4 face, f32 radius,
                        std::vector<Contact>& out);

}  // namespace LyN::MotionLibrary
