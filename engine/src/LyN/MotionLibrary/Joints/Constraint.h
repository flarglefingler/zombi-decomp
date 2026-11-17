#pragma once

#include <limits>

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"

// Constraint (header): the library's joints (docs/formats/motion_library.md 5): the base class every joint shares
// and two of its kinds.
//   - Constraint: a joint between two bodies (the second may be the world): their order, their serials, the island
//     the joint is in; every kind builds its solver rows in setupRows.
//   - linkConstraint, unlinkConstraint, joinsIslands: the joint in and out of its bodies' lists and the test that
//     lets it join the islands.
//   - PointToPoint: two anchors held together (library id 1). HingeDesc and Hinge: a hinge with limits and a
//     motor (library id 3).
// The other kinds are in JointSpherical.h (spherical, 5) and JointRows.h (CCD, 6).
// Was: constraint.h (Constraint), joint_point_to_point.h (PointToPoint), JointHinge.h (HingeDesc, Hinge).
// Specified in docs/formats/motion_library.md 5.1, 5.2.

namespace LyN::MotionLibrary {

class Body;
class Island;
struct JointRowContext;

// A library constraint (the base 0x916B30, vtable 0xCB34A0; docs/formats/motion_library.md 5): its
// two bodies as a pair entry orders them (0x8777A0: the moving body first, else the lower serial;
// +8 A, +0xC B (null for a joint to the world), +0x10 / +0x14 their serials), whether that order
// swapped the bodies it was made with (+0x35: the description's A and B parts swapped too), the
// island it's in (+0x38) and its index in that island's list (+0x3C). Each kind (vt+8) builds its
// rows for an island's solve (0x909E40).
struct Constraint {
    // vt+8: the library's ids
    enum Type : u32 {
        kPointToPoint = 1,
        kSixDof = 2,
        kHinge = 3,
        kCallback = 4,
        kSpherical = 5,
        kCcd = 6,
    };

    virtual ~Constraint() = default;
    Constraint(const Constraint&) = delete;
    Constraint& operator=(const Constraint&) = delete;

    virtual Type type() const = 0;

    // 0x909E40 by type (0x936030, 0x9358C0, 0x9363C0): the rows into the solve
    virtual void setupRows(JointRowContext& context) = 0;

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
void linkConstraint(Constraint& constraint);
void unlinkConstraint(Constraint& constraint);

// The test 0x8E4420, 0x890D00 and 0x890DA0 make before a joint joins the islands: both bodies
// enabled, and A not keyframed or B moving and not keyframed
bool joinsIslands(const Constraint& constraint);

// A point-to-point joint (0x8F1A50, vtable 0xCB2A58, 0x60 bytes; library id 1;
// docs/formats/motion_library.md 5.1): its anchors in their bodies' frames (+0x40 A's, +0x50 B's),
// held together by the anchor's 3D block (0x936030).
struct PointToPoint final : Constraint {
    // 0x87C3A0 -> 0x8F1A50: the anchors as given with the bodies (w masked), swapped with them
    PointToPoint(Body& first, Body* second, Vec3 anchorFirst, Vec3 anchorSecond);

    Type type() const override { return Constraint::kPointToPoint; }
    void setupRows(JointRowContext& context) override;  // 0x936030

    V4 anchorA, anchorB;  // +0x40, +0x50
};

// The description (0x8F09A0's defaults, 0x80 bytes; the engine's 0x72B030 fills it)
struct HingeDesc {
    // The defaults of the limits (+0x60, +0x64: no limit in practice) and of the motor's speed bound (+0x70)
    static constexpr f32 kDefaultLimit = 100000.0f;
    static constexpr f32 kDefaultMaxVelocity = 0.04f;

    V4 anchorA, anchorB;                                      // +0x00, +0x10
    V4 axisA{1, 0, 0, 0}, axisB{1, 0, 0, 0};                  // +0x20, +0x30: the rotation axes
    V4 secondaryA{0, 1, 0, 0}, secondaryB{0, 1, 0, 0};        // +0x40, +0x50
    f32 minLimit = -kDefaultLimit, maxLimit = kDefaultLimit;  // +0x60, +0x64
    u32 motorMode = 0;                                        // +0x68: 0 off; 2 the target is a velocity
    f32 motorTarget = 0;                                      // +0x6C
    f32 maxVelocity = kDefaultMaxVelocity;                    // +0x70
    f32 maxForce = std::numeric_limits<f32>::max();           // +0x74: the engine's gain
};

// A hinge (0x8F08C0, vtable 0xCB2A30, 0xC0 bytes; library id 3; docs/formats/motion_library.md
// 5.1, 5.2): its description at +0x40, the A and B parts swapped with the bodies; its rows
// (0x9358C0) the 5-DOF block (the anchor and the axis), two limit rows and, when its motor's mode
// isn't 0, a bounded motor row.
struct Hinge final : Constraint {
    Hinge(Body& first, Body* second, const HingeDesc& desc);  // 0x87C2D0 -> 0x8F08C0

    Type type() const override { return Constraint::kHinge; }
    void setupRows(JointRowContext& context) override;  // 0x9358C0

    // 0x8F0A40: the motor's target within the limits
    f32 clampedTarget() const;

    HingeDesc desc;  // +0x40
};

}  // namespace LyN::MotionLibrary
