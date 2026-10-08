#pragma once

#include "mot/collision/collision_pair.h"

// The pair algorithms' overlap tests (their vt+4; the dispatcher's table, 0x906720, one algorithm
// per pair of library types; docs/formats/motion_library.md 8.4, 8.5), which a zone's overlap records
// ask (0x88DF90, 0x88D900): whether the two shapes, at their frames, overlap or touch.
//
// Decoded: sphere–sphere (0x925EF0), sphere–capsule (0x926B10 -> 0x926970, and capsule–sphere's
// swap 0x907C00), capsule–capsule (0x92E470 -> 0x92E0A0), sphere–box (0x9265D0 -> 0x926450, and
// its swap 0x907AA0), box–box (0x92A050) and MPR (0x91ACF0, mot/collision/mpr.h) for the
// box–capsule pair and every pair with a hull (their swaps likewise). [I] The meshes' and type 7's
// answer no overlap (docs/deviations.md T60).
namespace mot {

bool overlapShapes(const CollisionPair& pair);

}  // namespace mot
