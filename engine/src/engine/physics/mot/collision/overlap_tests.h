#pragma once

#include "mot/collision/collision_pair.h"

// The pair algorithms' overlap tests (their vt+4; the dispatcher's table, 0x906720, one algorithm
// per pair of library types; docs/formats/motion_library.md 8.4, 8.5), which a zone's overlap records
// ask (0x88DF90, 0x88D900): whether the two shapes, at their frames, overlap or touch.
//
// [I] Decoded: sphere–sphere (0x925EF0), sphere–capsule (0x926B10 -> 0x926970, and capsule–sphere's
// swap 0x907C00) and capsule–capsule (0x92E470 -> 0x92E0A0). The rest (the boxes' 0x9265D0 /
// 0x92A050, MPR 0x91ACF0 for the hulls and the box–capsule pair, the meshes' and type 7's) answer
// no overlap (docs/deviations.md T60).
namespace mot {

bool overlapShapes(const CollisionPair& pair);

}  // namespace mot
