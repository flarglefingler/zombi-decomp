#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x92F340 -> 0x92F250: two convex hulls (their polytopes at their +0xB0), the pair's frames with
// their w lanes masked: the separating axis (0x8B86B0, the edge pairs with the pair's +0x89 switch)
// and the contacts (0x893B30, four of a face's kept with +0x88). Up to `max` contacts; returns their
// count.
namespace LyN::MotionLibrary {

u32 collideHullHull(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
