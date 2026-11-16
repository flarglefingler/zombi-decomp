#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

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
namespace LyN::MotionLibrary {

u32 collideCapsuleCapsule(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
