#include "Motion/PhysicsBody.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Gear/Logging/NanTrace.h"
#include "CRuntime/Msvcr110.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/MotWorld.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsWorld.h"
#include "Math/Matrices.h"
#include "Math/Float.h"
#include "Math/Vectors.h"
#include "Objects/GameObject.h"

// PhysicsBody (source): the engine's body wrapper (0x7237B0) and the box query it makes of itself.
//   The setters and getters forward to the library body (velocities, mass, damping, matrix, sleep thresholds);
//   the keyframed drive (0x7267B0, 0x7264D0), the shot impulses (0x7247C0, 0x724660), the flag setters and the
//   world's body lists (0x729E10), the contact and overlap reports (0x7995B0, 0x799780), the move modes (0x729880)
//   and the pairs it ignores while overlapped (0x726080, 0x72A600) are the exe's. BodyBoxQuery is 0x723750.
// Was: physics_body.cpp (PhysicsBody), physics_body_ignore.cpp (ignoreOverlappedBodies, enableWhenApart),
// body_box_query.cpp (BodyBoxQuery).
// Specified by docs/formats/motion.md 4.2 (the body), 4.3 (the keyframed drive), 4.7 (contacts), 4.8 (overlaps).
// Built with -ffp-contract=off: the float expressions keep the exe's shape and order (the `fp contract` pragmas stay).

