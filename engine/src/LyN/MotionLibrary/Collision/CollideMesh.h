#pragma once

#include "MotionLibrary/Collision/Narrowphase.h"
#include "MotionLibrary/Collision/Contacts.h"

// CollideMesh (header): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   collide_mesh_box.h                 (no class of its own)
//   collide_mesh_capsule.h             (no class of its own)
//   collide_mesh_hull.h                (no class of its own)
//   collide_mesh_sphere.h              (no class of its own)
//   mesh_patch_filter.h                (no class of its own)

namespace LyN::MotionLibrary {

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
u32 collideMeshBox(const CollisionPair& pair, Contact* out, u32 max);

// 0x91F5C0: a triangle mesh (shape A) against a capsule (shape B): the capsule's segment in the
// mesh's frame (its ends ∓ the half length along its local Y), its box (0x8EE4A0) divided by the
// mesh's scale queried in the mesh's tree, each triangle met (its points scaled) tested by
// 0x8B8E20 with the key triangle << 16 | its patch, then the patch filter. Up to `max` contacts;
// returns their count.
u32 collideMeshCapsule(const CollisionPair& pair, Contact* out, u32 max);

// 0x923B10: a triangle mesh (shape A) against a convex hull (shape B), as the box's routine
// (0x91D4D0): the hull's frame in the mesh's, its box (0x8F6450) divided by the mesh's scale
// queried in the mesh's tree; each triangle met (its points scaled, through the mesh's frame into
// the world) against the hull's polytope (0x922790, from the hull, with the pair's +0x88 and +0x89
// switches), the contacts turned to go from the mesh (the points exchanged, the normal negated)
// with the key triangle << 16 | its patch; then the patch filter. Unlike the box's, it reads the
// triangle's points at 3 × its index in 32 bits. The hull–mesh pair (vtable 0xCB3330) is the same
// through the swap (0x904970). Up to `max` contacts; returns their count.
u32 collideMeshHull(const CollisionPair& pair, Contact* out, u32 max);

// 0x91B920: a triangle mesh (shape A) against a sphere (shape B): the sphere brought into the
// mesh's frame (B composed with A's inverse, 0x8E1E30), its box divided by the mesh's scale queried
// in the mesh's tree, each triangle met (its points scaled) tested by 0x8BA0B0 with the key
// triangle << 16 | its patch, then the patch filter. Up to `max` contacts; returns their count.
u32 collideMeshSphere(const CollisionPair& pair, Contact* out, u32 max);

// The mesh routines' internal-edge fix (the tail of 0x91B920 and 0x91F5C0, when the pair's +0x88
// switch is set, which it always is): for each coplanar patch the contacts touch, in the order they
// first appear, the deepest contact's normal (the least separation, the first of equals) is the
// patch's; every contact of the patch whose normal differs from it by more than 0.001 in a
// component is replaced by the last contact (the count dropping by one) and the slot checked again.
void filterPatches(Contact* contacts, u32& count);

}  // namespace LyN::MotionLibrary
