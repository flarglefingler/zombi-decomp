#pragma once

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/contact.h"

// 0x925C90 (from 0x925E20, the sphere pair's vt+0xC, which masks the frames' w lanes): two spheres,
// from A to B (docs/formats/motion_library.md 8.4). None when the centres' distance squared,
// (y² + x²) + z², is above the radii's sum squared. Otherwise one contact: the normal the centres'
// difference over its length (0, 0, 1 when the length isn't above (rB + rA) × 0.5 × 1e−5), the
// separation min(length − (rB + rA), 0), the point on A the centre plus the normal × rA, on B its
// centre less the normal × rB. Feature 0, key 0xFFFF0000. Writes its one contact whatever `max`
// is (the routine doesn't read it).
namespace LyN::MotionLibrary {

u32 collideSphereSphere(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
