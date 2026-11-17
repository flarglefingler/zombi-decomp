#pragma once

#include <vector>

#include "MotionLibrary/Collision/Narrowphase.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Collision/Polytope.h"

// CollideConvex (header): the narrowphase routines of the convex pairs that have no file of their own: capsule against
// capsule (collideCapsuleCapsule), capsule against convex hull (collideCapsuleHull) and hull against hull
// (collideHullHull), plus the hull face's side planes (hullFaceSidePlanes) the capsule routine and the CCD contact
// queries share. Each routine fills `Contact`s for a `CollisionPair` and returns their count.
// Was: collide_capsule_capsule.h, collide_capsule_hull.h, collide_hull_hull.h.
// Specified in docs/formats/motion_library.md 8.4.

namespace LyN::MotionLibrary {

class ShapeConvex;

// 0x92D100 (from 0x92E3A0, the capsule pair's vt+0xC, which masks the frames' w lanes): two
// capsules, from A to B (docs/formats/motion_library.md 8.4). Everything is done in B's frame
// (0x92E6F0: A's frame relative to it), where B's core segment runs from (0, −hB, 0) to (0, hB, 0)
// and A's is P to P + D; the results are turned back to the world through B's frame.
//
// Nearly parallel axes (|cos| above 0.997): A's segment is clipped by B's two end planes (Y ≥ −hB,
// then Y ≤ hB; a point inside keeps its end tag 0x80000000 / 0x81000000, a crossing the tag of the
// end outside), and when two points are left each is paired with its nearest point on B's segment
// (clamped): a contact for each pair within the radii's sum (the normal the direction between them,
// the separation the distance less the sum), up to two. Otherwise (or with fewer than two points
// left) the closest points of the two segments (Eberly's, as 0x92E0A0 does for the overlap test)
// and one contact when they are within the sum: the normal from A's point to B's (the cross of the
// axes when they coincide, or a vector perpendicular to A's), the separation the distance less the
// sum, the points on the shapes the segment points moved along the normal by the radii. Key
// 0xFFFF0000; the feature id the clipped point's tag (0 for the one contact). The routine doesn't
// read `max`.
u32 collideCapsuleCapsule(const CollisionPair& pair, Contact* out, u32 max);

// 0x92E840 (the capsule–hull entry 0x92F1A0, vtable 0xCB31C8 vt+0xC, which masks the frames' w
// lanes): a capsule (shape A) against a convex hull (shape B), from the capsule to the hull
// (docs/formats/motion_library.md 8.4). The GJK distance between the hull and the capsule's core
// segment (0x8A1220); beyond the radius, nothing; apart, one contact from the closest points or,
// with the normal within 0.997 of the hull's face that faces the capsule, the segment clipped by
// the face's side planes for two; touching or crossing, the hull's polytope against the segment
// (PolytopeContacts.h, the contacts turned). Writes up to two contacts (`max` isn't read); returns
// their count.
u32 collideCapsuleHull(const CollisionPair& pair, Contact* out, u32 max);

// 0x8936C0: the hull's face's side planes in the frame `frame`, from its edges in the edge list's order:
// an edge whose first face is the face runs from its first point to its second, one whose second
// face is runs back; the plane's normal the edge × the face's normal, normalised, its offset taken
// at the edge's first point (the CCD contact queries take them in the hull's own frame)
std::vector<ClipPlane> hullFaceSidePlanes(const ShapeConvex& hull, u32 face, const Frame& frame);

// 0x92F340 -> 0x92F250: two convex hulls (their polytopes at their +0xB0), the pair's frames with
// their w lanes masked: the separating axis (0x8B86B0, the edge pairs with the pair's +0x89 switch)
// and the contacts (0x893B30, four of a face's kept with +0x88). Up to `max` contacts; returns their
// count.
u32 collideHullHull(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
