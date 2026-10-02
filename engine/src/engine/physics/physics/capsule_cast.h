#pragma once

#include "core/math.h"

// [I] The geometry of the capsule sweep's stand-in (physics::Interface vt+0x94, the library's
// capsule cast 0x7331B0 / 0x87E790 isn't reimplemented: docs/formats/physics.md A.3): a capsule
// (a segment and a radius) moving along a vector, against convex targets (a triangle, a segment
// with a radius, a point with a radius). The distance from the moving segment to a convex target is
// convex in the time, so the first contact is found by narrowing: the minimum's search, then the
// first time the distance comes down to the radii's sum. Distances in float; 48 steps each.
namespace physics {

struct zd_CapsuleContact {
    f32 time = 0;           // along the sweep, 0..1
    core::Vec3 onCapsule;   // the closest point of the capsule's segment, at that time
    core::Vec3 onTarget;    // the closest point of the target's core (triangle, segment, point)
};

// The closest points of segments p0p1 and q0q1; their distance.
f32 zd_SegmentSegment(core::Vec3 p0, core::Vec3 p1, core::Vec3 q0, core::Vec3 q1, core::Vec3& cp, core::Vec3& cq);
// The closest points of segment p0p1 and triangle abc; their distance (0 when they cross).
f32 zd_SegmentTriangle(core::Vec3 p0, core::Vec3 p1, core::Vec3 a, core::Vec3 b, core::Vec3 c, core::Vec3& cp,
                       core::Vec3& ct);

// The first contact of segment p0p1 moving by `delta` (0..1) with a segment q0q1 (a point when
// q0 == q1) within `reach` (the radii's sum), or with a triangle within `reach`.
bool zd_SweepSegment(core::Vec3 p0, core::Vec3 p1, core::Vec3 delta, core::Vec3 q0, core::Vec3 q1, f32 reach,
                     zd_CapsuleContact& out);
bool zd_SweepTriangle(core::Vec3 p0, core::Vec3 p1, core::Vec3 delta, core::Vec3 a, core::Vec3 b, core::Vec3 c,
                      f32 reach, zd_CapsuleContact& out);
// [I] A ray against a capsule or sphere (the segment q0q1 within `reach`; a point when q0 == q1):
// its first contact (0..1), solved exactly (the cylinder, then the end spheres); a ray that starts
// inside doesn't hit it, as the library's rays don't a sphere, box or hull (its ray–capsule isn't
// decoded). onCapsule is the ray's point at that time, onTarget the segment's closest point to it.
bool zd_RaySegment(core::Vec3 origin, core::Vec3 delta, core::Vec3 q0, core::Vec3 q1, f32 reach,
                   zd_CapsuleContact& out);

}  // namespace physics
