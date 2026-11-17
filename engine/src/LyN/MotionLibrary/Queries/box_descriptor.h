#pragma once

#include "MotionLibrary/Math.h"
#include "MotionLibrary/Queries/query_record.h"

// The box the CCD pass casts (docs/formats/motion_library.md 7.1): its descriptor, 0x87CD10 from the
// box's frame (the entry's frame in the world, rows X, Y, Z and the centre T), its half extents, the
// cast's unit direction and length, and the same descriptor brought into a target shape's frame
// (0x8E1690).
namespace LyN::MotionLibrary {

// 0x87CD10: the axes, the centre and the half extents as given, the direction and length, and the AABB
// the centre ∓ ((|Z.i|·he.z) + ((|X.i|·he.x) + (|Y.i|·he.y))) per axis i
BoxDescriptor boxDescriptor(const Transform& frame, Vec3 halfExtents, Vec3 dir, f32 length);

// 0x8E1690: the descriptor in the frame `f` (a shape's, in the world): the centre (c·f.x, c·f.y,
// c·f.z) plus −(f.t·f.x, f.t·f.y, f.t·f.z), the axes and the direction through the inverse rotation,
// the AABB of the result made as 0x87CD10 does
BoxDescriptor boxDescriptorIn(const BoxDescriptor& d, const Transform& f);

}  // namespace LyN::MotionLibrary
