#pragma once

#include "mot/collision/collision_pair.h"

// 0x91ACF0: Minkowski portal refinement (XenoCollide's), the overlap test (vt+4) of the box–capsule
// pair and of every pair with a hull (docs/formats/motion_library.md 8.4, 8.5): whether shape B at
// its frame minus shape A at its frame contains the origin, walked through the shapes' support
// mappings (vt+0x20) from their centres (vt+0x34). No iteration limit.
namespace mot {

bool mprOverlap(const CollisionPair& pair);

}  // namespace mot
