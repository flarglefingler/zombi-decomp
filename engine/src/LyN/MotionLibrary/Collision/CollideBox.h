#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// CollideBox (header): the contact routines of a box (shape A) against another shape, as the narrowphase's pair table
// calls them (the pair's frames as given):
//   - collideBoxBox: two boxes (0x927D10, from 0x92A030).
//   - collideBoxCapsule: a box against a capsule's core segment (0x92A530, through 0x92CC50).
//   - collideBoxHull: a box against a convex hull (0x92CD00, through 0x92D0E0); the hull-box pair uses it swapped.
// Was: collide_box_box.h (collideBoxBox), collide_box_capsule.h (collideBoxCapsule), collide_box_hull.h
// (collideBoxHull).
// Specified by docs/formats/motion_library.md 8.4.

namespace LyN::MotionLibrary {

// 0x927D10 (from 0x92A030, the box pair's vt+0xC; the pair's frames as given): two boxes. Their
// faces' separating axes (0x929B00: the face whose separation beats the best so far × 0.98 + its
// half extent × 0.01 wins, A's x, y, z then B's), separated when any is positive; the reference
// face's four side planes and its plane (0x9274E0), the other box's face most opposed to it as
// the incident quad (0x926FE0, feature ids in its points' w), the clip (0x90F920) and the points
// below the plane (0x90FC70, four kept with the pair's +0x88 switch); a contact for each point with
// a negative separation: from A's face, its normal, the point on A the point moved back by the
// separation along it; from B's face, the normal negated and the points exchanged. Feature id the
// point's, key 0xFFFF0000. Up to `maxContacts`; returns the count.
//
// [I] The edge pairs (0x9289A0, with the pair's +0x89 switch: one contact, feature 0xFF) aren't
// transcribed: the switch comes from a body's .mtn flag 0x1000, which no .mtn in the data sets
// (zd_physics --motion-check).
u32 collideBoxBox(const CollisionPair& pair, Contact* out, u32 maxContacts);

// 0x92A530 (the box–capsule entry 0x92CC50, vtable 0xCB318C vt+0xC, which masks the frames' w
// lanes): a box (shape A) against a capsule (shape B), from the box to the capsule
// (docs/formats/motion_library.md 8.4). The GJK distance between the box and the capsule's core
// segment (0x899D40); apart: one contact from the closest points, or, with the segment nearly
// parallel to the box's face that faces it, the segment clipped by that face's side planes for two;
// touching: the box as a polytope against the segment, a face's or an edge's contacts. Writes up to
// two contacts whatever `maxContacts` (the exe ignores it); returns their count.
u32 collideBoxCapsule(const CollisionPair& pair, Contact* out, u32 maxContacts);

// 0x92D0E0 -> 0x92CD00: a box (shape A) against a convex hull (shape B): the box's polytope built on
// the stack (as 0x8B8830's), the hull's at its +0xB0, the pair's frames with their w lanes masked;
// the separating axis (0x8B86B0, the edge pairs with the pair's +0x89 switch) and the contacts
// (0x893B30, four of a face's kept with +0x88). The hull–box pair (vtable 0xCB3308) is the same
// through the swap (0x903CF0). Up to `maxContacts` contacts; returns their count.
u32 collideBoxHull(const CollisionPair& pair, Contact* out, u32 maxContacts);

}  // namespace LyN::MotionLibrary
