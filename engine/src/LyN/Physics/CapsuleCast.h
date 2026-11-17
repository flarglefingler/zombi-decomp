#pragma once

#include "Gear/Math/Math.h"

// [I] The extraction's ray against a body's spheres and capsules (Motion/PhysicsEntity.cpp: the
// library's ray against an entity, physics::Interface vt+0x80 with the flags' 0x2, the hits from
// inside and the exits, isn't transcribed; the queries' casts are the library's,
// MotionLibrary/Queries/WorldQuery.h). Distances in float.
namespace LyN::Physics {

struct CapsuleContact {
    f32 time = 0;           // along the ray, 0..1
    Gear::Vec3 onCapsule;   // the ray's point at that time
    Gear::Vec3 onTarget;    // the closest point of the target's segment (a point for a sphere)
};

// The closest points of segments p0p1 and q0q1; their distance.
f32 segmentSegment(Gear::Vec3 p0, Gear::Vec3 p1, Gear::Vec3 q0, Gear::Vec3 q1, Gear::Vec3& cp, Gear::Vec3& cq);

// A ray against a capsule or sphere (the segment q0q1 within `reach`; a point when q0 == q1): its
// first contact (0..1), solved exactly (the cylinder, then the end spheres); a ray that starts
// inside doesn't hit it. onCapsule is the ray's point at that time, onTarget the segment's closest
// point to it.
bool raySegment(Gear::Vec3 origin, Gear::Vec3 delta, Gear::Vec3 q0, Gear::Vec3 q1, f32 reach, CapsuleContact& out);

}  // namespace LyN::Physics