namespace LyN::Motion {

namespace {

// The damping's log scale (0x724D90): the library's damping is 1 - 10^(-6 * clamp(d, 0, 1))
constexpr f32 kDampingBase = 10.0f;
constexpr f32 kDampingExponentScale = -6.0f;

// A body's mass density as the engine reports it (0x729040, 0x7257D0): the density is in 1000 kg/m^3, and 0.05 is
// what a body without a volume reports
constexpr f32 kDensityToMass = 1000.0f;
constexpr f32 kDensityWithoutVolume = 0.05f;

// The library's sleep state of a body (the proxy's state, +0x4B & 0xF): 2 is asleep
constexpr int kSleepStateAsleep = 2;

// The index of each sleep threshold in the library body and in the zone's kept copy (+0xA4 .. +0xAC)
constexpr int kSleepThresholdLinearVelocity = 0;   // 0x729B50
constexpr int kSleepThresholdAngularVelocity = 1;  // 0x729AD0
constexpr int kSleepThresholdStillDuration = 2;    // 0x729BD0

// The keyframed drive's float constants (0x7267B0), kept as the exe's bits
// 1e-4: a row's x, y, z this close is at the target
constexpr f32 kAtTargetTolerance = std::bit_cast<f32>(0x38D1B717u);
// 1e-3: a velocity lane above this is stopped
constexpr f32 kStillSpeed = std::bit_cast<f32>(0x3A83126Fu);
// pi / 2, the asin's start (0xBB8780's polynomial)
constexpr f32 kHalfPi = std::bit_cast<f32>(0x3FC90FDBu);
// the q lane's sign ORed into the asin
constexpr u32 kSignBit = 0x80000000u;

// A shot's impulse scaled by the body's mass (0x7247C0): x m / sqrt((1 * 1 - m) * 0.4 + m)
constexpr f32 kShotMassWeight = 0.4f;

// The point a shot hits, moved toward the centre of mass (0x724660): p * 0.39999998 + c * 0.6
constexpr f32 kShotPointKeep = 0.39999998f;
constexpr f32 kShotPointToCentre = 0.6f;

// A parent joint's motor modes (0x726230, 0x728FC0 -> 0x729810): a hinge in mode 1 is motorised, in 0 it is not
constexpr u32 kHingeModeFree = 0;
constexpr u32 kHingeModeMotor = 1;

// The move modes (0x729880, 0x725B60)
constexpr u32 kMoveModeLimp = 0;  // keyframed off, the parent's motor off
constexpr u32 kMoveModeKeyframed = 1;  // keyframed on, the parent's motor off
constexpr u32 kMoveModePowered = 2;  // keyframed off, the parent's motor on
constexpr u32 kMoveModeStatic = 3;  // a static body

// How many hits the Main World query keeps for the bodies a box overlaps (0xC94640: room for 20)
constexpr i32 kOverlapQueryMaxHits = 0x14;

// The box query's mask (0x724BB0): 0x1000 only, and 0x20000 with it when a shape of the body is in one of two groups
constexpr u32 kQueryMaskBase = 0x1000;
constexpr u32 kQueryMaskExtra = 0x20000;
constexpr u32 kQueryExtraGroupFirst = 0xC;  // [I] group 12: its meaning isn't traced (the shape's vt+0x38)
constexpr u32 kQueryExtraGroupSecond = 1;  // [I] group 1: as above

// 0x724D90: the library's damping from the engine's log-scale one: 1 − 10^(−6·b), b = (1 − d ≥ 0)
// ? (d − 0 ≥ 0 ? d : 0) : 1
f32 dampingToLibrary(f32 damping) {
    const f32 nonNegative = (damping - 0.0f >= 0.0f) ? damping : 0.0f;
    const f32 clamped = (1.0f - damping >= 0.0f) ? nonNegative : 1.0f;

    return 1.0f - LyN::CRuntime::libm_sse2_powf(kDampingBase, kDampingExponentScale * clamped);
}

}  // namespace

PhysicsBody::PhysicsBody(std::unique_ptr<LyN::MotionLibrary::Body> library, PhysicsEntity& entity)
    : library_(std::move(library)), entity_(entity) {
    library_->userData = this;
}

PhysicsBody::~PhysicsBody() = default;

LyN::MotionLibrary::RigidBody* PhysicsBody::rigid() {
    return library_->kind() == LyN::MotionLibrary::Body::kRigid
               ? static_cast<LyN::MotionLibrary::RigidBody*>(library_.get())
               : nullptr;
}

u32 PhysicsBody::index() const { return library_->indexInEntity; }

bool PhysicsBody::isStatic() const { return library_->isStatic(); }

void PhysicsBody::setLinearVelocity(Gear::Vec3 velocity, bool wake) {
    // 0x729610 -> 0x880100
    LyN::MotionLibrary::RigidBody* rigidBody = rigid();
    if (!rigidBody) return;
    if (rigidBody->proxy.state != kSleepStateAsleep || wake) rigidBody->linearVelocity = velocity;

    if (wake) {
        if (LyN::MotionLibrary::World* world = rigidBody->world()) world->wakeBody(*rigidBody);
    }
}

void PhysicsBody::setAngularVelocity(Gear::Vec3 velocity, bool wake) {
    // 0x728F50 -> 0x87FFF0
    LyN::MotionLibrary::RigidBody* rigidBody = rigid();
    if (!rigidBody) return;
    if (rigidBody->proxy.state != kSleepStateAsleep || wake) rigidBody->angularVelocity = velocity;

    if (wake) {
        if (LyN::MotionLibrary::World* world = rigidBody->world()) world->wakeBody(*rigidBody);
    }
}

Gear::Vec3 PhysicsBody::linearVelocity() const {
    const auto* rigidBody = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return rigidBody ? rigidBody->linearVelocity : Gear::Vec3{};
}

Gear::Vec3 PhysicsBody::angularVelocity() const {
    const auto* rigidBody = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return rigidBody ? rigidBody->angularVelocity : Gear::Vec3{};
}

void PhysicsBody::setMass(f32 newMass) {
    // 0x7296B0 -> 0x880160 (then the .mtn body's mass and density read back, 0x72A450, 0x72A250)
    if (LyN::MotionLibrary::RigidBody* rigidBody = rigid()) rigidBody->setMass(newMass);
}

f32 PhysicsBody::mass() const {
    const auto* rigidBody = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return rigidBody ? rigidBody->mass() : 0.0f;
}

void PhysicsBody::setDensity(f32 density) {
    // 0x729040: vt+0x40(density × 1000 × vt+0x50)
    setMass((density * kDensityToMass) * volume());
}

f32 PhysicsBody::density() const {
    // 0x7257D0
    const f32 bodyVolume = volume();
    if (bodyVolume == 0.0f) return kDensityWithoutVolume;

    return mass() / (bodyVolume * kDensityToMass);
}

f32 PhysicsBody::volume() const {
    const auto* rigidBody = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return rigidBody ? rigidBody->volume() : 0.0f;
}

void PhysicsBody::setLocalCenterOfMass(Gear::Vec3 centre) {
    // 0x729650 -> 0x880050
    if (LyN::MotionLibrary::RigidBody* rigidBody = rigid()) {
        rigidBody->setLocalCenterOfMass(centre);
        if (LyN::MotionLibrary::World* world = rigidBody->world()) world->wakeBody(*rigidBody);
    }
}

void PhysicsBody::setAutomaticCenterOfMass() {
    // 0x728B60 -> 0x87FFA0: the centre from the shapes (0x8EC9A0) [I: without the inertia's update,
    // as the library function does]
    if (LyN::MotionLibrary::RigidBody* rigidBody = rigid()) {
        rigidBody->recomputeCenterOfMass();
        if (LyN::MotionLibrary::World* world = rigidBody->world()) world->wakeBody(*rigidBody);
    }
}

void PhysicsBody::setLinearDamping(f32 damping) {
    // 0x729520: in a floating zone only kept (+0x9C); else 0x729580: +0x18, +0x1C, +0x20, the
    // library's (0x8800D0). (The .mtn body's read-back, 0x72A400, isn't mirrored: T51 (5))
    if (floatingZone) {
        savedLinearDamping = damping;
        return;
    }

    linearDamping_[0] = linearDamping_[1] = linearDamping_[2] = damping;
    if (LyN::MotionLibrary::RigidBody* rigidBody = rigid()) {
        const f32 libraryDamping = dampingToLibrary(damping);
        rigidBody->linearDamping[0] = rigidBody->linearDamping[1] = rigidBody->linearDamping[2] = libraryDamping;
    }
}

void PhysicsBody::setLinearDampingAxes(f32 x, f32 y, f32 z) {
    // 0x79C640: +0x18, +0x1C, +0x20, the library's per axis (0x8800C0 -> 0x87FA20) unless static
    linearDamping_[0] = x;
    linearDamping_[1] = y;
    linearDamping_[2] = z;
    if (LyN::MotionLibrary::RigidBody* rigidBody = rigid()) {
        rigidBody->linearDamping[0] = dampingToLibrary(x);
        rigidBody->linearDamping[1] = dampingToLibrary(y);
        rigidBody->linearDamping[2] = dampingToLibrary(z);
    }
}

void PhysicsBody::setAngularDamping(f32 damping) {
    // 0x728EC0: in a floating zone only kept (+0xA0); else +0x24, the library's (0x87FFD0)
    if (floatingZone) {
        savedAngularDamping = damping;
        return;
    }

    angularDamping_ = damping;
    if (LyN::MotionLibrary::RigidBody* rigidBody = rigid()) rigidBody->angularDamping = dampingToLibrary(damping);
}

void PhysicsBody::setMatrix(const Gear::Mat4& worldMatrix) {
    // 0x729CB0: 0x79FA10, then 0x878CC0 (the library's vt+0x48 and the wake)
    Gear::nanTraceCheck("PhysicsBody::setMatrix", worldMatrix.m, 16);
    library_->setTransform(LyN::MotionLibrary::Transform::fromMat4(worldMatrix));
    if (LyN::MotionLibrary::World* world = library_->world()) world->wakeBody(*library_);
}

Gear::Mat4 PhysicsBody::matrix() const {
    // 0x725F00: 0x878A60 then 0x79F3A0 (the w column 0, 0, 0, 1)
    return library_->transform().toMat4();
}

Gear::Vec3 PhysicsBody::position() const { return library_->transform().t; }

void PhysicsBody::setPosition(Gear::Vec3 newPosition) {
    // 0x729950 -> 0x878C90
    LyN::MotionLibrary::Transform transform = library_->transform();
    transform.t = newPosition;
    library_->setTransform(transform);
    if (LyN::MotionLibrary::World* world = library_->world()) world->wakeBody(*library_);
}

Gear::Vec3 PhysicsBody::localCenterOfMass() const {
    // 0x725AB0: a static body's is the zero vector (DAT_00DB932C)
    const auto* rigidBody = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return rigidBody ? rigidBody->localCenterOfMass() : Gear::Vec3{};
}

// The matrices' lanes below are Gear::Mat4's rows: m[0..2] the X row, m[4..6] Y, m[8..10] Z, m[12..14] the translation.
PhysicsBody::Drive PhysicsBody::driveVelocities(const Gear::Mat4& current, const Gear::Mat4& target,
                                                Gear::Vec3 centreOfMass, f32 dt) {
    // 0x7267B0's arithmetic. 1/dt: rcpps, then two Newton steps (the second's r scaled by the
    // table's 1.0 first)
    const f32 estimate = LyN::Math::rcpps(dt);
    const f32 newtonStep = estimate - estimate * (estimate * dt - 1.0f);
    const f32 newtonScaled = newtonStep * 1.0f;
    const f32 reciprocalDt = newtonScaled - newtonScaled * (newtonStep * dt - 1.0f);

    // The centres of mass in the world: ((r0·c.x + t) + r1·c.y) + r2·c.z, lane by lane
    auto worldCentre = [&](const Gear::Mat4& matrix, int i) {
        return ((matrix.m[i] * centreOfMass.x + matrix.m[12 + i]) + matrix.m[4 + i] * centreOfMass.y) +
               matrix.m[8 + i] * centreOfMass.z;
    };

    Drive drive;
    drive.linearVelocity = {(worldCentre(target, 0) - worldCentre(current, 0)) * reciprocalDt,
                            (worldCentre(target, 1) - worldCentre(current, 1)) * reciprocalDt,
                            (worldCentre(target, 2) - worldCentre(current, 2)) * reciprocalDt};

    // The rotation still to go: q = a ⊗ conj(q_current), a the target's quaternion turned to the
    // current one's side (negated when (x + z) + (y + w) of their products isn't positive)
    const LyN::Math::Quat4 currentQuat = LyN::Math::matrixToQuat(current);
    LyN::Math::Quat4 targetQuat = LyN::Math::matrixToQuat(target);
    const f32 dot = (targetQuat.x * currentQuat.x + targetQuat.z * currentQuat.z) +
                    (targetQuat.y * currentQuat.y + targetQuat.w * currentQuat.w);

    if (dot <= 0.0f) targetQuat = {-targetQuat.x, -targetQuat.y, -targetQuat.z, -targetQuat.w};
    const f32 conjugateX = -currentQuat.x, conjugateY = -currentQuat.y, conjugateZ = -currentQuat.z,
              conjugateW = currentQuat.w;
    const f32 turn[3] = {(targetQuat.x * conjugateW - targetQuat.z * conjugateY) +
                             (targetQuat.w * conjugateX + targetQuat.y * conjugateZ),
                         (targetQuat.y * conjugateW - targetQuat.x * conjugateZ) +
                             (targetQuat.w * conjugateY + targetQuat.z * conjugateX),
                         (targetQuat.z * conjugateW - targetQuat.y * conjugateX) +
                             (targetQuat.w * conjugateZ + targetQuat.x * conjugateY)};

    // Each lane's asin: π/2 − √(1 − |q|)·P(|q|) (Math/Float.h), q's sign bit ORed in; ω = 2·asin·(1/dt)
    // as asin·(1/dt) + asin·(1/dt)
    f32 angular[3];
    for (int i = 0; i < 3; i++) {
        const f32 magnitude = std::fabs(turn[i]);
        const f32 arcSine = kHalfPi - LyN::Math::sqrtOneMinus(magnitude) * LyN::Math::acosPoly(magnitude);
        const f32 signedArcSine =
            std::bit_cast<f32>(std::bit_cast<u32>(arcSine) | (std::bit_cast<u32>(turn[i]) & kSignBit));
        const f32 scaled = signedArcSine * reciprocalDt;

        angular[i] = scaled + scaled;
    }

    drive.angularVelocity = {angular[0], angular[1], angular[2]};
    drive.linearSpeedSquared =
        drive.linearVelocity.x * drive.linearVelocity.x +
        (drive.linearVelocity.y * drive.linearVelocity.y + drive.linearVelocity.z * drive.linearVelocity.z);
    drive.angularSpeedSquared =
        drive.angularVelocity.x * drive.angularVelocity.x +
        (drive.angularVelocity.y * drive.angularVelocity.y + drive.angularVelocity.z * drive.angularVelocity.z);

    return drive;
}

void PhysicsBody::driveTo(const Gear::Mat4& target, f32 dt, f32 maxLinear, f32 maxAngular) {
    // 0x7267B0: the velocities read first (vt+0x24, +0x2C)
    const Gear::Mat4 current = physicsMatrix();
    const Gear::Vec3 currentLinear = linearVelocity(), currentAngular = angularVelocity();

    // At the target: each row's x, y and z within 1e−4 (CMPLEPS on the ANDNPS'd differences;
    // PSLLDQ, PCMPEQD, MOVMSKPS 0xF leave the w lanes out)
    bool atTarget = true;
    for (int row = 0; row < 4; row++) {
        for (int i = 0; i < 3; i++) {
            if (!(std::fabs(current.m[4 * row + i] - target.m[4 * row + i]) <= kAtTargetTolerance)) atTarget = false;
        }
    }

    if (atTarget) {
        // Still moving faster than 1e−3 on a lane: stopped (the zero vector DAT_00DB932C, woken)
        auto moving = [&](Gear::Vec3 velocity) {
            return !(std::fabs(velocity.x) <= kStillSpeed && std::fabs(velocity.y) <= kStillSpeed &&
                     std::fabs(velocity.z) <= kStillSpeed);
        };

        if (moving(currentLinear)) setLinearVelocity({}, true);
        if (moving(currentAngular)) setAngularVelocity({}, true);
        return;
    }

    const Drive drive = driveVelocities(current, target, localCenterOfMass(), dt);

    // COMISS: a NaN passes both tests
    if (drive.linearSpeedSquared >= maxLinear * maxLinear || drive.angularSpeedSquared >= maxAngular * maxAngular) {
        teleport(target);  // 0x729C50
        return;
    }

    setLinearVelocity(drive.linearVelocity, true);  // vt+0x20
    setAngularVelocity(drive.angularVelocity, true);  // vt+0x28
}

void PhysicsBody::driveParentMotor(const Gear::Mat4& motorTarget) {
    // 0x7264D0: the parent joint's kind (vt+4)
    if (!parentJoint) return;
    const u32 kind = parentJoint->kind();

    if (kind == LyN::MotionLibrary::Constraint::kHinge) {
        // The library's description as given (0x87C5E0: its parts unswapped): the base's secondary
        // axis, the attached one's through m ((r1·b.y + r0·b.x) + r2·b.z), the base's axis
        const auto& hinge = static_cast<const LyN::MotionLibrary::Hinge&>(parentJoint->library());
        const LyN::MotionLibrary::V4 secBase = hinge.swapped ? hinge.desc.secondaryB : hinge.desc.secondaryA;
        const LyN::MotionLibrary::V4 secAttached = hinge.swapped ? hinge.desc.secondaryA : hinge.desc.secondaryB;
        const LyN::MotionLibrary::V4 axisBase = hinge.swapped ? hinge.desc.axisB : hinge.desc.axisA;
        Gear::Vec3 attachedThroughMatrix;

        for (int i = 0; i < 3; i++) {
            (&attachedThroughMatrix.x)[i] = (motorTarget.m[4 + i] * secAttached.y + motorTarget.m[i] * secAttached.x) +
                                            motorTarget.m[8 + i] * secAttached.z;
        }

        const f32 angle = LyN::Math::vecAngle({secBase.x, secBase.y, secBase.z}, attachedThroughMatrix,
                                              {axisBase.x, axisBase.y, axisBase.z});
        parentJoint->setHingeTarget(angle);  // vt+0x24
    } else if (kind == LyN::MotionLibrary::Constraint::kSpherical) {
        parentJoint->setSphericalTarget(motorTarget);  // vt+0x18
    }
}

void PhysicsBody::setGravityDisabled(bool on) {
    if (!isStatic()) library_->setGravityDisabled(on);
}

void PhysicsBody::setCanSleep(bool on) {
    if (!isStatic()) library_->setCanSleep(on);
}

bool PhysicsBody::canSleep() const { return library_->canSleep(); }

void PhysicsBody::setSleepingLinearVelocity(f32 speed) {
    // 0x729B50: in a floating zone only kept (+0xA4)
    if (floatingZone)
        savedSleeping[kSleepThresholdLinearVelocity] = speed;
    else if (LyN::MotionLibrary::RigidBody* rigidBody = rigid())
        rigidBody->sleepThresholds[kSleepThresholdLinearVelocity] = speed;  // 0x8801B0 -> 0x87F7F0
}

void PhysicsBody::setSleepingAngularVelocity(f32 speed) {
    // 0x729AD0: in a floating zone only kept (+0xA8)
    if (floatingZone)
        savedSleeping[kSleepThresholdAngularVelocity] = speed;
    else if (LyN::MotionLibrary::RigidBody* rigidBody = rigid())
        rigidBody->sleepThresholds[kSleepThresholdAngularVelocity] = speed;  // 0x880190 -> 0x87F6E0
}

void PhysicsBody::setSleepingStillDuration(f32 duration) {
    // 0x729BD0: in a floating zone only kept (+0xAC)
    if (floatingZone)
        savedSleeping[kSleepThresholdStillDuration] = duration;
    else if (LyN::MotionLibrary::RigidBody* rigidBody = rigid())
        rigidBody->sleepThresholds[kSleepThresholdStillDuration] = duration;  // 0x8801D0 -> 0x87F910
}

f32 PhysicsBody::sleepingThreshold(u32 thresholdIndex) const {
    // 0x87FD90 / 0x87FD50 / 0x87FDC0: the library's (−1 without its own); 0 for a static body
    const auto* rigidBody = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return rigidBody ? rigidBody->sleepThresholds[thresholdIndex] : 0.0f;
}

bool PhysicsBody::asleep() const { return !isStatic() && library_->proxy.state == kSleepStateAsleep; }

void PhysicsBody::setEnabled(bool on) {
    // 0x729120
    if (on == enabled()) return;
    flags = on ? flags | kFlagEnabled : flags & ~kFlagEnabled;
    if (motionBody) motionBody->enableWriteBack();  // 0x72A2A0
    updateActive();
}

// A function that mirrors one exe routine (0x7247C0), in a unit built without fused multiply-add: kept whole.
Gear::Vec3 PhysicsBody::shotImpulse(Gear::Vec3 impulse) const {
    // 0x7247C0, in its order
#pragma clang fp contract(off)
    const f32 bodyMass = mass();  // vt+0x44
    const f32 divisor = std::sqrt((1.0f * 1.0f - bodyMass) * kShotMassWeight + bodyMass);
    const f32 massScale = bodyMass / divisor;

    impulse = {impulse.x * massScale, impulse.y * massScale, impulse.z * massScale};
    const f32 sensibility = shootSensibility;  // +0x88
    impulse = {impulse.x * sensibility, impulse.y * sensibility, impulse.z * sensibility};
    const f32 floatingFactor = floatingZone ? floatingZone->floating.shotFactor : 1.0f;  // +0x98's +0x118

    return {impulse.x * floatingFactor, impulse.y * floatingFactor, impulse.z * floatingFactor};
}

void PhysicsBody::applyImpulse(Gear::Vec3 impulse, bool shot, bool wake) {
    // 0x7249B0
    if (isStatic()) return;  // vt+0xC
    if (shot) impulse = shotImpulse(impulse);

    // 0x87FB90
    LyN::MotionLibrary::RigidBody* rigidBody = rigid();
    if (!rigidBody) return;

    if (rigidBody->proxy.state != kSleepStateAsleep || wake) {
        rigidBody->applyLinearImpulse({impulse.x, impulse.y, impulse.z});  // 0x8EBEE0
        if (wake) {
            if (LyN::MotionLibrary::World* world = rigidBody->world()) world->wakeBody(*rigidBody);  // 0x890C60
        }
    }
}

// A function that mirrors one exe routine (0x724660), in a unit built without fused multiply-add: kept whole.
Gear::Vec3 PhysicsBody::shotPoint(Gear::Vec3 point) const {
    // 0x724660 with 0: vt+0x5C (0x725FB0: vt+0x58 through vt+0x7C, 0x48D030)
#pragma clang fp contract(off)
    const Gear::Vec3 localCentre = localCenterOfMass();
    const Gear::Mat4 worldMatrix = matrix();
    const Gear::Vec3 worldCentre{worldMatrix.m[4] * localCentre.y + localCentre.x * worldMatrix.m[0] +
                                     worldMatrix.m[8] * localCentre.z + worldMatrix.m[12],
                                 worldMatrix.m[1] * localCentre.x + worldMatrix.m[5] * localCentre.y +
                                     worldMatrix.m[9] * localCentre.z + worldMatrix.m[13],
                                 worldMatrix.m[2] * localCentre.x + worldMatrix.m[6] * localCentre.y +
                                     worldMatrix.m[10] * localCentre.z + worldMatrix.m[14]};

    return {point.x * kShotPointKeep + worldCentre.x * kShotPointToCentre,
            point.y * kShotPointKeep + worldCentre.y * kShotPointToCentre,
            point.z * kShotPointKeep + worldCentre.z * kShotPointToCentre};
}

void PhysicsBody::applyImpulseAt(Gear::Vec3 impulse, Gear::Vec3 point, bool shot, bool wake) {
    // 0x724A30
    if (isStatic()) return;  // vt+0xC
    if (shot) impulse = shotImpulse(impulse);

    // 0x87FC10: unless asleep (+0x4B & 0xF) and not woken
    LyN::MotionLibrary::RigidBody* rigidBody = rigid();
    if (!rigidBody) return;

    if (rigidBody->sleepState() != kSleepStateAsleep || wake) {
        rigidBody->applyImpulse({impulse.x, impulse.y, impulse.z}, {point.x, point.y, point.z});  // 0x8EBCA0
        if (wake) {
            if (LyN::MotionLibrary::World* world = rigidBody->world()) world->wakeBody(*rigidBody);  // 0x890C60
        }
    }
}

void PhysicsBody::setInserted(bool on) {
    // 0x752160
    if (on == bool(flags & kFlagInserted)) return;
    flags = on ? flags | kFlagInserted : flags & ~kFlagInserted;
    updateActive();
}

void PhysicsBody::setApplied(bool on) {
    // 0x7403F0
    if (on == bool(flags & kFlagApplied)) return;
    flags = on ? flags | kFlagApplied : flags & ~kFlagApplied;
    updateActive();
}

void PhysicsBody::updateActive() {
    // 0x729D10: active with flags 2, 1 and 0x800. An inactive one first has its overlaps' exits
    // marked (0x799F00) and, a floating zone, its bodies let go (0x79C010). [I] Its overlaps'
    // ignore (0x726010) isn't released: none exist yet (docs/deviations.md T51 (9))
    const bool active = (flags & kFlagApplied) && enabled() && (flags & kFlagInserted);
    if (!active) {
        markOverlapsExited();
        if (isFloatingZone()) releaseFloatingZone();
    }

    library_->setEnabled(active);  // 0x878BF0
    if (!active) {
        if (LyN::MotionLibrary::RigidBody* rigidBody = rigid()) {
            rigidBody->linearVelocity = rigidBody->angularVelocity = {};
        }
    }

    updateLists(false);
    entity_.updateLists();  // 0x72F9A0
}

void PhysicsBody::setFlag4(bool on) {
    // 0x79BA40
    if (on == bool(flags & kFlagContactAnalysis)) return;
    flags = on ? flags | kFlagContactAnalysis : flags & ~kFlagContactAnalysis;
    updateLists(false);
}

void PhysicsBody::setContactReports(bool on) {
    // 0x79B930
    if (on == contactReports()) return;
    flags = on ? flags | kFlagContactReports : flags & ~kFlagContactReports;
    updateLists(false);
}

void PhysicsBody::setEffectorOnContact(bool on) {
    // 0x79B9B0
    if (on == bool(flags & kFlagEffectorOnContact)) return;
    flags = on ? flags | kFlagEffectorOnContact : flags & ~kFlagEffectorOnContact;
    updateLists(false);
}

bool PhysicsBody::keyframed() const {
    // 0x7261E0 -> 0x87FE10: a rigid body's flag
    return library_->kind() == LyN::MotionLibrary::Body::kRigid && library_->keyframed();
}

void PhysicsBody::setKeyframed(bool on) {
    // 0x729350
    if (isStatic() || on == keyframed()) return;
    library_->setKeyframed(on);  // 0x880090 (vt+0x44, then the wake)
    if (LyN::MotionLibrary::World* world = library_->world()) world->wakeBody(*library_);

    // [I] 0x72A380: its .mtn body's type set to 1 or 2 (a readback into the file's data, not
    // mirrored: docs/deviations.md T51 (5))
    for (auto& shape : shapes_) shape->swapRagdollGroup(on);  // 0x79FD00, 0x7A0320

    updateLists(false);
    entity_.updateLists();

    // Leaving it, the bodies its box overlaps ignored until apart (0x726080, the .mtn flag 0x800).
    // 0x72A700 then calls an empty function (0x627F00) for each shape: nothing to do
    if (!on) ignoreOverlappedBodies();
}

void PhysicsBody::setIgnoreOverlapOnUnkeyframe(bool on) {
    flags = on ? flags | kFlagIgnoreOverlapOnUnkeyframe : flags & ~kFlagIgnoreOverlapOnUnkeyframe;
}

void PhysicsBody::setFlag1000(bool on) {
    // 0x728FF0 -> 0x878BC0
    library_->flags6E = u8(on ? library_->flags6E | LyN::MotionLibrary::Body::Flag40
                              : library_->flags6E & ~LyN::MotionLibrary::Body::Flag40);
}

void PhysicsBody::updateLists(bool removing) {
    // 0x729E10: in the lists while its entity is in its world, it's enabled and not being removed
    if (entity_.listsFrozen() || !Physics::instance()) return;
    const bool inLists = entity_.inWorld() && library_->enabled() && !removing;
    PhysicsWorld& world = entity_.managerWorld();  // 0x645820(entity +0x10)
    const bool wantsContactReports =
        (flags & kFlagContactAnalysis) || (flags & kFlagContactReports) || (flags & kFlagEffectorOnContact);

    if (inLists && wantsContactReports && !keyframed())
        PhysicsWorld::listAdd(world.contactReports, this);  // 0x724330
    else
        PhysicsWorld::listRemove(world.contactReports, this);  // 0x728810

    if (inLists && (flags & kFlagOverlaps))
        PhysicsWorld::listAdd(world.overlapReports, this);  // 0x724440
    else
        PhysicsWorld::listRemove(world.overlapReports, this);

    if (inLists && (flags & kFlagRepulsiveZone))  // vt+0x134 (0x7263E0)
        PhysicsWorld::listAdd(world.repulsive, this);  // 0x724550
    else
        PhysicsWorld::listRemove(world.repulsive, this);

    if (inLists && (flags & kFlagDoorZone))
        PhysicsWorld::listAdd(world.door, this);  // 0x724000
    else
        PhysicsWorld::listRemove(world.door, this);

    if (inLists && (flags & kFlagFloatingZone))  // vt+0x10C (0x710B60)
        PhysicsWorld::listAdd(world.floating, this);  // 0x724220
    else
        PhysicsWorld::listRemove(world.floating, this);

    if (inLists && floatingZone)
        PhysicsWorld::listAdd(world.buoyancy, this);  // 0x724110: in a floating zone (+0x98)
    else
        PhysicsWorld::listRemove(world.buoyancy, this);  // 0x7285D0
}

void PhysicsBody::setGroup(u32 group, bool fromTable) {
    // 0x728BB0
    for (auto& shape : shapes_) shape->setGroup(group, fromTable);
}

void PhysicsBody::gatherContacts() {
    // 0x799C50: when its entity is in a world (vt+0x14); the buffer's growth (50, then 1.2 times
    // what's needed, 0x79B360) only sizes its allocation
    if (!entity_.inWorld()) return;
    LyN::MotionLibrary::bodyContacts(*library_, contacts_);  // 0x8789D0, appended (0x79AF50)
}

void PhysicsBody::makeContactReports() {
    // 0x7995B0: the reports cleared (0x799340(0)), then one per other body (+4 of the contacts: the
    // first contact with it)
    reports_.clear();
    for (size_t i = 0; i < contacts_.size(); i++) {
        bool seen = false;
        for (size_t j = 0; j < i; j++) {
            if (contacts_[j].other == contacts_[i].other) {
                seen = true;
                break;
            }
        }

        if (seen) continue;

        ContactReport report = ContactReport::from(contacts_[i]);  // 0x7A0990

        // 0x7A07F0 / 0x7A08E0: each side's object (its entity's MTN modifier's, +0x20), destroyed
        auto destroyed = [](const PhysicsBody* body) {
            const LyN::Objects::GameObject* object = body ? body->entity().ownerObject() : nullptr;
            return object && object->destroyed;
        };

        if (!destroyed(report.body) && !destroyed(report.other)) reports_.push_back(report);  // 0x79AE00
    }

    contacts_.clear();  // 0x7991B0
}

void PhysicsBody::gatherOverlaps() {
    // 0x799DB0: the buffer's growth (50, then 1.2 times what's needed, 0x79B4B0) only sizes its
    // allocation
    const u32 count = LyN::MotionLibrary::bodyOverlaps(*library_, overlaps_);  // 0x878AB0, appended (0x79B160)
    overlapCounts_.push_back(count);  // 0x857EC0
}

void PhysicsBody::makeOverlapReports() {
    // 0x799780
    overlapReports_.clear();  // 0x799370(0)
    size_t substep = 0, start = 0;
    for (size_t i = 0; i < overlaps_.size(); i++) {
        // The start of the substep the entry was gathered in
        while (i == start + overlapCounts_[substep]) {
            start += overlapCounts_[substep];
            substep++;
        }

        bool seen = false;
        for (size_t j = 0; j < start; j++) {
            if (overlaps_[j].other == overlaps_[i].other && overlaps_[j].state == overlaps_[i].state) {
                seen = true;
                break;
            }
        }

        if (seen) continue;

        // 0x798FE0, 0x846EC0: the state and the library bodies' wrappers (0xA78BE0)
        OverlapReport report;
        report.state = overlaps_[i].state;
        report.body = static_cast<PhysicsBody*>(overlaps_[i].body->userData);
        report.other = static_cast<PhysicsBody*>(overlaps_[i].other->userData);

        // 0x846D50 / 0x846E80: each side's object (its entity's MTN modifier's, +0x20), destroyed
        auto destroyed = [](const PhysicsBody* body) {
            const LyN::Objects::GameObject* object = body ? body->entity().ownerObject() : nullptr;
            return object && object->destroyed;
        };

        if (!destroyed(report.body) && !destroyed(report.other)) overlapReports_.push_back(report);  // 0x79AEC0
    }

    overlaps_.clear();  // 0x799210
    overlapCounts_.clear();  // 0x6B00D0
}

bool PhysicsBody::collides() const {
    // 0x7262A0
    for (const auto& shape : shapes_) {
        if (shape->detects()) return true;
    }

    return false;
}

void PhysicsBody::boxGet(Gear::Vec3 minMax[2]) const {
    // 0x725480 -> 0x8789A0: the proxy's box (+4)
    minMax[0] = library_->proxy.aabb.min;
    minMax[1] = library_->proxy.aabb.max;
}

void PhysicsBody::queryFlagsSet(u64 flags) {
    // 0x728DA0 -> 0x7A0180 -> 0x87B640
    for (auto& shape : shapes_) shape->setQueryFlags(flags);
}

void PhysicsBody::collisionSet(bool on) {
    // 0x728D40
    for (auto& shape : shapes_) shape->setDetects(on);
}

bool PhysicsBody::parentJointMotorised() const {
    // 0x726230
    if (!parentJoint) return false;
    const u32 kind = parentJoint->kind();
    if (kind == LyN::MotionLibrary::Constraint::kSpherical && parentJoint->sphericalMotor()) return true;

    return kind == LyN::MotionLibrary::Constraint::kHinge && parentJoint->hingeMode() == kHingeModeMotor;
}

void PhysicsBody::setMoveMode(u32 mode) {
    // 0x729880
    if (mode == kMoveModeLimp) {
        setKeyframed(false);
        setParentMotor(false);
    } else if (mode == kMoveModeKeyframed) {
        setKeyframed(true);
        setParentMotor(false);
    } else if (mode == kMoveModePowered) {
        setKeyframed(false);
        setParentMotor(true);
    }
}

u32 PhysicsBody::moveMode() const {
    // 0x725B60
    if (isStatic()) return kMoveModeStatic;
    if (keyframed()) return kMoveModeKeyframed;
    if (parentJoint && parentJointMotorised()) return kMoveModePowered;

    return kMoveModeLimp;
}

void PhysicsBody::setParentMotor(bool on) {
    // 0x728FC0 -> 0x729810
    if (!parentJoint) return;
    const u32 kind = parentJoint->kind();
    if (kind == LyN::MotionLibrary::Constraint::kHinge)
        parentJoint->setHingeMode(on ? kHingeModeMotor : kHingeModeFree);
    else if (kind == LyN::MotionLibrary::Constraint::kSpherical)
        parentJoint->setSphericalMotor(on);
}

void PhysicsBody::setMotorsStrength(f32 strength) {
    // 0x728F90 -> 0x7297B0
    if (parentJoint) parentJoint->setStrength(strength);
}

// A function that mirrors one exe routine (0x725FB0 -> 0x48D030), in a unit built without fused
// multiply-add: kept whole.
void PhysicsBody::worldCenterOfMassGet(Gear::Vec3* out) const {
    // 0x725FB0 -> 0x48D030: local centre through the body's matrix.
#pragma clang fp contract(off)
    const Gear::Vec3 centre = localCenterOfMass();
    const Gear::Mat4 worldMatrix = matrix();
    *out = {
        ((worldMatrix.m[4] * centre.y + centre.x * worldMatrix.m[0]) + worldMatrix.m[8] * centre.z) + worldMatrix.m[12],
        ((worldMatrix.m[1] * centre.x + worldMatrix.m[5] * centre.y) + worldMatrix.m[9] * centre.z) + worldMatrix.m[13],
        ((worldMatrix.m[2] * centre.x + worldMatrix.m[6] * centre.y) + worldMatrix.m[10] * centre.z) +
            worldMatrix.m[14]};
}

// The body wrapper's two halves of the pairs it ignores (docs/formats/motion.md 4.2): ignoring the
// bodies its box overlaps when its collision comes on (0x726080), and taking them back once they're
// apart (0x72A600).
void PhysicsBody::ignoreOverlappedBodies() {
    // 0x726080: only a body with the .mtn flag 0x800 (the wrapper's 0x2000: the ragdolls' bodies, the
    // doors')
    if (!(flags & kFlagIgnoreOverlapOnUnkeyframe)) return;

    // Its box asked of the Main World, room for 20 hits (0xC94640), the context's queries run
    BodyBoxQuery query;
    query.setBox(*this);
    query.queryWorld(0, kOverlapQueryMaxHits);
    query.run(0);

    // Every body its box hit but itself passed to its world's vt+0x14 with the flag: the pair kept
    // apart in the library and recorded for the re-test (0x72A600)
    Physics* manager = Physics::instance();
    if (!manager) return;
    PhysicsWorld& world = entity_.managerWorld();
    const u32 count = query.hitCount();
    for (u32 i = 0; i < count; i++) {
        PhysicsBody* other = query.hitBody(i);
        if (other && other != this) world.disablePair(*this, *other, true);
    }
}

void PhysicsBody::enableWhenApart(PhysicsBody& other) {
    // 0x72A600: its box against `other` alone (no room for a hit: the any-hit test), the context's
    // queries run; when nothing is hit the pair is let go (the world's vt+0x18, with the flag that
    // takes it out of the list too)
    BodyBoxQuery query;
    query.setBox(*this);
    query.queryBody(0, 0, other);
    query.run(0);
    if (query.hit()) return;
    if (!Physics::instance()) return;
    entity_.managerWorld().enablePair(*this, other, true);
}

BodyBoxQuery::BodyBoxQuery() {
    // 0x723750: the params (vt+0xF4) and the box shape (vt+0xEC) from the manager's interface
    // (DAT_00DA7798)
    Physics* manager = Physics::instance();
    queries_ = manager ? manager->queries : nullptr;
    if (!queries_) return;
    params_ = queries_->queryParamsNew();
    box_ = queries_->boxNew();
}

BodyBoxQuery::~BodyBoxQuery() {
    // 0x723C50
    if (!queries_) return;
    if (result_) queries_->resultRelease(result_);  // vt+0xB8
    if (params_) queries_->queryParamsRelease(params_);  // vt+0xF8
    if (box_) queries_->boxRelease(box_);  // vt+0xF0
}

void BodyBoxQuery::setBox(PhysicsBody& body) {
    if (!box_) return;

    // 0x724BB0: the body's box (vt+0x1C), its middle ((min + max) × 0.5, 0x7255A0) and half extents
    // ((max − min) × 0.5)
    Gear::Vec3 minMax[2];
    body.boxGet(minMax);
    const Gear::Vec3 centre{(minMax[0].x + minMax[1].x) * 0.5f, (minMax[0].y + minMax[1].y) * 0.5f,
                            (minMax[0].z + minMax[1].z) * 0.5f};
    const Gear::Vec3 size{minMax[1].x - minMax[0].x, minMax[1].y - minMax[0].y, minMax[1].z - minMax[0].z};
    const Gear::Vec3 half{size.x * 0.5f, size.y * 0.5f, size.z * 0.5f};

    // The identity frame (0xDB9218) with its translation row the middle
    Gear::Mat4 frame = Gear::Mat4::identity();
    frame.m[12] = centre.x;
    frame.m[13] = centre.y;
    frame.m[14] = centre.z;
    box_->set(&frame, &half);

    // The params' query mask (+0x10, +0x14): 0x1000 only, and 0x20000 with it when a shape of the body
    // is in group 12 or 1 (the shape's vt+0x38), the first that is enough
    u32 mask = kQueryMaskBase;
    for (auto& shape : body.shapes()) {
        const u32 group = shape->group();
        if (group == kQueryExtraGroupFirst || group == kQueryExtraGroupSecond) {
            mask |= kQueryMaskExtra;
            break;
        }
    }

    params_->queryMaskSet(mask, 0);
}

void BodyBoxQuery::queryWorld(i32 context, i32 maxHits) {
    if (!box_) return;

    // 0x7282A0: the Main World (vt+0x1C(0)), the box (vt+0xC) and params (vt+8) committed, an earlier
    // result released, the query queued (vt+0xB4)
    physics::World* world = queries_->worldGet(0);
    box_->commit();
    params_->commit();
    if (result_) queries_->resultRelease(result_);
    result_ = queries_->overlapBoxWorld(context, world, box_, maxHits, params_);
}

void BodyBoxQuery::queryBody(i32 context, i32 maxHits, PhysicsBody& other) {
    if (!box_) return;

    // 0x728360: the same, the query against the one body (vt+0xB0)
    box_->commit();
    params_->commit();
    if (result_) queries_->resultRelease(result_);
    physics::Body* bodies[1] = {&other};
    result_ = queries_->overlapBoxBodies(context, bodies, 1, box_, maxHits, params_);
}

void BodyBoxQuery::run(i32 context) {
    if (queries_) queries_->queriesRun(context);  // vt+0xFC
}

bool BodyBoxQuery::hit() const { return result_ && result_->hasHit(); }

u32 BodyBoxQuery::hitCount() const { return result_ ? u32(result_->countGet()) : 0; }

PhysicsBody* BodyBoxQuery::hitBody(u32 hitIndex) const {
    // 0x725C80: the hit at `i` of the result's count, else none; the hit's +8
    if (!result_ || hitIndex >= hitCount()) return nullptr;
    const physics::CastHit* castHit = result_->hitGet(i32(hitIndex));
    return castHit ? dynamic_cast<PhysicsBody*>(castHit->bodyGet()) : nullptr;
}

}  // namespace LyN::Motion
