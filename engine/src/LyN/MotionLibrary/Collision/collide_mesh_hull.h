#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x923B10: a triangle mesh (shape A) against a convex hull (shape B), as the box's routine
// (0x91D4D0): the hull's frame in the mesh's, its box (0x8F6450) divided by the mesh's scale
// queried in the mesh's tree; each triangle met (its points scaled, through the mesh's frame into
// the world) against the hull's polytope (0x922790, from the hull, with the pair's +0x88 and +0x89
// switches), the contacts turned to go from the mesh (the points exchanged, the normal negated)
// with the key triangle << 16 | its patch; then the patch filter. Unlike the box's, it reads the
// triangle's points at 3 × its index in 32 bits. The hull–mesh pair (vtable 0xCB3330) is the same
// through the swap (0x904970). Up to `max` contacts; returns their count.
namespace LyN::MotionLibrary {

u32 collideMeshHull(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
