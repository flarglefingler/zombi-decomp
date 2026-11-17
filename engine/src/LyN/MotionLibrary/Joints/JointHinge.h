#pragma once

#include <limits>

#include "MotionLibrary/Joints/constraint.h"
#include "MotionLibrary/Math.h"

// A hinge (0x8F08C0, vtable 0xCB2A30, 0xC0 bytes; library id 3; docs/formats/motion_library.md
// 5.1, 5.2): its description at +0x40, the A and B parts swapped with the bodies; its rows
// (0x9358C0) the 5-DOF block (the anchor and the axis), two limit rows and, when its motor's mode
// isn't 0, a bounded motor row.
namespace LyN::MotionLibrary {

// The description (0x8F09A0's defaults, 0x80 bytes; the engine's 0x72B030 fills it)
struct HingeDesc {
    V4 anchorA, anchorB;                        // +0x00, +0x10
    V4 axisA{1, 0, 0, 0}, axisB{1, 0, 0, 0};    // +0x20, +0x30: the rotation axes
    V4 secondaryA{0, 1, 0, 0}, secondaryB{0, 1, 0, 0};  // +0x40, +0x50
    f32 minLimit = -100000.0f, maxLimit = 100000.0f;    // +0x60, +0x64
    u32 motorMode = 0;                          // +0x68: 0 off; 2 the target is a velocity
    f32 motorTarget = 0;                        // +0x6C
    f32 maxVelocity = 0.04f;                    // +0x70
    f32 maxForce = std::numeric_limits<f32>::max();  // +0x74: the engine's gain
};

struct Hinge final : Constraint {
    Hinge(Body& first, Body* second, const HingeDesc& desc);  // 0x87C2D0 -> 0x8F08C0

    Type type() const override { return Constraint::kHinge; }
    void setupRows(JointRowContext& c) override;  // 0x9358C0

    // 0x8F0A40: the motor's target within the limits
    f32 clampedTarget() const;

    HingeDesc desc;  // +0x40
};

}  // namespace LyN::MotionLibrary
