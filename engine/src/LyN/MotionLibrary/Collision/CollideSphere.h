#pragma once

#include "MotionLibrary/Collision/Narrowphase.h"
#include "MotionLibrary/Collision/Contacts.h"

// CollideSphere (header): the narrowphase's contact routines for a sphere (shape A) against another shape (B).
//   collideSphereSphere   two spheres
//   collideSphereBox      a sphere and a box (the box's nearest point to the centre, or the least-deep face)
//   collideSphereCapsule  a sphere and a capsule (the nearest point of the capsule's core segment)
//   collideSphereHull     a sphere and a convex hull (the GJK distance to the centre)
// Each writes one contact at most, from the sphere to the other shape, and returns how many it wrote.
// Was: collide_sphere_sphere.h, collide_sphere_box.h, collide_sphere_capsule.h, collide_sphere_hull.h.
// Specified in docs/formats/motion_library.md 8.4.

namespace LyN::MotionLibrary {

// 0x925C90 (from 0x925E20, the sphere pair's vt+0xC, which masks the frames' w lanes): two spheres,
// from A to B (docs/formats/motion_library.md 8.4). None when the centres' distance squared,
// (y² + x²) + z², is above the radii's sum squared. Otherwise one contact: the normal the centres'
// difference over its length (0, 0, 1 when the length isn't above (rB + rA) × 0.5 × 1e−5), the
// separation min(length − (rB + rA), 0), the point on A the centre plus the normal × rA, on B its
// centre less the normal × rB. Feature 0, key 0xFFFF0000. Writes its one contact whatever `max`
// is (the routine doesn't read it).
u32 collideSphereSphere(const CollisionPair& pair, Contact* out, u32 max);

// 0x9260B0 (from 0x926520, the sphere–box pair's vt+0xC, the frames' w lanes masked): a sphere (A)
// against a box (B): the box's point nearest the centre (0x925F60: each axis's projection clamped
// to the half extent, MINPS then MAXPS, summed onto the box's origin); none beyond the radius;
// with the centre more than 1e−2 from it (its distance squared above 1e−4), one contact along it
// (the separation the distance less the radius, the point on the sphere moved back from the box's
// by it); with the centre inside, one contact along the box's face of least depth (its axis
// turned to the centre's side; the normal out of the sphere into the box, the separation −(r +
// depth), the point on A the centre less r along the axis, on B the centre plus the depth). Feature
// 0, key 0xFFFF0000. Writes its one contact whatever `max` is (the routine doesn't read it).
u32 collideSphereBox(const CollisionPair& pair, Contact* out, u32 max);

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
u32 collideSphereCapsule(const CollisionPair& pair, Contact* out, u32 max);

// 0x926BC0 (the sphere–hull entry 0x926F30, vtable 0xCB3164 vt+0xC, which masks the frames' w
// lanes): a sphere (shape A) against a convex hull (shape B), from the sphere to the hull
// (docs/formats/motion_library.md 8.4). The GJK distance between the hull and the sphere's centre
// (0x89ED50); beyond the radius, nothing; apart, one contact from the closest points; touching,
// one contact on the hull's face the centre is least deep behind. Writes one contact at most
// (`max` isn't read); returns their count.
u32 collideSphereHull(const CollisionPair& pair, Contact* out, u32 max);

}  // namespace LyN::MotionLibrary
