#include "MotionLibrary/Joints/JointRows.h"

#include <cmath>
#include <limits>

#include "CRuntime/Msvcr110.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/RigidBody.h"

// JointRows (source): the solver rows the joints' setups share, and the CCD constraint's rows.
//   - JointBodies::of reads a joint's two bodies (frames, centres of mass, island slots).
//   - addAnchorBlock, addLimitRow, addMotorRow, addOrientationMotor: each makes one row (a static B takes the
//     smaller row type, a moving B the one with both bodies' arms) and the next λ slot.
//   - CcdConstraint: the constructor puts the contact points in the bodies' frames (0x918AD0), setupRows makes the
//     normal row (0x937120).
// Was: joint_rows.cpp, joint_ccd.cpp.
// Specified in docs/formats/motion_library.md 5.2, 5.4 and 7.

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kMax = std::numeric_limits<f32>::max();  // 0xCB2290

// The orientation motor's bias is asin(vector part) × kOrientationGain × (kOrientationTurn × 1/h): the 0.4 and the −2
// of "× −0.8/h" (0xCB3800, 0xCB3990)
constexpr f32 kOrientationGain = 0.4f;
constexpr f32 kOrientationTurn = -2.0f;

// A point's arm from the centre of mass: (r0·offset.x + r1·offset.y) + r2·offset.z
V4 arm(const Frame& frame, V4 offset) {
    return (frame.r0 * offset.xxxx() + frame.r1 * offset.yyyy()) + frame.r2 * offset.zzzz();
}

V4 withW(V4 vector, f32 w) { return {vector.x, vector.y, vector.z, w}; }

u32 nextSlot(JointRowContext& context) {
    const u32 slot = context.s.nextSlot++;
    context.s.lambda.resize(context.s.nextSlot);

    return slot;
}

// A rotation's quaternion normalised by 1/√(((y² + x²) + z²) + w²)
Quaternion unitQuaternion(const Matrix3& matrix) {
    const Quaternion quaternion = quaternionOf(matrix);
    const f32 lengthSquared =
        ((quaternion.y * quaternion.y + quaternion.x * quaternion.x) + quaternion.z * quaternion.z) +
        quaternion.w * quaternion.w;
    const f32 inverseLength = 1.0f / std::sqrt(lengthSquared);

    return {quaternion.x * inverseLength, quaternion.y * inverseLength, quaternion.z * inverseLength,
            quaternion.w * inverseLength};
}

// asin of v clamped to [−1, 1] (−1 when −1 − v ≥ 0, then 1 when 1 − v < 0)
f32 clampedAsin(f32 value) {
    f32 clamped = (-1.0f - value >= 0.0f) ? -1.0f : value;
    if (!(1.0f - clamped >= 0.0f)) clamped = 1.0f;

    return LyN::CRuntime::libm_sse2_asinf(clamped);
}

}  // namespace

JointBodies JointBodies::of(const Body& bodyA, const Body& bodyB) {
    JointBodies bodies;
    bodies.fa = Frame::from(bodyA.transform());
    bodies.fb = Frame::from(bodyB.transform());
    bodies.comA = V4::from(static_cast<const RigidBody&>(bodyA).localCenterOfMass());
    bodies.bStatic = !bodyB.proxy.movable();
    if (!bodies.bStatic) bodies.comB = V4::from(static_cast<const RigidBody&>(bodyB).localCenterOfMass());
    bodies.ia = bodyA.islandSlot;
    bodies.ib = bodyB.islandSlot;

    return bodies;
}

M34 skewRows(V4 offset) {
    return {V4{0, offset.z, -offset.y, 0}, V4{-offset.z, 0, offset.x, 0}, V4{offset.y, -offset.x, 0, 0}};
}

void addAnchorBlock(JointRowContext& context, const JointBodies& bodies, V4 anchorA, V4 anchorB) {
    const V4 worldAnchorA = bodies.fa.apply(anchorA);
    const V4 worldAnchorB = bodies.fb.apply(anchorB);
    const V4 negArmA = -arm(bodies.fa, anchorA - bodies.comA);
    const V4 bias = withW((worldAnchorA - worldAnchorB) * (V4::splat(context.invH) * context.beta), kMax);

    if (bodies.bStatic) {
        BlockRow& row = context.rows.anchors.emplace_back();
        row.slot = nextSlot(context);
        row.body = bodies.ia;
        row.other = bodies.ib;
        row.bias = bias;
        row.ja = skewRows(negArmA);

        return;
    }

    BlockRow2& row = context.rows.anchors2.emplace_back();
    row.slot = nextSlot(context);
    row.jaB = skewRows(arm(bodies.fb, anchorB - bodies.comB));
    row.body = bodies.ia;
    row.other = bodies.ib;
    row.bias = bias;
    row.jaA = skewRows(negArmA);
}

