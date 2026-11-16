#pragma once

#include "Gear/Core/Types.h"

// A library constraint (the base 0x916B30, vtable 0xCB34A0; docs/formats/motion_library.md 5): its
// two bodies as a pair entry orders them (0x8777A0: the moving body first, else the lower serial;
// +8 A, +0xC B (null for a joint to the world), +0x10 / +0x14 their serials), whether that order
// swapped the bodies it was made with (+0x35: the description's A and B parts swapped too), the
// island it's in (+0x38) and its index in that island's list (+0x3C). Each kind (vt+8) builds its
// rows for an island's solve (0x909E40).
namespace LyN::MotionLibrary {

class Body;
class Island;
struct JointRowContext;

struct Constraint {
    // vt+8: the library's ids
    enum Type : u32 { kPointToPoint = 1, kSixDof = 2, kHinge = 3, kCallback = 4, kSpherical = 5, kCcd = 6 };

    virtual ~Constraint() = default;
    Constraint(const Constraint&) = delete;
    Constraint& operator=(const Constraint&) = delete;

    virtual Type type() const = 0;

    // 0x909E40 by type (0x936030, 0x9358C0, 0x9363C0): the rows into the solve
    virtual void setupRows(JointRowContext& c) = 0;

    Body* bodyA = nullptr;    // +8
    Body* bodyB = nullptr;    // +0xC
    u32 serialA = 0;          // +0x10
    u32 serialB = 0;          // +0x14
    bool swapped = false;     // +0x35
    Island* island = nullptr; // +0x38
    i32 index = -1;           // +0x3C

protected:
    // 0x916B30: `first` and `second` (null: the world) ordered by 0x8777A0; both activated (vt+0x14)
    // when both move
    Constraint(Body& first, Body* second);
};

// 0x903250(2) / 0x903310(2): the joint into / out of its bodies' joint lists
void linkConstraint(Constraint& c);
void unlinkConstraint(Constraint& c);

// The test 0x8E4420, 0x890D00 and 0x890DA0 make before a joint joins the islands: both bodies
// enabled, and A not keyframed or B moving and not keyframed
bool joinsIslands(const Constraint& c);

}  // namespace LyN::MotionLibrary
