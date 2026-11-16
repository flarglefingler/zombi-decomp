#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x926BC0 (the sphere–hull entry 0x926F30, vtable 0xCB3164 vt+0xC, which masks the frames' w
// lanes): a sphere (shape A) against a convex hull (shape B), from the sphere to the hull
// (docs/formats/motion_library.md 8.4). The GJK distance between the hull and the sphere's centre
// (0x89ED50); beyond the radius, nothing; apart, one contact from the closest points; touching,
// one contact on the hull's face the centre is least deep behind. Writes one contact at most
// (`max` isn't read); returns their count.
namespace LyN::MotionLibrary {

u32 collideSphereHull(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
