#include "Motion/MotionSetup/MtnEffector.h"

#include <cmath>

#include "Gear/Math/Random.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/PhysicsWorld.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/Joints/JointSpherical.h"
#include "MotionLibrary/MotWorld.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

// The run-time side of the .mtn file's effectors and constraints (the declarations are in MtnEffector.h).
//   MtnEffector::trigger, update, apply  a command, the post-frame timer and contact check, and the switch of the
//                                        modifier's bodies to the configurations (0x7A1FC0, 0x7A1200, 0x7A14A0).
//   applyConfiguration                   one configuration on one body (0x7A1630).
//   MtnConstraint::link, linkTo, targetLost, createJoint  the constraint's attached body found (0x7C2DA0, 0x7C48C0)
//                                        and the engine's hinge, spherical or point-to-point joint made (0x7C3590).
// Was: effector.cpp (MtnEffector, applyConfiguration), mtn_constraint.cpp (MtnConstraint).
// Docs: docs/formats/motion.md 1e, 1f, 4.5, 4.6.
// The file is built with -ffp-contract=off: each function that mirrors one exe routine stays whole and its float
// expressions keep the exe's shape.

namespace LyN::Motion {

namespace {

// A configuration's immediate move mode (+0x14) that changes nothing; the move modes 0 (limp) and 2 (powered) as
// PhysicsBody::setMoveMode takes them (vt+0x148): a body without a parent body can't be powered, it goes limp
constexpr i32 kMoveModeUnchanged = -1;
constexpr i32 kMoveModeLimp = 0;
constexpr i32 kMoveModePowered = 2;

// A configuration's evolution type (+0x30): 0 a pose blend (0x73F4B0), 1 a motor evolution (0x73F570)
constexpr i32 kEvolutionPoseBlend = 0;
constexpr i32 kEvolutionMotorEvolution = 1;

// A hinge without limits is made with these (0x7C3610 -> 0x72B030: "±10000 without limits")
constexpr f32 kHingeNoLimit = 10000.0f;

// A configuration's or an effector's body index into the modifier's bodies (+0x34 / +0x38; [I]
// none past their count: the exe reads through a null body)
MotionBody* bodyAt(Modifier& modifier, u32 index) {
    return index < modifier.bodyCount() ? &modifier.body(index) : nullptr;
}

}  // namespace

void MtnEffector::contactFlagsSet(bool on) {
    // The bodies' flag 0x100 and their wrappers' effector-on-contact switch (0x79B9B0)
    for (u32 bodyIndex : data_.applyOnContactBodies) {
        MotionBody* body = bodyAt(owner_, bodyIndex);
        if (!body) continue;

        body->effectorContact = on;
        if (body->wrapper()) body->wrapper()->setEffectorOnContact(on);
    }
}

void MtnEffector::trigger(f32 timerValue) {
    // 0x7A1FC0, with its modifier's entity (timerValue is the exe's f)
    PhysicsEntity* entity = owner_.entity();
    if (!entity) return;

    PhysicsWorld& world = entity->managerWorld();  // 0x645820(+0x40 +0x10)
    world.cancelEffectors(owner_);                 // 0x731560
    const bool timerNow = data_.applyOnTimer && timerValue == 0.0f;
    if ((!data_.applyOnContact && !data_.applyOnTimer) || timerNow) {
        apply();  // 0x7A14A0
        return;
    }

    PhysicsWorld::listAdd(world.effectors, this);  // 0x7A10F0
    if (data_.applyOnTimer) {
        if (!data_.applyOnTimerRandomDeadline) {
            timer = timerValue;
        } else {
            timer = (timerValue - 0.0f) * Gear::randomTable().next() + 0.0f;  // DAT_00DB9360[DAT_00DBB360++ & 0x7FF]
        }
    }

    if (data_.applyOnContact) contactFlagsSet(true);
}

void MtnEffector::update(f32 dt) {
    // 0x7A1200
    bool fire = false;
    if (0.0f < timer) {
        f32 newTimer = timer - dt;
        if (newTimer - 0.0f < 0.0f) newTimer = 0.0f;

        timer = newTimer;
        if (timer == 0.0f) fire = true;
    }

    if (data_.applyOnContact) {
        for (u32 bodyIndex : data_.applyOnContactBodies) {
            MotionBody* body = bodyAt(owner_, bodyIndex);
            if (body && body->wrapper() && body->wrapper()->contactCount() != 0) {  // vt+0xF4
                fire = true;
                break;
            }
        }

        if (fire) contactFlagsSet(false);
    }

    if (!fire) return;

    apply();
    if (PhysicsEntity* entity = owner_.entity()) {
        PhysicsWorld::listRemove(entity->managerWorld().effectors, this);  // 0x7315F0
    }
}

void MtnEffector::apply() {
    // 0x7A14A0: each configuration (0x7A1520: each of its bodies by index)
    for (const Configuration& configuration : data_.configurations) {
        for (u32 bodyIndex : configuration.bodies) {
            if (MotionBody* body = bodyAt(owner_, bodyIndex)) applyConfiguration(configuration, *body);
        }
    }

    if (data_.extractBonesAfterApply) {
        if (PhysicsEntity* entity = owner_.entity()) entity->extract();  // entity vt+0x44
    }
}

void applyConfiguration(const Configuration& configuration, MotionBody& body) {
    // 0x7A1630
    if (PhysicsBody* wrapper = body.wrapper()) {
        if (0.0f < configuration.immediateMass) wrapper->setMass(configuration.immediateMass);  // vt+0x40
        if (0.0f <= configuration.immediateLinearDamping) {
            wrapper->setLinearDamping(configuration.immediateLinearDamping);  // vt+0x68
        }

        if (0.0f <= configuration.immediateAngularDamping) {
            wrapper->setAngularDamping(configuration.immediateAngularDamping);  // vt+0x70
        }

        if (0.0f <= configuration.immediateMotorsStrength) {
            wrapper->setMotorsStrength(configuration.immediateMotorsStrength);  // 0x728F90
        }

        if (configuration.immediateMoveMode != kMoveModeUnchanged) {
            i32 mode = configuration.immediateMoveMode;
            if (body.data().parentBodyIndex == -1 && mode == kMoveModePowered) mode = kMoveModeLimp;

            wrapper->setMoveMode(u32(mode));  // vt+0x148
        }

        if (configuration.immediateCollisionGroupChange) {
            wrapper->setGroup(configuration.immediateCollisionGroup, true);  // vt+0x88
        }
    }

    if (configuration.evolutionType == kEvolutionPoseBlend) {
        body.startPoseBlend(1.0f / std::fabs(configuration.evolutionDuration));  // 0x73F4B0
    } else if (configuration.evolutionType == kEvolutionMotorEvolution) {
        body.startMotorEvolution(1.0f / std::fabs(configuration.evolutionDuration),
                                 configuration.evolutionMotorsStrengthGoal);  // 0x73F570
    }
}

namespace {

LyN::MotionLibrary::V4 v4(Gear::Vec3 vector) { return {vector.x, vector.y, vector.z, 0}; }

PhysicsBody* wrapperOf(Modifier* modifier, u32 index) {
    if (!modifier || index >= modifier->bodyCount()) return nullptr;
    return modifier->body(index).wrapper();
}

}  // namespace

MtnConstraint::MtnConstraint(const Constraint& constraintInfo, Modifier& ownerModifier)
    : info(constraintInfo), own(ownerModifier), strength(constraintInfo.motorStrength) {}

MtnConstraint::~MtnConstraint() {
    if (target) target->attachedRemove(this);
}

void MtnConstraint::link() {
    // 0x7C2DA0
    LyN::Objects::GameObject* ownObject = own.owner();
    if (!ownObject) {
        linkTo(&own, info.attachedBodyIndex);  // [I] a level component without its object (the tools)
        return;
    }

    // DAT_00DB9258 vt+0x28
    LyN::Objects::GameObject* ownerObject = ownObject->world().levelObject(info.ownerKey, false);
    if (!ownerObject) ownerObject = ownObject;  // [I] T55 (1)

    auto* attachedModifier =
        static_cast<Modifier*>(ownerObject->modifier(kComponent, info.attachedModifierRank));  // 0x6339A0
    if (!attachedModifier) {
        linkTo(nullptr, 0);  // 0x7C48C0(0, 0, 1)
        return;
    }

    linkTo(attachedModifier, info.attachedBodyIndex);
}

void MtnConstraint::linkTo(Modifier* newTarget, u32 bodyIndex) {
    // 0x7C48C0(newTarget, bodyIndex, 1). (0x7C3A00, the old joint's release with the last argument, has none
    // to release: link runs once, at AfterLoading)
    if (newTarget != target) {
        if (target) target->attachedRemove(this);     // 0x73EEF0
        if (newTarget) newTarget->attachedAdd(this);  // 0x857EC0 on +0x70
    }

    target = newTarget;
    attachedIndex = newTarget ? bodyIndex : ~0u;
    createJoint();  // 0x7C3590
}

void MtnConstraint::targetLost() {
    joint.reset();
    target = nullptr;
    attachedIndex = ~0u;
}

// Made by one exe routine (0x7C3590 and the kind's maker): kept whole
void MtnConstraint::createJoint() {
    PhysicsBody* baseBody = wrapperOf(&own, info.baseBodyIndex);
    PhysicsBody* attachedBody = wrapperOf(target, attachedIndex);

    // 0x7C2E20
    if (!baseBody || !attachedBody || joint) return;
    if (!baseBody->entity().inWorld() || !attachedBody->entity().inWorld()) return;
    if (&baseBody->entity().managerWorld() != &attachedBody->entity().managerWorld()) return;
    if (baseBody == attachedBody || (baseBody->isStatic() && attachedBody->isStatic())) return;

    LyN::MotionLibrary::Body& baseLibraryBody = baseBody->library();
    LyN::MotionLibrary::Body& attachedLibraryBody = attachedBody->library();

    switch (info.type) {
        case Constraint::kHinge: {
            // 0x7C3610 -> 0x72B030: the base's parts as A; ±10000 without limits; the info's motor
            // (+0x5C mode 0, +0x60 target 0, +0x64 1000, +0x68 strength 1: the constructor's)
            LyN::MotionLibrary::HingeDesc hingeDesc;
            hingeDesc.anchorA = v4(info.anchorOnBase);
            hingeDesc.anchorB = v4(info.anchorOnAttached);
            hingeDesc.axisA = v4(info.axisOnBase);
            hingeDesc.axisB = v4(info.axisOnAttached);
            hingeDesc.secondaryA = v4(info.secondaryOnBase);
            hingeDesc.secondaryB = v4(info.secondaryOnAttached);
            hingeDesc.minLimit = info.useLimits ? info.minLimit : -kHingeNoLimit;
            hingeDesc.maxLimit = info.useLimits ? info.maxLimit : kHingeNoLimit;
            hingeDesc.motorMode = info.motorMode;
            hingeDesc.motorTarget = info.motorTarget;
            hingeDesc.maxVelocity = info.motorMaxVelocity;
            hingeDesc.maxForce = motorGain(strength);

            LyN::MotionLibrary::Constraint& libraryConstraint = Joint::addLibrary(
                *baseBody, *attachedBody,
                std::make_unique<LyN::MotionLibrary::Hinge>(baseLibraryBody, &attachedLibraryBody, hingeDesc));

            joint = std::make_unique<Joint>(libraryConstraint, *baseBody, *attachedBody);
            joint->hingeStrength_ = strength;
            joint->hingeMode_ = info.motorMode;
            if (&baseBody->entity() == &attachedBody->entity()) attachedBody->parentJoint = joint.get();

            joint->applyHingeMotor();

            break;
        }
        case Constraint::kSpherical: {
            // 0x7C3840 -> 0x72B2C0 (+0x60 motor 0, +0x64 the identity, +0x88 1000, +0x8C 1)
            LyN::MotionLibrary::SphericalDesc sphericalDesc;
            sphericalDesc.anchorA = v4(info.anchorOnBase);
            sphericalDesc.anchorB = v4(info.anchorOnAttached);
            sphericalDesc.axisA = v4(info.axisOnBase);
            sphericalDesc.axisB = v4(info.axisOnAttached);
            sphericalDesc.secondaryA = v4(info.secondaryOnBase);
            sphericalDesc.secondaryB = v4(info.secondaryOnAttached);
            sphericalDesc.cone1 = info.coneLimit1;
            sphericalDesc.cone2 = info.coneLimit2;
            sphericalDesc.useTwistLimit = info.useTwistLimit != 0;
            sphericalDesc.twistLimit = info.twistLimit;
            sphericalDesc.motorOn = info.motorOn != 0;
            sphericalDesc.maxVelocity = info.motorMaxVelocity;
            sphericalDesc.maxForce = motorGain(strength);

            LyN::MotionLibrary::Constraint& libraryConstraint = Joint::addLibrary(
                *baseBody, *attachedBody,
                std::make_unique<LyN::MotionLibrary::Spherical>(baseLibraryBody, &attachedLibraryBody, sphericalDesc));

            joint = std::make_unique<Joint>(libraryConstraint, *baseBody, *attachedBody);
            joint->sphericalStrength_ = strength;
            joint->sphericalMotor_ = info.motorOn != 0;
            if (&baseBody->entity() == &attachedBody->entity()) attachedBody->parentJoint = joint.get();

            joint->applySphericalMotor();

            break;
        }
        case Constraint::kPointToPoint: {
            joint =
                Joint::pointToPoint(*baseBody, *attachedBody, info.anchorOnBase, info.anchorOnAttached);  // 0x72B1E0
            break;
        }
        default:
            return;
    }

    joint->link = this;
    baseBody->entity().updateLists();  // 0x72F9A0
}

}  // namespace LyN::Motion
