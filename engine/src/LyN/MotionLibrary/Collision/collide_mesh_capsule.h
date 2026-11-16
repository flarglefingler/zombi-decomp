#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x91F5C0: a triangle mesh (shape A) against a capsule (shape B): the capsule's segment in the
// mesh's frame (its ends ∓ the half length along its local Y), its box (0x8EE4A0) divided by the
// mesh's scale queried in the mesh's tree, each triangle met (its points scaled) tested by
// 0x8B8E20 with the key triangle << 16 | its patch, then the patch filter. Up to `max` contacts;
// returns their count.
namespace LyN::MotionLibrary {

u32 collideMeshCapsule(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
