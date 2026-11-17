#pragma once

#include "MotionLibrary/Joints/constraint.h"
#include "MotionLibrary/Math.h"

// The library's CCD constraint (library kind 6: 0x918AD0, vtable 0xCB3580, 0x80 bytes;
// docs/formats/motion_library.md 7): a one-sided distance limit between a fast small body and a
// shape its cast met, made for one step by the CCD pass (MotionLibrary/Queries/CcdPass.h) and freed after the
// solve. It holds the two contact points in their bodies' frames (+0x50 on A, +0x60 on B) and the
// normal from A to B (+0x70); its rows are a type 2 (B static) or type 3 normal row (0x937120)
// whose bias lets the bodies close the gap and an allowed penetration in one step, with no
// restitution and no friction.
namespace LyN::MotionLibrary {

struct CcdConstraint final : Constraint {
    // 0x918AD0(0, body, hit, &P, &N, &d): `body` the cast shape's body, `hit` the body it met, `point`
    // the point on the hit body's shape, `normal` the normal from the hit body's shape to the cast
    // shape's and `separation` the distance along it (the cast shape's own point is P + N·d). The
    // bodies are put in a pair's order (0x8777A0); when `body` comes first the normal is turned.
    CcdConstraint(Body& body, Body& hit, Vec3 point, Vec3 normal, f32 separation);

    Type type() const override { return Constraint::kCcd; }
    void setupRows(JointRowContext& c) override;  // 0x937120

    V4 pointA, pointB;  // +0x50, +0x60: in the bodies' frames, w cleared
    V4 normal;          // +0x70: from A to B
};

}  // namespace LyN::MotionLibrary
