#include "MotionLibrary/Joints/Constraint.h"

#include <algorithm>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/JointRows.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/MotWorld.h"

// Constraint (source): the joint base class and two joint kinds.
//   - Constraint::Constraint puts the two bodies in a pair's order (0x8777A0) and wakes them (0x916B30).
//   - linkConstraint, unlinkConstraint, joinsIslands: the joint in and out of its bodies' lists, the islands' test.
//   - PointToPoint::setupRows (0x936030): the anchor's 3D block.
//   - Hinge::setupRows (0x9358C0): the 5-DOF block, the two limit rows and the motor; Hinge::clampedTarget the
//     motor's target within the limits (0x8F0A40).
// Was: constraint.cpp, joint_point_to_point.cpp, JointHinge.cpp.
// Specified in docs/formats/motion_library.md 5.1, 5.2.

namespace LyN::MotionLibrary {

Constraint::Constraint(Body& first, Body* second) {
    // 0x8777A0: a moving body before a static one, else the lower serial first (the second only
    // when strictly lower)
    Body* orderedA = &first;
    Body* orderedB = second;

    if (second) {
        const bool firstMoves = first.proxy.movable();
        const bool secondMoves = second->proxy.movable();

        if (!firstMoves && secondMoves) {
            orderedA = second;
            orderedB = &first;
        } else if (firstMoves == secondMoves && second->proxy.serial < first.proxy.serial) {
            orderedA = second;
            orderedB = &first;
        }
    }

    bodyA = orderedA;
    bodyB = orderedB;
    serialA = orderedA->proxy.serial;
    serialB = orderedB ? orderedB->proxy.serial : 0;
    swapped = orderedA != &first;

    if (first.proxy.movable() && second && second->proxy.movable()) {
        first.activate();
        second->activate();
    }
}

void linkConstraint(Constraint& constraint) {
    constraint.bodyA->constraints.push_back(&constraint);

    if (constraint.bodyB) constraint.bodyB->constraints.push_back(&constraint);
}

void unlinkConstraint(Constraint& constraint) {
    for (Body* body : {constraint.bodyA, constraint.bodyB}) {
        if (!body) continue;

        auto found = std::find(body->constraints.begin(), body->constraints.end(), &constraint);
        if (found != body->constraints.end()) body->constraints.erase(found);
    }
}

bool joinsIslands(const Constraint& constraint) {
    if (!constraint.bodyA->enabled() || (constraint.bodyB && !constraint.bodyB->enabled())) return false;
    if (!constraint.bodyA->keyframed()) return true;

    return constraint.bodyB && constraint.bodyB->proxy.movable() && !constraint.bodyB->keyframed();
}

PointToPoint::PointToPoint(Body& first, Body* second, Vec3 anchorFirst, Vec3 anchorSecond) : Constraint(first, second) {
    anchorA = V4::from(swapped ? anchorSecond : anchorFirst);
    anchorB = V4::from(swapped ? anchorFirst : anchorSecond);
}

void PointToPoint::setupRows(JointRowContext& context) {
    addAnchorBlock(context, JointBodies::of(*bodyA, *bodyB), anchorA, anchorB);
}

namespace {

// A point's arm from the centre of mass, through the frame's rotation rows: (r0·offset.x + r1·offset.y) + r2·offset.z
V4 arm(const Frame& frame, V4 offset) {
    return (frame.r0 * offset.xxxx() + frame.r1 * offset.yyyy()) + frame.r2 * offset.zzzz();
}

}  // namespace

Hinge::Hinge(Body& first, Body* second, const HingeDesc& description) : Constraint(first, second), desc(description) {
    if (!swapped) return;

    std::swap(desc.anchorA, desc.anchorB);
    std::swap(desc.axisA, desc.axisB);
    std::swap(desc.secondaryA, desc.secondaryB);
}

f32 Hinge::clampedTarget() const {
    // The target raised to the minimum, then lowered to the maximum (each a comparison of the difference with 0)
    const f32 target = desc.motorTarget;
    f32 limited = desc.minLimit;

    if (!(limited - target >= 0.0f)) limited = target;

    return desc.maxLimit - limited >= 0.0f ? limited : desc.maxLimit;
}

// 0x9358C0. One routine of the exe: it stays whole because a cut changes how the compiler inlines the header's
// vector helpers, and this module's float order must match the exe's.
void Hinge::setupRows(JointRowContext& context) {
    const JointBodies bodies = JointBodies::of(*bodyA, *bodyB);
    const HingeDesc& hinge = desc;
    const M34 rotationA = bodies.fa.rotation();
    const M34 rotationB = bodies.fb.rotation();
    const V4 worldAnchorA = bodies.fa.apply(hinge.anchorA);
    const V4 worldAnchorB = bodies.fb.apply(hinge.anchorB);
    const V4 negArmA = -arm(bodies.fa, hinge.anchorA - bodies.comA);
    const V4 axisA = mulRows(rotationA, hinge.axisA);
    const V4 axisB = mulRows(rotationB, hinge.axisB);
    const V4 secondaryA = mulRows(rotationA, hinge.secondaryA);
    const V4 secondaryB = mulRows(rotationB, hinge.secondaryB);
    const V4 thirdA = cross4(axisA, secondaryA);
    const V4 biasScale = V4::splat(context.invH * context.beta.x);
    const V4 biasLinear = (worldAnchorA - worldAnchorB) * biasScale;
    const V4 axisError = cross4(axisB, axisA) * biasScale;
    const M34 basisA = transpose({V4{0, 0, 0, 0}, secondaryA, thirdA});

    // The block: the anchor's 3D rows and the two across the axis, their λ in the row from 0
    auto fillCommon = [&](auto& row) {
        row.body = bodies.ia;
        row.other = bodies.ib;
        row.bias = biasLinear;
        row.ta = basisA;
        row.biasAng = (basisA.r0 * axisError.xxxx() + basisA.r1 * axisError.yyyy()) + basisA.r2 * axisError.zzzz();
        row.lambdaAng = V4{0, 0, 0, 0};
    };

    if (bodies.bStatic) {
        HingeRow& row = context.rows.hinges.emplace_back();
        row.slot = context.s.nextSlot++;
        context.s.lambda.resize(context.s.nextSlot);
        row.ja = skewRows(negArmA);
        fillCommon(row);
    } else {
        HingeRow2& row = context.rows.hinges2.emplace_back();
        row.slot = context.s.nextSlot++;
        context.s.lambda.resize(context.s.nextSlot);
        row.jaB = skewRows(arm(bodies.fb, hinge.anchorB - bodies.comB));
        row.tb = transpose({V4{0, 0, 0, 0}, -secondaryA, -thirdA});
        row.jaA = skewRows(negArmA);
        fillCommon(row);
    }

    // The angle of B's secondary axis from A's about B's axis, its two limits (the sides swapped
    // with the bodies), the motor
    const V4 angle = angleAbout(axisB, secondaryA, secondaryB);
    const V4 minus{-1, -1, -1, -1};
    const V4 plus{1, 1, 1, 1};

    if (swapped) {
        addLimitRow(context, bodies, axisB, angle, minus, V4::splat(-hinge.minLimit));
        addLimitRow(context, bodies, axisB, angle, plus, V4::splat(hinge.maxLimit));
    } else {
        addLimitRow(context, bodies, axisB, angle, minus, V4::splat(hinge.maxLimit));
        addLimitRow(context, bodies, axisB, angle, plus, V4::splat(-hinge.minLimit));
    }

    if (hinge.motorMode == 0) return;

    f32 target = clampedTarget();
    if (swapped) target = -target;
    addMotorRow(context, bodies, hinge.motorMode, axisB, V4::splat(target), angle, V4::splat(hinge.maxVelocity),
                V4::splat(hinge.maxForce));

    // 0x8782E0(2) on body A in an island: the listeners' event 2, a wake (0x890C60)
    if (bodyA->island) {
        if (World* world = bodyA->world()) world->wakeBody(*bodyA);
    }
}

}  // namespace LyN::MotionLibrary
