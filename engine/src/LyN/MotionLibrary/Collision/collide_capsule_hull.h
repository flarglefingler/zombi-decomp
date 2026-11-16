#pragma once

#include <vector>

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/Collision/polygon_clip.h"

// 0x92E840 (the capsule–hull entry 0x92F1A0, vtable 0xCB31C8 vt+0xC, which masks the frames' w
// lanes): a capsule (shape A) against a convex hull (shape B), from the capsule to the hull
// (docs/formats/motion_library.md 8.4). The GJK distance between the hull and the capsule's core
// segment (0x8A1220); beyond the radius, nothing; apart, one contact from the closest points or,
// with the normal within 0.997 of the hull's face that faces the capsule, the segment clipped by
// the face's side planes for two; touching or crossing, the hull's polytope against the segment
// (polytope_segment.h, the contacts turned). Writes up to two contacts (`max` isn't read); returns
// their count.
namespace LyN::MotionLibrary {

u32 collideCapsuleHull(const CollisionPair& pair, Contact* out, u32 max);

class ShapeConvex;

// 0x8936C0: the hull's face's side planes in the frame `f`, from its edges in the edge list's order:
// an edge whose first face is the face runs from its first point to its second, one whose second
// face is runs back; the plane's normal the edge × the face's normal, normalised, its offset taken
// at the edge's first point (the CCD contact queries take them in the hull's own frame)
std::vector<ClipPlane> hullFaceSidePlanes(const ShapeConvex& hull, u32 face, const Frame& f);

}  // namespace LyN::MotionLibrary
