#include "MotionLibrary/Joints/joint_point_to_point.h"

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/joint_rows.h"

namespace LyN::MotionLibrary {

PointToPoint::PointToPoint(Body& first, Body* second, Vec3 anchorFirst, Vec3 anchorSecond) : Constraint(first, second) {
    anchorA = V4::from(swapped ? anchorSecond : anchorFirst);
    anchorB = V4::from(swapped ? anchorFirst : anchorSecond);
}

void PointToPoint::setupRows(JointRowContext& c) {
    addAnchorBlock(c, JointBodies::of(*bodyA, *bodyB), anchorA, anchorB);
}

}  // namespace LyN::MotionLibrary
