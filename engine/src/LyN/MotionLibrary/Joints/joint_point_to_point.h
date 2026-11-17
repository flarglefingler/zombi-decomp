#pragma once

#include "MotionLibrary/Joints/constraint.h"
#include "MotionLibrary/Math.h"

// A point-to-point joint (0x8F1A50, vtable 0xCB2A58, 0x60 bytes; library id 1;
// docs/formats/motion_library.md 5.1): its anchors in their bodies' frames (+0x40 A's, +0x50 B's),
// held together by the anchor's 3D block (0x936030).
namespace LyN::MotionLibrary {

struct PointToPoint final : Constraint {
    // 0x87C3A0 -> 0x8F1A50: the anchors as given with the bodies (w masked), swapped with them
    PointToPoint(Body& first, Body* second, Vec3 anchorFirst, Vec3 anchorSecond);

    Type type() const override { return Constraint::kPointToPoint; }
    void setupRows(JointRowContext& c) override;  // 0x936030

    V4 anchorA, anchorB;  // +0x40, +0x50
};

}  // namespace LyN::MotionLibrary
