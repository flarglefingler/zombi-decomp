#pragma once

#include "mot/collision/collision_pair.h"
#include "mot/collision/contact.h"

// 0x92E840 (the capsule–hull entry 0x92F1A0, vtable 0xCB31C8 vt+0xC, which masks the frames' w
// lanes): a capsule (shape A) against a convex hull (shape B), from the capsule to the hull
// (docs/formats/motion_library.md 8.4). The GJK distance between the hull and the capsule's core
// segment (0x8A1220); beyond the radius, nothing; apart, one contact from the closest points or,
// with the normal within 0.997 of the hull's face that faces the capsule, the segment clipped by
// the face's side planes for two; touching or crossing, the hull's polytope against the segment
// (polytope_segment.h, the contacts turned). Writes up to two contacts (`max` isn't read); returns
// their count.
namespace mot {

u32 collideCapsuleHull(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace mot
