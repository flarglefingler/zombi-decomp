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

// MtnEffector (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   effector.cpp                       (no class of its own)
//   mtn_constraint.cpp              (no class of its own)

namespace LyN::Motion {

namespace {

// A configuration's or an effector's body index into the modifier's bodies (+0x34 / +0x38; [I]
// none past their count: the exe reads through a null body)
MotionBody* bodyAt(Modifier& m, u32 i) { return i < m.bodyCount() ? &m.body(i) : nullptr; }

}  // namespace

void MtnEffector::contactFlagsSet(bool on) {
    // The bodies' flag 0x100 and their wrappers' effector-on-contact switch (0x79B9B0)
    for (u32 i : data_.applyOnContactBodies) {
        MotionBody* b = bodyAt(owner_, i);
        if (!b) continue;
        b->effectorContact = on;
        if (b->wrapper()) b->wrapper()->setEffectorOnContact(on);
    }
}

void MtnEffector::trigger(f32 f) {
    // 0x7A1FC0, with its modifier's entity
    PhysicsEntity* e = owner_.entity();
    if (!e) return;
    PhysicsWorld& world = e->managerWorld();  // 0x645820(+0x40 +0x10)
    world.cancelEffectors(owner_);            // 0x731560
    const bool timerNow = data_.applyOnTimer && f == 0.0f;
    if ((!data_.applyOnContact && !data_.applyOnTimer) || timerNow) {
        apply();  // 0x7A14A0
        return;
    }

    PhysicsWorld::listAdd(world.effectors, this);  // 0x7A10F0
    if (data_.applyOnTimer) {
        if (!data_.applyOnTimerRandomDeadline)
            timer = f;
        else
            timer = (f - 0.0f) * Gear::randomTable().next() + 0.0f;  // DAT_00DB9360[DAT_00DBB360++ & 0x7FF]
    }

    if (data_.applyOnContact) contactFlagsSet(true);
}

void MtnEffector::update(f32 dt) {
    // 0x7A1200
    bool fire = false;
    if (0.0f < timer) {
        f32 t = timer - dt;
        if (t - 0.0f < 0.0f) t = 0.0f;
        timer = t;
        if (timer == 0.0f) fire = true;
    }

    if (data_.applyOnContact) {
        for (u32 i : data_.applyOnContactBodies) {
            MotionBody* b = bodyAt(owner_, i);
            if (b && b->wrapper() && b->wrapper()->contactCount() != 0) {  // vt+0xF4
                fire = true;
                break;
            }
        }

        if (fire) contactFlagsSet(false);
    }

    if (!fire) return;
    apply();
    if (PhysicsEntity* e = owner_.entity()) PhysicsWorld::listRemove(e->managerWorld().effectors, this);  // 0x7315F0
}

void MtnEffector::apply() {
    // 0x7A14A0: each configuration (0x7A1520: each of its bodies by index)
    for (const Configuration& c : data_.configurations)
        for (u32 i : c.bodies)
            if (MotionBody* b = bodyAt(owner_, i)) applyConfiguration(c, *b);
    if (data_.extractBonesAfterApply)
        if (PhysicsEntity* e = owner_.entity()) e->extract();  // entity vt+0x44
}

void applyConfiguration(const Configuration& c, MotionBody& body) {
    // 0x7A1630
    if (PhysicsBody* w = body.wrapper()) {
        if (0.0f < c.immediateMass) w->setMass(c.immediateMass);                     // vt+0x40
        if (0.0f <= c.immediateLinearDamping) w->setLinearDamping(c.immediateLinearDamping);   // vt+0x68
        if (0.0f <= c.immediateAngularDamping) w->setAngularDamping(c.immediateAngularDamping);  // vt+0x70
        if (0.0f <= c.immediateMotorsStrength) w->setMotorsStrength(c.immediateMotorsStrength);  // 0x728F90
        if (c.immediateMoveMode != -1) {
            i32 mode = c.immediateMoveMode;
            if (body.data().parentBodyIndex == -1 && mode == 2) mode = 0;
            w->setMoveMode(u32(mode));  // vt+0x148
        }

        if (c.immediateCollisionGroupChange) w->setGroup(c.immediateCollisionGroup, true);  // vt+0x88
    }

    if (c.evolutionType == 0)
        body.startPoseBlend(1.0f / std::fabs(c.evolutionDuration));  // 0x73F4B0
    else if (c.evolutionType == 1)
        body.startMotorEvolution(1.0f / std::fabs(c.evolutionDuration), c.evolutionMotorsStrengthGoal);  // 0x73F570
}

namespace {

LyN::MotionLibrary::V4 v4(Gear::Vec3 v) { return {v.x, v.y, v.z, 0}; }

PhysicsBody* wrapperOf(Modifier* m, u32 index) {
    if (!m || index >= m->bodyCount()) return nullptr;
    return m->body(index).wrapper();
}

}  // namespace

MtnConstraint::MtnConstraint(const Constraint& i, Modifier& m) : info(i), own(m), strength(i.motorStrength) {}

MtnConstraint::~MtnConstraint() {
    if (target) target->attachedRemove(this);
}

void MtnConstraint::link() {
    // 0x7C2DA0
    LyN::Objects::GameObject* self = own.owner();
    if (!self) {
        linkTo(&own, info.attachedBodyIndex);  // [I] a level component without its object (the tools)
        return;
    }

    LyN::Objects::GameObject* o = self->world().levelObject(info.ownerKey, false);  // DAT_00DB9258 vt+0x28
    if (!o) o = self;  // [I] T55 (1)
    auto* m = static_cast<Modifier*>(o->modifier(kComponent, info.attachedModifierRank));  // 0x6339A0
    if (!m) {
        linkTo(nullptr, 0);  // 0x7C48C0(0, 0, 1)
        return;
    }

    linkTo(m, info.attachedBodyIndex);
}

void MtnConstraint::linkTo(Modifier* m, u32 index) {
    // 0x7C48C0(m, index, 1). (0x7C3A00, the old joint's release with the last argument, has none
    // to release: link runs once, at AfterLoading)
    if (m != target) {
        if (target) target->attachedRemove(this);  // 0x73EEF0
        if (m) m->attachedAdd(this);              // 0x857EC0 on +0x70
    }

    target = m;
    attachedIndex = m ? index : ~0u;
    createJoint();  // 0x7C3590
}

void MtnConstraint::targetLost() {
    joint.reset();
    target = nullptr;
    attachedIndex = ~0u;
}

void MtnConstraint::createJoint() {
    PhysicsBody* base = wrapperOf(&own, info.baseBodyIndex);
    PhysicsBody* attached = wrapperOf(target, attachedIndex);

    // 0x7C2E20
    if (!base || !attached || joint) return;
    if (!base->entity().inWorld() || !attached->entity().inWorld()) return;
    if (&base->entity().managerWorld() != &attached->entity().managerWorld()) return;
    if (base == attached || (base->isStatic() && attached->isStatic())) return;
    LyN::MotionLibrary::Body& b = base->library();
    LyN::MotionLibrary::Body& a = attached->library();

    switch (info.type) {
        case Constraint::kHinge: {
            // 0x7C3610 -> 0x72B030: the base's parts as A; ±10000 without limits; the info's motor
            // (+0x5C mode 0, +0x60 target 0, +0x64 1000, +0x68 strength 1: the constructor's)
            LyN::MotionLibrary::HingeDesc d;
            d.anchorA = v4(info.anchorOnBase);
            d.anchorB = v4(info.anchorOnAttached);
            d.axisA = v4(info.axisOnBase);
            d.axisB = v4(info.axisOnAttached);
            d.secondaryA = v4(info.secondaryOnBase);
            d.secondaryB = v4(info.secondaryOnAttached);
            d.minLimit = info.useLimits ? info.minLimit : -10000.0f;
            d.maxLimit = info.useLimits ? info.maxLimit : 10000.0f;
            d.motorMode = info.motorMode;
            d.motorTarget = info.motorTarget;
            d.maxVelocity = info.motorMaxVelocity;
            d.maxForce = motorGain(strength);
            LyN::MotionLibrary::Constraint& lib =
                Joint::addLibrary(*base, *attached, std::make_unique<LyN::MotionLibrary::Hinge>(b, &a, d));
            joint = std::make_unique<Joint>(lib, *base, *attached);
            joint->hingeStrength_ = strength;
            joint->hingeMode_ = info.motorMode;
            if (&base->entity() == &attached->entity()) attached->parentJoint = joint.get();
            joint->applyHingeMotor();

            break;
        }
        case Constraint::kSpherical: {
            // 0x7C3840 -> 0x72B2C0 (+0x60 motor 0, +0x64 the identity, +0x88 1000, +0x8C 1)
            LyN::MotionLibrary::SphericalDesc d;
            d.anchorA = v4(info.anchorOnBase);
            d.anchorB = v4(info.anchorOnAttached);
            d.axisA = v4(info.axisOnBase);
            d.axisB = v4(info.axisOnAttached);
            d.secondaryA = v4(info.secondaryOnBase);
            d.secondaryB = v4(info.secondaryOnAttached);
            d.cone1 = info.coneLimit1;
            d.cone2 = info.coneLimit2;
            d.useTwistLimit = info.useTwistLimit != 0;
            d.twistLimit = info.twistLimit;
            d.motorOn = info.motorOn != 0;
            d.maxVelocity = info.motorMaxVelocity;
            d.maxForce = motorGain(strength);
            LyN::MotionLibrary::Constraint& lib =
                Joint::addLibrary(*base, *attached, std::make_unique<LyN::MotionLibrary::Spherical>(b, &a, d));
            joint = std::make_unique<Joint>(lib, *base, *attached);
            joint->sphericalStrength_ = strength;
            joint->sphericalMotor_ = info.motorOn != 0;
            if (&base->entity() == &attached->entity()) attached->parentJoint = joint.get();
            joint->applySphericalMotor();

            break;
        }
        case Constraint::kPointToPoint: {
            joint = Joint::pointToPoint(*base, *attached, info.anchorOnBase, info.anchorOnAttached);  // 0x72B1E0
            break;
        }
        default:
            return;
    }

    joint->link = this;
    base->entity().updateLists();  // 0x72F9A0
}

}  // namespace LyN::Motion
