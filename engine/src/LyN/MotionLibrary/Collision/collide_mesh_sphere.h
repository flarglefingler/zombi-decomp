#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x91B920: a triangle mesh (shape A) against a sphere (shape B): the sphere brought into the
// mesh's frame (B composed with A's inverse, 0x8E1E30), its box divided by the mesh's scale queried
// in the mesh's tree, each triangle met (its points scaled) tested by 0x8BA0B0 with the key
// triangle << 16 | its patch, then the patch filter. Up to `max` contacts; returns their count.
namespace LyN::MotionLibrary {

u32 collideMeshSphere(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
