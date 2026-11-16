#pragma once

#include <limits>

#include "MotionLibrary/Joints/constraint.h"
#include "MotionLibrary/math.h"
#include "MotionLibrary/v4.h"

// A spherical joint (0x8F0E70, vtable 0xCB2A48, 0xF0 bytes; library id 5;
// docs/formats/motion_library.md 5.1, 5.2): its description at +0x40, the A and B parts swapped
// with the bodies; its rows (0x9363C0) the anchor's 3D block, a swing limit (the cone, 0x936E50),
// with the twist limit four limit rows, and with its motor on the orientation motor (0x9557D0).
namespace LyN::MotionLibrary {

// The description (0x8F1070's defaults, 0xB0 bytes; the engine's 0x72B2C0 fills it)
struct SphericalDesc {
    V4 anchorA, anchorB;                        // +0x00, +0x10
    V4 axisA{1, 0, 0, 0}, axisB{1, 0, 0, 0};    // +0x20, +0x30: the main axes
    V4 secondaryA{0, 1, 0, 0}, secondaryB{0, 1, 0, 0};  // +0x40, +0x50
    f32 cone1 = 0.5f, cone2 = 0.5f;             // +0x60, +0x64
    bool useTwistLimit = true;                  // +0x68
    f32 twistLimit = 1.05f;                     // +0x6C
    bool motorOn = false;                       // +0x70
    f32 maxVelocity = 0.4f;                     // +0x74
    f32 maxForce = std::numeric_limits<f32>::max();  // +0x78: the engine's gain
    Matrix3 target{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};  // +0x80: the motor's relative rotation
};

struct Spherical final : Constraint {
    Spherical(Body& first, Body* second, const SphericalDesc& desc);  // 0x87C4B0 -> 0x8F0E70

    Type type() const override { return Constraint::kSpherical; }
    void setupRows(JointRowContext& c) override;  // 0x9363C0

    // 0x8F11B0 (through 0x8F1680): the motor's target kept inside the cone and the twist limit
    Matrix3 clampedTarget() const;

    SphericalDesc desc;  // +0x40
};

}  // namespace LyN::MotionLibrary
