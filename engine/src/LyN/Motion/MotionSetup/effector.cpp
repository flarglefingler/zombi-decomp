#include "Motion/MotionSetup/effector.h"

#include <cmath>

#include "Gear/Math/Random.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_world.h"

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

}  // namespace LyN::Motion