void addLimitRow(JointRowContext& context, const JointBodies& bodies, V4 axis, V4 angle, V4 direction, V4 limit) {
    const V4 invH = V4::splat(context.invH);
    const V4 error = limit + angle * direction;
    const V4 errorPerStep = invH * error;
    const bool inside = 0.0f <= error.x && 0.0f <= error.y && 0.0f <= error.z && 0.0f <= error.w;
    const V4 bias = inside ? errorPerStep : context.beta * errorPerStep;

    if (bodies.bStatic) {
        NormalRow& row = context.rows.limits.emplace_back();
        row.slot = nextSlot(context);
        row.body = bodies.ia;
        row.other = bodies.ib;
        row.bias = bias;
        row.jl = V4{0, 0, 0, 0};
        row.ja = axis * direction;

        return;
    }

    NormalRow2& row = context.rows.limits2.emplace_back();
    row.slot = nextSlot(context);
    row.jaB = axis * -direction;
    row.body = bodies.ia;
    row.other = bodies.ib;
    row.bias = bias;
    row.jl = V4{0, 0, 0, 0};
    row.jaA = axis * direction;
}

void addMotorRow(JointRowContext& context, const JointBodies& bodies, u32 mode, V4 axis, V4 target, V4 angle,
                 V4 maxVelocity, V4 maxForce) {
    const V4 h = V4::splat(context.h);
    const V4 invH = V4::splat(context.invH);
    V4 velocity = target;

    if (mode != 2) velocity = min4(max4((target - angle) * invH, -maxVelocity), maxVelocity);

    const V4 bias = withW(-velocity, (maxForce * h).x);

    if (bodies.bStatic) {
        BoundedRow& row = context.rows.motors.emplace_back();
        row.slot = nextSlot(context);
        row.body = bodies.ia;
        row.other = bodies.ib;
        row.jl = V4{0, 0, 0, 0};
        row.ja = axis;
        row.bias = bias;

        return;
    }

    BoundedRow2& row = context.rows.motors2.emplace_back();
    row.jaB = -axis;
    row.slot = nextSlot(context);
    row.body = bodies.ia;
    row.other = bodies.ib;
    row.jl = V4{0, 0, 0, 0};
    row.jaA = axis;
    row.bias = bias;
}

