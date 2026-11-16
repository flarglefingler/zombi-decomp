#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x91D4D0: a triangle mesh (shape A) against a box (shape B): the box's frame in the mesh's, its
// box (0x8ED420) divided by the mesh's scale queried in the mesh's tree; each triangle met (its
// points scaled, through the mesh's frame into the world) against the box (0x8B8830, from the box,
// with the pair's +0x88 and +0x89 switches), the contacts turned to go from the mesh (the points
// exchanged, the normal negated) with the key triangle << 16 | its patch; then the patch filter.
// Up to `max` contacts; returns their count.
//
// The triangle's points are read at index (3 × triangle) & 0xFFFF of the mesh's index array: the
// routine keeps the product in 16 bits (MOVZX ECX, AX at 0x91D8EC), so a triangle past 21845
// reads another's points, or two triangles' (docs/known-bugs.md #98).
namespace LyN::MotionLibrary {

u32 collideMeshBox(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
