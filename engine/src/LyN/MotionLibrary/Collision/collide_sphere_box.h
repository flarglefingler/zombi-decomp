#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x9260B0 (from 0x926520, the sphere–box pair's vt+0xC, the frames' w lanes masked): a sphere (A)
// against a box (B): the box's point nearest the centre (0x925F60: each axis's projection clamped
// to the half extent, MINPS then MAXPS, summed onto the box's origin); none beyond the radius;
// with the centre more than 1e−2 from it (its distance squared above 1e−4), one contact along it
// (the separation the distance less the radius, the point on the sphere moved back from the box's
// by it); with the centre inside, one contact along the box's face of least depth (its axis
// turned to the centre's side; the normal out of the sphere into the box, the separation −(r +
// depth), the point on A the centre less r along the axis, on B the centre plus the depth). Feature
// 0, key 0xFFFF0000. Writes its one contact whatever `max` is (the routine doesn't read it).
namespace LyN::MotionLibrary {

u32 collideSphereBox(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
