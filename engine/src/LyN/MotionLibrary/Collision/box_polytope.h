#pragma once

#include "MotionLibrary/Collision/polytope.h"

// A box as the convex routines build it on the stack (0x8B8830 box–triangle, 0x92A530 box–capsule,
// 0x92CD00 box–hull): eight points {(hx, −hy, hz), (hx, −hy, −hz), (−hx, −hy, −hz), (−hx, −hy, hz),
// then the same with +hy}; six faces +x, −z, −x, +z, −y, +y (offsets the half extents) of four
// points each (0xCB27BC); twelve edges (0xDB5930, filled at the first call).
namespace LyN::MotionLibrary {

struct BoxPolytope {
    explicit BoxPolytope(Vec3 halfExtents);
    BoxPolytope(const BoxPolytope&) = delete;
    BoxPolytope& operator=(const BoxPolytope&) = delete;

    Vec3 points[8];
    PolytopeFace faces[6];
    Polytope polytope;  // its arrays point into this object
};

}  // namespace LyN::MotionLibrary
