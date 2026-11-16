#pragma once

#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"

// A contact point as the pair routines write it (0x30 bytes, docs/formats/motion_library.md 8.4):
// the normal from shape A to shape B, the signed separation (negative: penetrating), the points on
// A and on B in the world, a feature id (0 from the mesh routines) and a key (0xFFFF0000 for a
// convex pair; triangle << 16 | its coplanar patch for a mesh).
namespace LyN::MotionLibrary {

struct Contact {
    Vec3 normal;           // +0
    f32 separation = 0;    // +0xC
    Vec3 pointA;           // +0x10
    u32 featureId = 0;     // +0x1C
    Vec3 pointB;           // +0x20
    u32 key = 0;           // +0x2C

    u16 patch() const { return u16(key & 0xFFFF); }
    u16 triangle() const { return u16(key >> 16); }
};

// The most contacts one pair of shapes gives (0x88BA60: the buffer of 500)
constexpr u32 kMaxContacts = 500;

// 0x90F220: a swapped routine's contacts turned back to the pair's order (points exchanged, the
// normal negated)
inline void swapContacts(Contact* begin, Contact* end) {
    for (Contact* c = begin; c < end; c++) {
        const Vec3 a = c->pointA;
        c->pointA = c->pointB;
        c->pointB = a;
        c->normal = {-c->normal.x, -c->normal.y, -c->normal.z};
    }
}

}  // namespace LyN::MotionLibrary
