#pragma once

#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"

// A body's contact points as the library reports them (0x8789D0 -> 0x8E7160, 0x108 bytes each,
// 0x8E71F0; docs/formats/motion_library.md 3): every point of every manifold of every record the
// body is in, from the body's side (the parts of a record where it's B swapped, the normal
// negated), which the engine gathers each substep for the bodies with contact reports
// (docs/formats/motion.md 4.7).
namespace LyN::MotionLibrary {

class Body;

struct BodyContact {
    Body* body = nullptr;   // [0]: the body asked about
    Body* other = nullptr;  // [1]
    u16 shape = 0, otherShape = 0;  // [3], [5]: their shape entries
    Vec3 local, otherLocal;         // [8..10], [0xB..0xD]: the points in their bodies' frames
    Vec3 normal;                    // [0xE..0x10]: from the body toward the other
    Vec3 point, otherPoint;         // [0x17..0x19], [0x1A..0x1C]: the points in the world
    f32 separation = 0;             // [0x1D]
};

// 0x8E7160: the body's records in its list's order (+0x60, the order they were made), each
// manifold, each point (+0x110 of them), appended to `out`; the number appended. Each world point
// ((r1·l.y + r0·l.x) + r2·l.z) + t in its body's frame. [I] Not mirrored: the triangles' ids
// ([6], [7]), the points' velocities (0x8E7AA0, [0x11..0x16]) and the material parts of a body
// with +0x6E bit 7 ([0x1E..]): nothing the engine runs reads them
u32 bodyContacts(const Body& body, std::vector<BodyContact>& out);

}  // namespace LyN::MotionLibrary
