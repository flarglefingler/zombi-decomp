#pragma once

#include <limits>

#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/Math.h"

// JointSpherical (header): the spherical joint (a ball joint with a swing cone, a twist limit and an orientation
// motor).
//   - SphericalDesc: the joint's description (anchors, axes, cone and twist limits, motor settings).
//   - Spherical: the joint; it adds the rows of the anchor, the swing limit, the twist limits and the motor.
//   - ConeLimit, coneLimit, ellipseClosestPoint, ellipseNormal: the swing limit's maths, circular or elliptical cone.
// Was: joint_spherical.h (SphericalDesc, Spherical), cone_limit.h (ConeLimit).
// Specified in docs/formats/motion_library.md 5.1, 5.2 and 5.4.

namespace LyN::MotionLibrary {

// A spherical joint (0x8F0E70, vtable 0xCB2A48, 0xF0 bytes; library id 5;
// docs/formats/motion_library.md 5.1, 5.2): its description at +0x40, the A and B parts swapped
// with the bodies; its rows (0x9363C0) the anchor's 3D block, a swing limit (the cone, 0x936E50),
// with the twist limit four limit rows, and with its motor on the orientation motor (0x9557D0).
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
    Spherical(Body& first, Body* second, const SphericalDesc& description);  // 0x87C4B0 -> 0x8F0E70

    Type type() const override { return Constraint::kSpherical; }
    void setupRows(JointRowContext& context) override;  // 0x9363C0

    // 0x8F11B0 (through 0x8F1680): the motor's target kept inside the cone and the twist limit
    Matrix3 clampedTarget() const;

    SphericalDesc desc;  // +0x40
};

// A spherical joint's swing limit (docs/formats/motion_library.md 5.4): the cone the attached
// axis may swing in, circular when its two limits agree within 1e−4 (their ratio), else an
// ellipse in the swing's plane.
struct ConeLimit {
    V4 axis;   // the limit row's axis
    V4 error;  // the distance left to the limit (≥ 0 inside), splat
};

// 0x936E50: `swing` the swing angle (≥ 0), `phi` its direction about the base axis, `cone1` and
// `cone2` the limits, `swingAxis` the swing's axis, `base` the base body's main axis. A circular cone:
// the swing axis, the error cone1 − swing. An ellipse (unless the swing is under 1e−5: then the swing axis and 0):
// the swing's point (cos φ, sin φ)·swing, its nearest point on the ellipse (0x955E30) and the
// normal there (0x956210), the error the distance along that normal, the swing axis turned about the
// base axis by asin of the normal's angle to the point's direction (0x8E7FE0)
ConeLimit coneLimit(V4 swing, V4 phi, V4 cone1, V4 cone2, V4 swingAxis, V4 base);

// 0x955E30: the point of the ellipse x²/a² + y²/b² = 1 nearest (x, y): the axes' cases when
// |x| or |y| is under 1e−4, else Newton on t (at most 19 steps, until the residual is under 1e−4)
void ellipseClosestPoint(f32 x, f32 y, f32 radiusX, f32 radiusY, f32& nearestX, f32& nearestY);

// 0x956210: the ellipse's unit normal at (px, py): (px, a²·py/b²) normalised
void ellipseNormal(f32 radiusX, f32 radiusY, f32 pointX, f32 pointY, f32& normalX, f32& normalY);

}  // namespace LyN::MotionLibrary
