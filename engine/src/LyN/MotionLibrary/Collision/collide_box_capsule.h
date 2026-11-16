#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x92A530 (the box–capsule entry 0x92CC50, vtable 0xCB318C vt+0xC, which masks the frames' w
// lanes): a box (shape A) against a capsule (shape B), from the box to the capsule
// (docs/formats/motion_library.md 8.4). The GJK distance between the box and the capsule's core
// segment (0x899D40); apart: one contact from the closest points, or, with the segment nearly
// parallel to the box's face that faces it, the segment clipped by that face's side planes for two;
// touching: the box as a polytope against the segment, a face's or an edge's contacts. Writes up to
// two contacts whatever `max` (the exe ignores it); returns their count.
namespace LyN::MotionLibrary {

u32 collideBoxCapsule(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