// 0x9557D0. One routine of the exe: it stays whole because a cut changes how the compiler inlines the header's
// vector helpers, and this module's float order must match the exe's.
void addOrientationMotor(JointRowContext& context, const JointBodies& bodies, V4 maxVelocity, V4 maxForce,
                         const Matrix3& target, const Matrix3& relative, const M34& rotationA) {
    const V4 h = V4::splat(context.h);
    const V4 invH = V4::splat(context.invH);
    const M34 identity{V4{1, 0, 0, 0}, V4{0, 1, 0, 0}, V4{0, 0, 1, 0}};
    BlockRow* staticRow = nullptr;
    BlockRow2* movingRow = nullptr;

    if (bodies.bStatic) {
        staticRow = &context.rows.motors3.emplace_back();
    } else {
        movingRow = &context.rows.motors3_2.emplace_back();
        movingRow->jaB = {V4{-1, 0, 0, 0}, V4{0, -1, 0, 0}, V4{0, 0, -1, 0}};  // 0xCB2260
    }

    const u32 slot = nextSlot(context);

    // The rotation still to go: targetQuaternion ⊗ conj(relativeQuaternion), the relative rotation's and the target's
    // (its sign turned to the relative one's side)
    const Quaternion relativeQuaternion = unitQuaternion(relative);
    Quaternion targetQuaternion = unitQuaternion(target);
    const f32 sameSide = ((targetQuaternion.y * relativeQuaternion.y + targetQuaternion.x * relativeQuaternion.x) +
                          targetQuaternion.z * relativeQuaternion.z) +
                         targetQuaternion.w * relativeQuaternion.w;

    if (0.0f > sameSide) {
        targetQuaternion = {-targetQuaternion.x, -targetQuaternion.y, -targetQuaternion.z, -targetQuaternion.w};
    }

    // The conjugate of the relative quaternion, and the product (the target's w first)
    const f32 conjugateX = -relativeQuaternion.x;
    const f32 conjugateY = -relativeQuaternion.y;
    const f32 conjugateZ = -relativeQuaternion.z;
    const f32 conjugateW = relativeQuaternion.w;
    const f32 productX =
        targetQuaternion.w * conjugateX +
        ((targetQuaternion.z * conjugateY - targetQuaternion.y * conjugateZ) + targetQuaternion.x * conjugateW);
    const f32 productY =
        targetQuaternion.w * conjugateY +
        ((targetQuaternion.x * conjugateZ - targetQuaternion.z * conjugateX) + targetQuaternion.y * conjugateW);
    const f32 productZ =
        targetQuaternion.w * conjugateZ +
        ((targetQuaternion.y * conjugateX - targetQuaternion.x * conjugateY) + targetQuaternion.z * conjugateW);
    const f32 productW =
        targetQuaternion.w * conjugateW -
        ((targetQuaternion.y * conjugateY + targetQuaternion.x * conjugateX) + targetQuaternion.z * conjugateZ);
    const f32 inverseLength =
        1.0f / std::sqrt(((productX * productX + productY * productY) + productZ * productZ) + productW * productW);
    const V4 scale = V4::splat(kOrientationGain) * (V4::splat(kOrientationTurn) * invH);  // 0xCB3800, 0xCB3990
    V4 rotationError = V4{clampedAsin(inverseLength * productX), clampedAsin(inverseLength * productY),
                          clampedAsin(inverseLength * productZ), 0} *
                       scale;
    const V4 errorLength = sqrt4(dot4(rotationError, rotationError));

    if (maxVelocity.x < errorLength.x && maxVelocity.y < errorLength.y && maxVelocity.z < errorLength.z) {
        rotationError = (rotationError / errorLength) * maxVelocity;
    }

    const V4 bias = withW(mulRows(rotationA, rotationError), (maxForce * h).x);

    if (staticRow) {
        staticRow->slot = slot;
        staticRow->ja = identity;
        staticRow->bias = bias;
        staticRow->body = bodies.ia;
        staticRow->other = bodies.ib;
    } else {
        movingRow->slot = slot;
        movingRow->jaA = identity;
        movingRow->bias = bias;
        movingRow->body = bodies.ia;
        movingRow->other = bodies.ib;
    }
}

CcdConstraint::CcdConstraint(Body& body, Body& hit, Vec3 point, Vec3 contactNormal, f32 separation)
    : Constraint(body, &hit) {
    // 0x918AD0: P (w cleared), N and d as the pass hands them (0x90E4F0 masks the vectors, the
    // distance is splat); with `body` first the normal is −N, B = the hit body's point is P and A's
    // is P + N·d; swapped (the hit body first) the normal is N, A's point P and B's P + N·d
    const V4 hitPoint = V4::from(point);
    const V4 castNormal = V4::from(contactNormal);
    const V4 castPoint = hitPoint + castNormal * V4::splat(separation);

    if (!swapped) {
        normal = -castNormal;
        pointA = castPoint;
        pointB = hitPoint;
    } else {
        normal = castNormal;
        pointA = hitPoint;
        pointB = castPoint;
    }

    // Into the bodies' frames (0x918B62): each row of the rotation dotted with the point less the
    // translation, (y + x) + z
    auto toLocal = [](const Body& ownerBody, V4 worldPoint) {
        const Transform& transform = ownerBody.transform();
        const M34 rotation{V4::from(transform.x), V4::from(transform.y), V4::from(transform.z)};

        return rowDots(rotation, worldPoint - V4::from(transform.t));
    };

    pointA = toLocal(*bodyA, pointA);
    pointB = toLocal(*bodyB, pointB);
}

namespace {

// 0x90A210: the body's rotation rows and its centre of mass in the world
struct MassFrame {
    M34 rotation;
    V4 centreOfMass;
};

MassFrame massFrame(const RigidBody& body) {
    const Transform& transform = body.transform();
    const V4 localCentre = V4::from(body.localCenterOfMass());
    const V4 x = V4::from(transform.x);
    const V4 y = V4::from(transform.y);
    const V4 z = V4::from(transform.z);

    return {{x, y, z},
            ((y * localCentre.yyyy() + x * localCentre.xxxx()) + z * localCentre.zzzz()) + V4::from(transform.t)};
}

}  // namespace

