#pragma once

#include "MotionLibrary/Collision/collision_pair.h"

// The pair algorithms' overlap tests (their vt+4; the dispatcher's table, 0x906720, one algorithm
// per pair of library types; docs/formats/motion_library.md 8.4, 8.5), which a zone's overlap records
// ask (0x88DF90, 0x88D900): whether the two shapes, at their frames, overlap or touch.
//
// Decoded: sphere–sphere (0x925EF0), sphere–capsule (0x926B10 -> 0x926970, and capsule–sphere's
// swap 0x907C00), capsule–capsule (0x92E470 -> 0x92E0A0), sphere–box (0x9265D0 -> 0x926450, and
// its swap 0x907AA0), box–box (0x92A050) and MPR (0x91ACF0, MotionLibrary/Collision/Mpr.h) for the
// box–capsule pair and every pair with a hull (their swaps likewise), and for a mesh with a sphere
// (0x91C940, swapped through 0x907940) or a box (0x91E730, through 0x907520) the routines of
// overlap_mesh_sphere.h / overlap_mesh_box.h with the zones' triangle filter. [I] A mesh with a capsule
// (0x920770) or a hull (0x924E20) and type 7's answer no overlap (docs/deviations.md T60).
namespace LyN::MotionLibrary {

bool overlapShapes(const CollisionPair& pair);

// The pair's vt+8, which a world query's overlap asks (0x8DEAF0, query flag 8 clear; the query's
// shape is A): for every pair but the meshes' the same test as vt+4 (the wrapper 0x91ACD0, or
// the swap of one); for a mesh with a box, 0x91EE90 (collision/overlap_mesh_box.h), and with a
// sphere, 0x91CF20 (collision/overlap_mesh_sphere.h), which also filter the mesh's triangles by
// the query's material masks (the pair's vt+4, which the zones ask: overlapShapes). [I] The capsule's and the hull's
// (0x920EA0, 0x925560) answer no overlap: a query's shape is a sphere or a box, and the capsule
// overlap (physics::Interface vt+0xA8 / +0xAC) has no caller (docs/formats/motion_library.md 9.3)
bool overlapShapesQuery(const CollisionPair& pair, u32 materialAny, u32 materialAll);

}  // namespace LyN::MotionLibrary
