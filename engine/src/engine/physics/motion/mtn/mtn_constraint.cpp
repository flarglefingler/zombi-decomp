#include "motion/mtn/mtn_constraint.h"

#include "mot/body.h"
#include "mot/entity.h"
#include "mot/joints/joint_hinge.h"
#include "mot/joints/joint_point_to_point.h"
#include "mot/joints/joint_spherical.h"
#include "mot/world.h"
#include "motion/mtn/file.h"
#include "motion/joint.h"
#include "motion/mtn/modifier.h"
#include "motion/mtn/motion_body.h"
#include "motion/physics_body.h"
#include "motion/physics_entity.h"
#include "obj/game_object.h"

namespace motion {

namespace {

mot::V4 v4(core::Vec3 v) { return {v.x, v.y, v.z, 0}; }

PhysicsBody* wrapperOf(Modifier* m, u32 index) {
    if (!m || index >= m->bodyCount()) return nullptr;
    return m->body(index).wrapper();
}

}  // namespace

MtnConstraint::MtnConstraint(const Constraint& i, Modifier& m) : info(i), own(m), strength(i.motorStrength) {}

MtnConstraint::~MtnConstraint() = default;

void MtnConstraint::link() {
    target = nullptr;
    attachedIndex = ~0u;
    if (obj::GameObject* o = own.owner()) {
        auto* m = static_cast<Modifier*>(o->modifier(kComponent, info.attachedModifierRank));
        if (!m) return;  // 0x7C48C0(0, 0, 1)
        target = m;
    } else {
        target = &own;  // [I] a level component without its object: its own bodies (the tools)
    }
    attachedIndex = info.attachedBodyIndex;
    createJoint();  // 0x7C48C0 ends with 0x7C3590
}

void MtnConstraint::createJoint() {
    PhysicsBody* base = wrapperOf(&own, info.baseBodyIndex);
    PhysicsBody* attached = wrapperOf(target, attachedIndex);
    // 0x7C2E20
    if (!base || !attached || joint) return;
    if (!base->entity().inWorld() || !attached->entity().inWorld()) return;
    if (&base->entity().managerWorld() != &attached->entity().managerWorld()) return;
    if (base == attached || (base->isStatic() && attached->isStatic())) return;
    mot::Body& b = base->library();
    mot::Body& a = attached->library();
    switch (info.type) {
        case Constraint::Hinge: {
            // 0x7C3610 -> 0x72B030: the base's parts as A; ±10000 without limits; the info's motor
            // (+0x5C mode 0, +0x60 target 0, +0x64 1000, +0x68 strength 1: the constructor's)
            mot::HingeDesc d;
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
            mot::Constraint& lib = Joint::addLibrary(*base, *attached, std::make_unique<mot::Hinge>(b, &a, d));
            joint = std::make_unique<Joint>(lib, *base, *attached);
            joint->hingeStrength_ = strength;
            joint->hingeMode_ = info.motorMode;
            if (&base->entity() == &attached->entity()) attached->parentJoint = joint.get();
            joint->applyHingeMotor();
            break;
        }
        case Constraint::Spherical: {
            // 0x7C3840 -> 0x72B2C0 (+0x60 motor 0, +0x64 the identity, +0x88 1000, +0x8C 1)
            mot::SphericalDesc d;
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
            mot::Constraint& lib = Joint::addLibrary(*base, *attached, std::make_unique<mot::Spherical>(b, &a, d));
            joint = std::make_unique<Joint>(lib, *base, *attached);
            joint->sphericalStrength_ = strength;
            joint->sphericalMotor_ = info.motorOn != 0;
            if (&base->entity() == &attached->entity()) attached->parentJoint = joint.get();
            joint->applySphericalMotor();
            break;
        }
        case Constraint::PointToPoint: {
            joint = Joint::pointToPoint(*base, *attached, info.anchorOnBase, info.anchorOnAttached);  // 0x72B1E0
            break;
        }
        default: return;
    }
    joint->link = this;
    base->entity().updateLists();  // 0x72F9A0
}

}  // namespace motion
