#pragma once

#include "MotionLibrary/Collision/collision_pair.h"

// 0x91ACF0: Minkowski portal refinement (XenoCollide's), the overlap test (vt+4) of the box–capsule
// pair and of every pair with a hull (docs/formats/motion_library.md 8.4, 8.5): whether shape B at
// its frame minus shape A at its frame contains the origin, walked through the shapes' support
// mappings (vt+0x20) from their centres (vt+0x34). The exe's loops have no iteration limit and no exit on a NaN (so a
// non-finite pair hangs); ours ends such a pair, and one of 1,024 steps, with no overlap (docs/deviations.md 15).
namespace LyN::MotionLibrary {

bool mprOverlap(const CollisionPair& pair);

}  // namespace LyN::MotionLibrary
