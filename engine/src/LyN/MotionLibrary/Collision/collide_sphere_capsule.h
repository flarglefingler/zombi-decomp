#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x926680 (from 0x926A40, the sphere–capsule pair's vt+0xC, which masks the frames' w lanes): a
// sphere (A) against a capsule (B), from the sphere to the capsule (docs/formats/motion_library.md
// 8.4). The capsule's core segment runs from (0, −h, 0) to (0, h, 0) through its frame (written as
// the origin and the direction 2h·Y); the sphere's centre c is projected on it (t = ((c − p0)·d) /
// (d·d), MINPS with 1, MAXPS with 0) to the nearest point q. None unless |q − c|² (summed
// (y² + x²) + z²) is below (rS + rC)². One contact: the normal (q − c) over its length; the centre
// on the axis (|q − c|² within (rS + rC) × 1e−5 × 0.5 of 0) takes a vector perpendicular to the
// axis instead (0x90A130) and a separation of 0, which the routine doesn't set; else the
// separation is the length less (rS + rC). The point on the sphere is c + n × rS, on the capsule
// q − n × rC. Feature 0, key 0xFFFF0000. Writes its one contact whatever `max` is.
namespace LyN::MotionLibrary {

u32 collideSphereCapsule(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