// 0x937120. One routine of the exe: it stays whole because a cut changes how the compiler inlines the header's
// vector helpers, and this module's float order must match the exe's.
void CcdConstraint::setupRows(JointRowContext& context) {
    // 0x937120: the contact point on each body; A's arm rA from its centre of mass, B's (a moving
    // body) rB; the gap Δ = (B's point) − (A's point); the relative velocity u; the row
    //   bias = ((Δ·−n) + allowed penetration)·−(1/h), with no restitution (the contacts' bias with the
    //   restitution 0 and its cut 0: 0x937543's selects), Jl = −n, JaA = (Δ/2 + rA) × −n, and for a
    //   moving B JaB = −n × (rB − Δ/2). A static B is type 2 and takes the next slot of S+0xA4, a moving
    //   one type 3 (S+0xA8); the slot is the next λ block (S+0x178), zeroed; the patch pointer null.
    // The names: armA, armB are rA, rB; relativeVelocity is u; gap is Δ; the normal is n.
    SolverState& solver = context.s;
    const auto& rigidA = static_cast<const RigidBody&>(*bodyA);
    const bool bMoves = bodyB->proxy.movable();
    const MassFrame frameA = massFrame(rigidA);
    const V4 velocityA = V4::from(rigidA.linearVelocity);
    const V4 angularVelocityA = V4::from(rigidA.angularVelocity);
    const V4 localCentreA = V4::from(rigidA.localCenterOfMass());
    const V4 armA = mulRows(frameA.rotation, pointA - localCentreA);
    const V4 negInvH = V4::splat(-context.invH);
    const V4 allowedPenetration = V4::splat(context.allowedPenetration);
    V4 pointVelocityB{0, 0, 0, 0};
    V4 worldPointB;
    V4 armB;

    if (bMoves) {
        const auto& rigidB = static_cast<const RigidBody&>(*bodyB);
        const MassFrame frameB = massFrame(rigidB);
        armB = mulRows(frameB.rotation, pointB - V4::from(rigidB.localCenterOfMass()));
        pointVelocityB = cross4(V4::from(rigidB.angularVelocity), armB) + V4::from(rigidB.linearVelocity);
        worldPointB = frameB.centreOfMass + armB;
    } else {
        const Frame frameB = Frame::from(bodyB->transform());
        worldPointB = frameB.t + mulRows(frameB.rotation(), pointB);
    }

    const V4 relativeVelocity = pointVelocityB - (cross4(angularVelocityA, armA) + velocityA);
    const V4 gap = worldPointB - (frameA.centreOfMass + armA);
    const V4 halfGap = V4::splat(0.5f) * gap;
    const V4 normalAB = normal;
    const V4 negNormal = -normalAB;
    const V4 depth = dot4(gap, negNormal);
    const V4 normalVelocity = dot4(normalAB, relativeVelocity);
    const V4 baumgarte = (depth + allowedPenetration) * negInvH;
    const V4 zero = V4::splat(0.0f);
    const V4 restitutionBias = selectLess(normalVelocity - zero, zero, normalVelocity * zero, zero);
    const V4 bias = selectLess(abs4(baumgarte) - abs4(restitutionBias), zero, restitutionBias, baumgarte);
    const u32 slot = solver.nextSlot++;

    solver.lambda.resize(solver.nextSlot);

    if (bMoves) {
        NormalRow2& row = context.rows.ccd2.emplace_back();
        row.body = rigidA.islandSlot;
        row.other = bodyB->islandSlot;
        row.slot = slot;
        row.bias = bias;
        row.jl = negNormal;
        row.jaA = cross4(halfGap + armA, negNormal);
        row.jaB = cross4(negNormal, armB - halfGap);
        row.patch = nullptr;
    } else {
        NormalRow& row = context.rows.ccd.emplace_back();
        row.body = rigidA.islandSlot;
        row.other = bodyB->islandSlot;
        row.slot = slot;
        row.bias = bias;
        row.jl = negNormal;
        row.ja = cross4(halfGap + armA, negNormal);
        row.patch = nullptr;
    }
}

}  // namespace LyN::MotionLibrary
