#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x927D10 (from 0x92A030, the box pair's vt+0xC; the pair's frames as given): two boxes. Their
// faces' separating axes (0x929B00: the face whose separation beats the best so far × 0.98 + its
// half extent × 0.01 wins, A's x, y, z then B's), separated when any is positive; the reference
// face's four side planes and its plane (0x9274E0), the other box's face most opposed to it as
// the incident quad (0x926FE0, feature ids in its points' w), the clip (0x90F920) and the points
// below the plane (0x90FC70, four kept with the pair's +0x88 switch); a contact for each point with
// a negative separation: from A's face, its normal, the point on A the point moved back by the
// separation along it; from B's face, the normal negated and the points exchanged. Feature id the
// point's, key 0xFFFF0000. Up to `max`; returns the count.
//
// [I] The edge pairs (0x9289A0, with the pair's +0x89 switch: one contact, feature 0xFF) aren't
// transcribed: the switch comes from a body's .mtn flag 0x1000, which no .mtn in the data sets
// (zd_physics --motion-check).
namespace LyN::MotionLibrary {

u32 collideBoxBox(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
