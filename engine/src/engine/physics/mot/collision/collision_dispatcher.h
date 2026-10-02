#pragma once

#include "mot/collision/collision_pair.h"
#include "mot/collision/contact.h"

// The pair routines by shape type (0x906720 fills the table, 0x88C150 reads it: table[A.type × 8 +
// B.type], types 2..7; docs/formats/motion_library.md 8.4). A pair whose routine is written for
// the other order calls it with the pair swapped and swaps the contacts back (0x90F220). Returns
// the contacts' count, at most `max`.
//
// [I] Package 2 has the sphere and the capsule against a triangle mesh (0x91B920, 0x91F5C0, both
// orders); every other pair (the boxes', the hulls', the convex pairs among themselves) gives no
// contact yet (docs/deviations.md).
namespace mot {

u32 collideShapes(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace mot
