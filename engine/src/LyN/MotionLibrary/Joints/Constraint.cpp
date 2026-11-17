#include "MotionLibrary/Joints/Constraint.h"

#include <algorithm>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/JointRows.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/MotWorld.h"

// Constraint (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   constraint.cpp                    (no class of its own)
//   joint_point_to_point.cpp          (no class of its own)
//   JointHinge.cpp                    (no class of its own)

namespace LyN::MotionLibrary {

Constraint::Constraint(Body& first, Body* second) {
    // 0x8777A0: a moving body before a static one, else the lower serial first (the second only
    // when strictly lower)
    Body* a = &first;
    Body* b = second;
    if (second) {
        const bool firstMoves = first.proxy.movable(), secondMoves = second->proxy.movable();
        if (!firstMoves && secondMoves) {
            a = second;
            b = &first;
        } else if (firstMoves == secondMoves && second->proxy.serial < first.proxy.serial) {
            a = second;
            b = &first;
        }
    }

    bodyA = a;
    bodyB = b;
    serialA = a->proxy.serial;
    serialB = b ? b->proxy.serial : 0;
    swapped = a != &first;
    if (first.proxy.movable() && second && second->proxy.movable()) {
        first.activate();
        second->activate();
    }
}

void linkConstraint(Constraint& c) {
    c.bodyA->constraints.push_back(&c);
    if (c.bodyB) c.bodyB->constraints.push_back(&c);
}

void unlinkConstraint(Constraint& c) {
    for (Body* b : {c.bodyA, c.bodyB}) {
        if (!b) continue;
        auto it = std::find(b->constraints.begin(), b->constraints.end(), &c);
        if (it != b->constraints.end()) b->constraints.erase(it);
    }
}

bool joinsIslands(const Constraint& c) {
    if (!c.bodyA->enabled() || (c.bodyB && !c.bodyB->enabled())) return false;
    if (!c.bodyA->keyframed()) return true;
    return c.bodyB && c.bodyB->proxy.movable() && !c.bodyB->keyframed();
}

PointToPoint::PointToPoint(Body& first, Body* second, Vec3 anchorFirst, Vec3 anchorSecond) : Constraint(first, second) {
    anchorA = V4::from(swapped ? anchorSecond : anchorFirst);
    anchorB = V4::from(swapped ? anchorFirst : anchorSecond);
}

void PointToPoint::setupRows(JointRowContext& c) {
    addAnchorBlock(c, JointBodies::of(*bodyA, *bodyB), anchorA, anchorB);
}

namespace {

V4 arm(const Frame& f, V4 d) { return (f.r0 * d.xxxx() + f.r1 * d.yyyy()) + f.r2 * d.zzzz(); }

}  // namespace

Hinge::Hinge(Body& first, Body* second, const HingeDesc& d) : Constraint(first, second), desc(d) {
    if (!swapped) return;
    std::swap(desc.anchorA, desc.anchorB);
    std::swap(desc.axisA, desc.axisB);
    std::swap(desc.secondaryA, desc.secondaryB);
}

f32 Hinge::clampedTarget() const {
    const f32 t = desc.motorTarget;
    f32 v = desc.minLimit;
    if (!(v - t >= 0.0f)) v = t;
    return desc.maxLimit - v >= 0.0f ? v : desc.maxLimit;
}

void Hinge::setupRows(JointRowContext& c) {
    const JointBodies j = JointBodies::of(*bodyA, *bodyB);
    const HingeDesc& d = desc;
    const M34 ra = j.fa.rotation(), rb = j.fb.rotation();
    const V4 pA = j.fa.apply(d.anchorA);
    const V4 pB = j.fb.apply(d.anchorB);
    const V4 negArmA = -arm(j.fa, d.anchorA - j.comA);
    const V4 axisA = mulRows(ra, d.axisA);
    const V4 axisB = mulRows(rb, d.axisB);
    const V4 secA = mulRows(ra, d.secondaryA);
    const V4 secB = mulRows(rb, d.secondaryB);
    const V4 third = cross4(axisA, secA);
    const V4 k = V4::splat(c.invH * c.beta.x);
    const V4 biasLinear = (pA - pB) * k;
    const V4 axisError = cross4(axisB, axisA) * k;
    const M34 ta = transpose({V4{0, 0, 0, 0}, secA, third});

    // The block: the anchor's 3D rows and the two across the axis, their λ in the row from 0
    auto common = [&](auto& r) {
        r.body = j.ia;
        r.other = j.ib;
        r.bias = biasLinear;
        r.ta = ta;
        r.biasAng = (ta.r0 * axisError.xxxx() + ta.r1 * axisError.yyyy()) + ta.r2 * axisError.zzzz();
        r.lambdaAng = V4{0, 0, 0, 0};
    };

    if (j.bStatic) {
        HingeRow& r = c.rows.hinges.emplace_back();
        r.slot = c.s.nextSlot++;
        c.s.lambda.resize(c.s.nextSlot);
        r.ja = skewRows(negArmA);
        common(r);
    } else {
        HingeRow2& r = c.rows.hinges2.emplace_back();
        r.slot = c.s.nextSlot++;
        c.s.lambda.resize(c.s.nextSlot);
        r.jaB = skewRows(arm(j.fb, d.anchorB - j.comB));
        r.tb = transpose({V4{0, 0, 0, 0}, -secA, -third});
        r.jaA = skewRows(negArmA);
        common(r);
    }

    // The angle of B's secondary axis from A's about B's axis, its two limits (the sides swapped
    // with the bodies), the motor
    const V4 angle = angleAbout(axisB, secA, secB);
    const V4 minus{-1, -1, -1, -1}, plus{1, 1, 1, 1};
    if (swapped) {
        addLimitRow(c, j, axisB, angle, minus, V4::splat(-d.minLimit));
        addLimitRow(c, j, axisB, angle, plus, V4::splat(d.maxLimit));
    } else {
        addLimitRow(c, j, axisB, angle, minus, V4::splat(d.maxLimit));
        addLimitRow(c, j, axisB, angle, plus, V4::splat(-d.minLimit));
    }

    if (d.motorMode == 0) return;
    f32 target = clampedTarget();
    if (swapped) target = -target;
    addMotorRow(c, j, d.motorMode, axisB, V4::splat(target), angle, V4::splat(d.maxVelocity), V4::splat(d.maxForce));

    // 0x8782E0(2) on body A in an island: the listeners' event 2, a wake (0x890C60)
    if (bodyA->island)
        if (World* w = bodyA->world()) w->wakeBody(*bodyA);
}

}  // namespace LyN::MotionLibrary
