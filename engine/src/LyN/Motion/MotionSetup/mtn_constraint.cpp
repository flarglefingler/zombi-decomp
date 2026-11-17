#include "Motion/MotionSetup/mtn_constraint.h"

#include "MotionLibrary/Body.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Joints/JointHinge.h"
#include "MotionLibrary/Joints/joint_point_to_point.h"
#include "MotionLibrary/Joints/joint_spherical.h"
#include "MotionLibrary/MotWorld.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/Joint.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

namespace LyN::Motion {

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
