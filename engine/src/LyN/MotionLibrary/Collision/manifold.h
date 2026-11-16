#pragma once

#include "Gear/Core/Types.h"
#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/math.h"

// A contact manifold (0x120 bytes from the narrowphase's pool, 0x88B570; docs/formats/motion_library.md
// 8.4): up to four points, each in its two bodies' frames with its normal impulse kept from the
// last solve, the count (+0x110) and the flags (+0x114: bit 0, both shapes' entries respond).
namespace LyN::MotionLibrary {

class Body;
struct ContactRecord;

struct ManifoldPoint {        // +0x10 + 0x40·i
    Vec3 normal;              // +0: from A to B, in the world
    f32 separation = 0;       // +0xC
    Vec3 localA;              // +0x10: the point on A in A's body frame
    u32 featureId = 0;        // +0x1C
    Vec3 localB;              // +0x20: on B in B's body frame
    u32 key = 0;              // +0x2C
    f32 impulse = 0;          // +0x30: the normal impulse the last solve left (0x90D170)
    u32 rowSlot = 0;          // +0x34: its λ slot in the current solve (0x90C6D0)
    u16 shapeA = 0, shapeB = 0;  // +0x38, +0x3A: the shapes' entry indices
};

struct Manifold {
    ContactRecord* record = nullptr;  // +0
    ManifoldPoint points[4];          // +0x10
    u32 count = 0;                    // +0x110
    enum : u8 { Active = 0x1 };
    u8 flags = 0;                     // +0x114

    // 0x909600: the contacts taken as its points (count ≤ 4): their local points relative to
    // the bodies (each component the row's dot with p − T, summed (y + x) + z), each impulse the
    // old point's of the same feature id (the old slots 3, 2, 1, 0 in turn, the lowest winning;
    // 0 when none), the slot 0
    void update(const Body& a, const Body& b, u16 shapeA, u16 shapeB, const Contact* contacts, u32 n);
};

// 0x909880: more than four contacts reduced to four by 0x90FED0 (their centroid; the extremes
// along the first normal's perpendicular turned by 0.6456 rad, then along the line those two span
// and across it), copied to the first four slots
void reduceContacts(Contact* contacts, u32& count);

}  // namespace LyN::MotionLibrary
