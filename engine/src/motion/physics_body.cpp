#include "motion/physics_body.h"

#include <algorithm>

#include "crt/libm.h"
#include "mot/entity.h"
#include "mot/rigid_body.h"
#include "mot/world.h"
#include "motion/joint.h"
#include "motion/motion_body.h"
#include "motion/physics.h"
#include "motion/physics_entity.h"
#include "motion/physics_world.h"

namespace motion {

namespace {

// 0x724D90: the library's damping from the engine's log-scale one: 1 − 10^(−6·b), b = (1 − d ≥ 0)
// ? (d − 0 ≥ 0 ? d : 0) : 1
f32 dampingToLibrary(f32 d) {
    const f32 a = (d - 0.0f >= 0.0f) ? d : 0.0f;
    const f32 b = (1.0f - d >= 0.0f) ? a : 1.0f;
    return 1.0f - crt::libm_sse2_powf(10.0f, -6.0f * b);
}

}  // namespace

PhysicsBody::PhysicsBody(std::unique_ptr<mot::Body> library, PhysicsEntity& entity)
    : library_(std::move(library)), entity_(entity) {
    library_->userData = this;
}

PhysicsBody::~PhysicsBody() = default;

mot::RigidBody* PhysicsBody::rigid() {
    return library_->kind() == mot::Body::Rigid ? static_cast<mot::RigidBody*>(library_.get()) : nullptr;
}

u32 PhysicsBody::index() const { return library_->indexInEntity; }

bool PhysicsBody::isStatic() const { return library_->isStatic(); }

void PhysicsBody::setLinearVelocity(core::Vec3 v, bool wake) {
    // 0x729610 -> 0x880100
    mot::RigidBody* r = rigid();
    if (!r) return;
    if (r->proxy.state != 2 || wake) r->linearVelocity = v;
    if (wake)
        if (mot::World* w = r->world()) w->wakeBody(*r);
}

void PhysicsBody::setAngularVelocity(core::Vec3 v, bool wake) {
    // 0x728F50 -> 0x87FFF0
    mot::RigidBody* r = rigid();
    if (!r) return;
    if (r->proxy.state != 2 || wake) r->angularVelocity = v;
    if (wake)
        if (mot::World* w = r->world()) w->wakeBody(*r);
}

core::Vec3 PhysicsBody::linearVelocity() const {
    const auto* r = dynamic_cast<const mot::RigidBody*>(library_.get());
    return r ? r->linearVelocity : core::Vec3{};
}

core::Vec3 PhysicsBody::angularVelocity() const {
    const auto* r = dynamic_cast<const mot::RigidBody*>(library_.get());
    return r ? r->angularVelocity : core::Vec3{};
}

void PhysicsBody::setMass(f32 m) {
    // 0x7296B0 -> 0x880160 (then the .mtn body's mass and density read back, 0x72A450, 0x72A250)
    if (mot::RigidBody* r = rigid()) r->setMass(m);
}

f32 PhysicsBody::mass() const {
    const auto* r = dynamic_cast<const mot::RigidBody*>(library_.get());
    return r ? r->mass() : 0.0f;
}

void PhysicsBody::setDensity(f32 density) {
    // 0x729040: vt+0x40(density × 1000 × vt+0x50)
    setMass((density * 1000.0f) * volume());
}

f32 PhysicsBody::density() const {
    // 0x7257D0
    const f32 v = volume();
    if (v == 0.0f) return 0.05f;
    return mass() / (v * 1000.0f);
}

f32 PhysicsBody::volume() const {
    const auto* r = dynamic_cast<const mot::RigidBody*>(library_.get());
    return r ? r->volume() : 0.0f;
}

void PhysicsBody::setLocalCenterOfMass(core::Vec3 c) {
    // 0x729650 -> 0x880050
    if (mot::RigidBody* r = rigid()) {
        r->setLocalCenterOfMass(c);
        if (mot::World* w = r->world()) w->wakeBody(*r);
    }
}

void PhysicsBody::setAutomaticCenterOfMass() {
    // 0x728B60 -> 0x87FFA0: the centre from the shapes (0x8EC9A0) [I: without the inertia's update,
    // as the library function does]
    if (mot::RigidBody* r = rigid()) {
        r->recomputeCenterOfMass();
        if (mot::World* w = r->world()) w->wakeBody(*r);
    }
}

void PhysicsBody::setLinearDamping(f32 d) {
    // 0x729520 (out of a floating zone) -> 0x729580: +0x18, +0x1C, +0x20, the library's (0x8800D0)
    linearDamping_[0] = linearDamping_[1] = linearDamping_[2] = d;
    if (mot::RigidBody* r = rigid()) {
        const f32 l = dampingToLibrary(d);
        r->linearDamping[0] = r->linearDamping[1] = r->linearDamping[2] = l;
    }
}

void PhysicsBody::setAngularDamping(f32 d) {
    // 0x728EC0 (out of a floating zone): +0x24, the library's (0x87FFD0)
    angularDamping_ = d;
    if (mot::RigidBody* r = rigid()) r->angularDamping = dampingToLibrary(d);
}

void PhysicsBody::setMatrix(const core::Mat4& m) {
    // 0x729CB0: 0x79FA10, then 0x878CC0 (the library's vt+0x48 and the wake)
    library_->setTransform(mot::Transform::fromMat4(m));
    if (mot::World* w = library_->world()) w->wakeBody(*library_);
}

core::Mat4 PhysicsBody::matrix() const {
    // 0x725F00: 0x878A60 then 0x79F3A0 (the w column 0, 0, 0, 1)
    return library_->transform().toMat4();
}

core::Vec3 PhysicsBody::position() const { return library_->transform().t; }

void PhysicsBody::setGravityDisabled(bool on) {
    if (!isStatic()) library_->setGravityDisabled(on);
}

void PhysicsBody::setCanSleep(bool on) {
    if (!isStatic()) library_->setCanSleep(on);
}

bool PhysicsBody::canSleep() const { return library_->canSleep(); }

void PhysicsBody::setSleepingLinearVelocity(f32 v) {
    if (mot::RigidBody* r = rigid()) r->sleepThresholds[0] = v;  // 0x8801B0 -> 0x87F7F0
}
void PhysicsBody::setSleepingAngularVelocity(f32 v) {
    if (mot::RigidBody* r = rigid()) r->sleepThresholds[1] = v;  // 0x880190 -> 0x87F6E0
}
void PhysicsBody::setSleepingStillDuration(f32 t) {
    if (mot::RigidBody* r = rigid()) r->sleepThresholds[2] = t;  // 0x8801D0 -> 0x87F910
}

bool PhysicsBody::asleep() const { return !isStatic() && library_->proxy.state == 2; }

void PhysicsBody::setEnabled(bool on) {
    // 0x729120
    if (on == enabled()) return;
    flags = on ? flags | 1 : flags & ~1u;
    updateActive();
}

void PhysicsBody::setInserted(bool on) {
    // 0x752160
    if (on == bool(flags & 0x800)) return;
    flags = on ? flags | 0x800 : flags & ~0x800u;
    updateActive();
}

void PhysicsBody::updateActive() {
    // 0x729D10: active with flags 2, 1 and 0x800. [I] An inactive body's contact records, its
    // overlaps' ignore (0x726010) and its floating zone (0x79C010) aren't released: none exist yet
    const bool active = (flags & 2) && enabled() && (flags & 0x800);
    library_->setEnabled(active);  // 0x878BF0
    if (!active)
        if (mot::RigidBody* r = rigid()) r->linearVelocity = r->angularVelocity = {};
    updateLists(false);
    entity_.updateLists();  // 0x72F9A0
}

void PhysicsBody::setFlag4(bool on) {
    // 0x79BA40
    if (on == bool(flags & 4)) return;
    flags = on ? flags | 4 : flags & ~4u;
    updateLists(false);
}

void PhysicsBody::setContactReports(bool on) {
    // 0x79B930
    if (on == contactReports()) return;
    flags = on ? flags | 8 : flags & ~8u;
    updateLists(false);
}

void PhysicsBody::setEffectorOnContact(bool on) {
    // 0x79B9B0
    if (on == bool(flags & 0x10)) return;
    flags = on ? flags | 0x10 : flags & ~0x10u;
    updateLists(false);
}

bool PhysicsBody::keyframed() const {
    // 0x7261E0 -> 0x87FE10: a rigid body's flag
    return library_->kind() == mot::Body::Rigid && library_->keyframed();
}

void PhysicsBody::setKeyframed(bool on) {
    // 0x729350
    if (isStatic() || on == keyframed()) return;
    library_->setKeyframed(on);  // 0x880090 (vt+0x44, then the wake)
    if (mot::World* w = library_->world()) w->wakeBody(*library_);
    // [I] 0x72A380: its .mtn body's type set to 1 or 2 (a readback into the file's data, not
    // mirrored: docs/deviations.md T51 (5))
    for (auto& s : shapes_) s->swapRagdollGroup(on);  // 0x79FD00, 0x7A0320
    updateLists(false);
    entity_.updateLists();
    // [I] leaving it, the bodies its box overlaps ignored until apart (0x726080, the .mtn flag
    // 0x800): an overlap query, with the queries' package (T51 (9)). 0x72A700 calls an empty
    // function (0x627F00) for each shape: nothing to do
}

void PhysicsBody::setIgnoreOverlapOnUnkeyframe(bool on) { flags = on ? flags | 0x2000 : flags & ~0x2000u; }

void PhysicsBody::setFlag1000(bool on) {
    // 0x728FF0 -> 0x878BC0
    library_->flags6E = u8(on ? library_->flags6E | mot::Body::Flag40 : library_->flags6E & ~mot::Body::Flag40);
}

void PhysicsBody::updateLists(bool removing) {
    // 0x729E10: in the lists while its entity is in its world, it's enabled and not being removed
    if (entity_.listsFrozen() || !Physics::instance()) return;
    const bool in = entity_.inWorld() && library_->enabled() && !removing;
    PhysicsWorld& world = entity_.managerWorld();  // 0x645820(entity +0x10)
    const bool reports = (flags & 4) || (flags & 8) || (flags & 0x10);
    if (in && reports && !keyframed())
        PhysicsWorld::listAdd(world.contactReports, this);  // 0x724330
    else
        PhysicsWorld::listRemove(world.contactReports, this);  // 0x728810
    if (in && (flags & 0x40))
        PhysicsWorld::listAdd(world.overlapReports, this);  // 0x724440
    else
        PhysicsWorld::listRemove(world.overlapReports, this);
    if (in && (flags & 0x100))  // vt+0x134 (0x7263E0)
        PhysicsWorld::listAdd(world.repulsive, this);  // 0x724550
    else
        PhysicsWorld::listRemove(world.repulsive, this);
    if (in && (flags & 0x8000))
        PhysicsWorld::listAdd(world.door, this);  // 0x724000
    else
        PhysicsWorld::listRemove(world.door, this);
    if (in && (flags & 0x400))  // vt+0x10C (0x710B60)
        PhysicsWorld::listAdd(world.floating, this);  // 0x724220
    else
        PhysicsWorld::listRemove(world.floating, this);
    PhysicsWorld::listRemove(world.buoyancy, this);  // 0x7285D0: in no floating zone (+0x98 null)
}

void PhysicsBody::zd_CollisionSet(bool on) {
    // 0x728D40
    for (auto& s : shapes_) s->setDetects(on);
}

bool PhysicsBody::parentJointMotorised() const {
    // 0x726230
    if (!parentJoint) return false;
    const u32 k = parentJoint->kind();
    if (k == 5 && parentJoint->sphericalMotor()) return true;
    return k == 3 && parentJoint->hingeMode() == 1;
}

void PhysicsBody::setMoveMode(u32 mode) {
    // 0x729880
    if (mode == 0) {
        setKeyframed(false);
        setParentMotor(false);
    } else if (mode == 1) {
        setKeyframed(true);
        setParentMotor(false);
    } else if (mode == 2) {
        setKeyframed(false);
        setParentMotor(true);
    }
}

u32 PhysicsBody::moveMode() const {
    // 0x725B60
    if (isStatic()) return 3;
    if (keyframed()) return 1;
    if (parentJoint && parentJointMotorised()) return 2;
    return 0;
}

void PhysicsBody::setParentMotor(bool on) {
    // 0x728FC0 -> 0x729810
    if (!parentJoint) return;
    const u32 k = parentJoint->kind();
    if (k == 3)
        parentJoint->setHingeMode(on ? 1 : 0);
    else if (k == 5)
        parentJoint->setSphericalMotor(on);
}

void PhysicsBody::setMotorsStrength(f32 s) {
    // 0x728F90 -> 0x7297B0
    if (parentJoint) parentJoint->setStrength(s);
}

}  // namespace motion
