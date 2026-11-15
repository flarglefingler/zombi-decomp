#include "mot/joints/joint_point_to_point.h"

#include "mot/body.h"
#include "mot/joints/joint_rows.h"

namespace mot {

PointToPoint::PointToPoint(Body& first, Body* second, Vec3 anchorFirst, Vec3 anchorSecond) : Constraint(first, second) {
    anchorA = V4::from(swapped ? anchorSecond : anchorFirst);
    anchorB = V4::from(swapped ? anchorFirst : anchorSecond);
}

void PointToPoint::setupRows(JointRowContext& c) {
    addAnchorBlock(c, JointBodies::of(*bodyA, *bodyB), anchorA, anchorB);
}

}  // namespace mot
