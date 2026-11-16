#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x92D0E0 -> 0x92CD00: a box (shape A) against a convex hull (shape B): the box's polytope built on
// the stack (as 0x8B8830's), the hull's at its +0xB0, the pair's frames with their w lanes masked;
// the separating axis (0x8B86B0, the edge pairs with the pair's +0x89 switch) and the contacts
// (0x893B30, four of a face's kept with +0x88). The hull–box pair (vtable 0xCB3308) is the same
// through the swap (0x903CF0). Up to `max` contacts; returns their count.
namespace LyN::MotionLibrary {

u32 collideBoxHull(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
