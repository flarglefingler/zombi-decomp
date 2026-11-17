#include "Motion/PhysicsBody.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Gear/Logging/NanTrace.h"
#include "CRuntime/Libm.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/MotWorld.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsWorld.h"
#include "Math/matrix_interp.h"
#include "Math/Sse.h"
#include "Math/vec_angle.h"
#include "Objects/GameObject.h"

// PhysicsBody (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   physics_body.cpp                  (no class of its own)
//   physics_body_ignore.cpp    (no class of its own)
//   body_box_query.cpp              (no class of its own)

namespace LyN::Motion {

namespace {

// 0x724D90: the library's damping from the engine's log-scale one: 1 − 10^(−6·b), b = (1 − d ≥ 0)
// ? (d − 0 ≥ 0 ? d : 0) : 1
f32 dampingToLibrary(f32 d) {
    const f32 a = (d - 0.0f >= 0.0f) ? d : 0.0f;
    const f32 b = (1.0f - d >= 0.0f) ? a : 1.0f;
    return 1.0f - LyN::CRuntime::libm_sse2_powf(10.0f, -6.0f * b);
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

void PhysicsBody::setLinearVelocity(Gear::Vec3 v, bool wake) {
    // 0x729610 -> 0x880100
    LyN::MotionLibrary::RigidBody* r = rigid();
    if (!r) return;
    if (r->proxy.state != 2 || wake) r->linearVelocity = v;
    if (wake)
        if (LyN::MotionLibrary::World* w = r->world()) w->wakeBody(*r);
}

void PhysicsBody::setAngularVelocity(Gear::Vec3 v, bool wake) {
    // 0x728F50 -> 0x87FFF0
    LyN::MotionLibrary::RigidBody* r = rigid();
    if (!r) return;
    if (r->proxy.state != 2 || wake) r->angularVelocity = v;
    if (wake)
        if (LyN::MotionLibrary::World* w = r->world()) w->wakeBody(*r);
}

Gear::Vec3 PhysicsBody::linearVelocity() const {
    const auto* r = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return r ? r->linearVelocity : Gear::Vec3{};
}

Gear::Vec3 PhysicsBody::angularVelocity() const {
    const auto* r = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return r ? r->angularVelocity : Gear::Vec3{};
}

void PhysicsBody::setMass(f32 m) {
    // 0x7296B0 -> 0x880160 (then the .mtn body's mass and density read back, 0x72A450, 0x72A250)
    if (LyN::MotionLibrary::RigidBody* r = rigid()) r->setMass(m);
}

f32 PhysicsBody::mass() const {
    const auto* r = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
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
    const auto* r = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return r ? r->volume() : 0.0f;
}

void PhysicsBody::setLocalCenterOfMass(Gear::Vec3 c) {
    // 0x729650 -> 0x880050
    if (LyN::MotionLibrary::RigidBody* r = rigid()) {
        r->setLocalCenterOfMass(c);
        if (LyN::MotionLibrary::World* w = r->world()) w->wakeBody(*r);
    }
}

void PhysicsBody::setAutomaticCenterOfMass() {
    // 0x728B60 -> 0x87FFA0: the centre from the shapes (0x8EC9A0) [I: without the inertia's update,
    // as the library function does]
    if (LyN::MotionLibrary::RigidBody* r = rigid()) {
        r->recomputeCenterOfMass();
        if (LyN::MotionLibrary::World* w = r->world()) w->wakeBody(*r);
    }
}

void PhysicsBody::setLinearDamping(f32 d) {
    // 0x729520: in a floating zone only kept (+0x9C); else 0x729580: +0x18, +0x1C, +0x20, the
    // library's (0x8800D0). (The .mtn body's read-back, 0x72A400, isn't mirrored: T51 (5))
    if (floatingZone) {
        savedLinearDamping = d;
        return;
    }

    linearDamping_[0] = linearDamping_[1] = linearDamping_[2] = d;
    if (LyN::MotionLibrary::RigidBody* r = rigid()) {
        const f32 l = dampingToLibrary(d);
        r->linearDamping[0] = r->linearDamping[1] = r->linearDamping[2] = l;
    }
}

void PhysicsBody::setLinearDampingAxes(f32 x, f32 y, f32 z) {
    // 0x79C640: +0x18, +0x1C, +0x20, the library's per axis (0x8800C0 -> 0x87FA20) unless static
    linearDamping_[0] = x;
    linearDamping_[1] = y;
    linearDamping_[2] = z;
    if (LyN::MotionLibrary::RigidBody* r = rigid()) {
        r->linearDamping[0] = dampingToLibrary(x);
        r->linearDamping[1] = dampingToLibrary(y);
        r->linearDamping[2] = dampingToLibrary(z);
    }
}

void PhysicsBody::setAngularDamping(f32 d) {
    // 0x728EC0: in a floating zone only kept (+0xA0); else +0x24, the library's (0x87FFD0)
    if (floatingZone) {
        savedAngularDamping = d;
        return;
    }

    angularDamping_ = d;
    if (LyN::MotionLibrary::RigidBody* r = rigid()) r->angularDamping = dampingToLibrary(d);
}

void PhysicsBody::setMatrix(const Gear::Mat4& m) {
    // 0x729CB0: 0x79FA10, then 0x878CC0 (the library's vt+0x48 and the wake)
    Gear::nanTraceCheck("PhysicsBody::setMatrix", m.m, 16);
    library_->setTransform(LyN::MotionLibrary::Transform::fromMat4(m));
    if (LyN::MotionLibrary::World* w = library_->world()) w->wakeBody(*library_);
}

Gear::Mat4 PhysicsBody::matrix() const {
    // 0x725F00: 0x878A60 then 0x79F3A0 (the w column 0, 0, 0, 1)
    return library_->transform().toMat4();
}

Gear::Vec3 PhysicsBody::position() const { return library_->transform().t; }

void PhysicsBody::setPosition(Gear::Vec3 p) {
    // 0x729950 -> 0x878C90
    LyN::MotionLibrary::Transform t = library_->transform();
    t.t = p;
    library_->setTransform(t);
    if (LyN::MotionLibrary::World* w = library_->world()) w->wakeBody(*library_);
}

Gear::Vec3 PhysicsBody::localCenterOfMass() const {
    // 0x725AB0: a static body's is the zero vector (DAT_00DB932C)
    const auto* r = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return r ? r->localCenterOfMass() : Gear::Vec3{};
}

PhysicsBody::Drive PhysicsBody::driveVelocities(const Gear::Mat4& c, const Gear::Mat4& t, Gear::Vec3 com, f32 dt) {
    // 0x7267B0's arithmetic. 1/dt: rcpps, then two Newton steps (the second's r scaled by the
    // table's 1.0 first)
    const f32 r0 = LyN::Math::rcpps(dt);
    const f32 r1 = r0 - r0 * (r0 * dt - 1.0f);
    const f32 s1 = r1 * 1.0f;
    const f32 inv = s1 - s1 * (r1 * dt - 1.0f);

    // The centres of mass in the world: ((r0·c.x + t) + r1·c.y) + r2·c.z, lane by lane
    auto centre = [&](const Gear::Mat4& m, int i) {
        return ((m.m[i] * com.x + m.m[12 + i]) + m.m[4 + i] * com.y) + m.m[8 + i] * com.z;
    };

    Drive d;
    d.v = {(centre(t, 0) - centre(c, 0)) * inv, (centre(t, 1) - centre(c, 1)) * inv,
           (centre(t, 2) - centre(c, 2)) * inv};

    // The rotation still to go: q = a ⊗ conj(q_current), a the target's quaternion turned to the
    // current one's side (negated when (x + z) + (y + w) of their products isn't positive)
    const LyN::Math::Quat4 qc = LyN::Math::matrixToQuat(c);
    LyN::Math::Quat4 a = LyN::Math::matrixToQuat(t);
    const f32 dot = (a.x * qc.x + a.z * qc.z) + (a.y * qc.y + a.w * qc.w);

    if (dot <= 0.0f) a = {-a.x, -a.y, -a.z, -a.w};
    const f32 bx = -qc.x, by = -qc.y, bz = -qc.z, bw = qc.w;
    const f32 q[3] = {(a.x * bw - a.z * by) + (a.w * bx + a.y * bz), (a.y * bw - a.x * bz) + (a.w * by + a.z * bx),
                      (a.z * bw - a.y * bx) + (a.w * bz + a.x * by)};

    // Each lane's asin: π/2 − √(1 − |q|)·P(|q|) (Math/Sse.h), q's sign bit ORed in; ω = 2·asin·(1/dt)
    // as asin·(1/dt) + asin·(1/dt)
    f32 w[3];
    for (int i = 0; i < 3; i++) {
        const f32 x = std::fabs(q[i]);
        const f32 asin = std::bit_cast<f32>(0x3FC90FDBu) - LyN::Math::sqrtOneMinus(x) * LyN::Math::acosPoly(x);
        const f32 s = std::bit_cast<f32>(std::bit_cast<u32>(asin) | (std::bit_cast<u32>(q[i]) & 0x80000000u));
        const f32 k = s * inv;

        w[i] = k + k;
    }

    d.w = {w[0], w[1], w[2]};
    d.v2 = d.v.x * d.v.x + (d.v.y * d.v.y + d.v.z * d.v.z);
    d.w2 = d.w.x * d.w.x + (d.w.y * d.w.y + d.w.z * d.w.z);
    return d;
}

void PhysicsBody::driveTo(const Gear::Mat4& target, f32 dt, f32 maxLinear, f32 maxAngular) {
    // 0x7267B0: the velocities read first (vt+0x24, +0x2C)
    const Gear::Mat4 c = physicsMatrix();
    const Gear::Vec3 v0 = linearVelocity(), w0 = angularVelocity();

    // At the target: each row's x, y and z within 1e−4 (CMPLEPS on the ANDNPS'd differences;
    // PSLLDQ, PCMPEQD, MOVMSKPS 0xF leave the w lanes out)
    const f32 near = std::bit_cast<f32>(0x38D1B717u);
    bool at = true;
    for (int r = 0; r < 4; r++)
        for (int i = 0; i < 3; i++)
            if (!(std::fabs(c.m[4 * r + i] - target.m[4 * r + i]) <= near)) at = false;
    if (at) {
        // Still moving faster than 1e−3 on a lane: stopped (the zero vector DAT_00DB932C, woken)
        const f32 still = std::bit_cast<f32>(0x3A83126Fu);
        auto moving = [&](Gear::Vec3 v) {
            return !(std::fabs(v.x) <= still && std::fabs(v.y) <= still && std::fabs(v.z) <= still);
        };

        if (moving(v0)) setLinearVelocity({}, true);
        if (moving(w0)) setAngularVelocity({}, true);
        return;
    }

    const Drive d = driveVelocities(c, target, localCenterOfMass(), dt);

    // COMISS: a NaN passes both tests
    if (d.v2 >= maxLinear * maxLinear || d.w2 >= maxAngular * maxAngular) {
        teleport(target);  // 0x729C50
        return;
    }

    setLinearVelocity(d.v, true);   // vt+0x20
    setAngularVelocity(d.w, true);  // vt+0x28
}

void PhysicsBody::driveParentMotor(const Gear::Mat4& m) {
    // 0x7264D0: the parent joint's kind (vt+4)
    if (!parentJoint) return;
    const u32 kind = parentJoint->kind();
    if (kind == LyN::MotionLibrary::Constraint::kHinge) {
        // The library's description as given (0x87C5E0: its parts unswapped): the base's secondary
        // axis, the attached one's through m ((r1·b.y + r0·b.x) + r2·b.z), the base's axis
        const auto& h = static_cast<const LyN::MotionLibrary::Hinge&>(parentJoint->library());
        const LyN::MotionLibrary::V4 secBase = h.swapped ? h.desc.secondaryB : h.desc.secondaryA;
        const LyN::MotionLibrary::V4 secAttached = h.swapped ? h.desc.secondaryA : h.desc.secondaryB;
        const LyN::MotionLibrary::V4 axisBase = h.swapped ? h.desc.axisB : h.desc.axisA;
        Gear::Vec3 b;

        for (int i = 0; i < 3; i++)
            (&b.x)[i] = (m.m[4 + i] * secAttached.y + m.m[i] * secAttached.x) + m.m[8 + i] * secAttached.z;
        const f32 angle =
            LyN::Math::vecAngle({secBase.x, secBase.y, secBase.z}, b, {axisBase.x, axisBase.y, axisBase.z});
        parentJoint->setHingeTarget(angle);  // vt+0x24
    } else if (kind == LyN::MotionLibrary::Constraint::kSpherical) {
        parentJoint->setSphericalTarget(m);  // vt+0x18
    }
}

void PhysicsBody::setGravityDisabled(bool on) {
    if (!isStatic()) library_->setGravityDisabled(on);
}

void PhysicsBody::setCanSleep(bool on) {
    if (!isStatic()) library_->setCanSleep(on);
}

bool PhysicsBody::canSleep() const { return library_->canSleep(); }

void PhysicsBody::setSleepingLinearVelocity(f32 v) {
    // 0x729B50: in a floating zone only kept (+0xA4)
    if (floatingZone)
        savedSleeping[0] = v;
    else if (LyN::MotionLibrary::RigidBody* r = rigid())
        r->sleepThresholds[0] = v;  // 0x8801B0 -> 0x87F7F0
}

void PhysicsBody::setSleepingAngularVelocity(f32 v) {
    // 0x729AD0: in a floating zone only kept (+0xA8)
    if (floatingZone)
        savedSleeping[1] = v;
    else if (LyN::MotionLibrary::RigidBody* r = rigid())
        r->sleepThresholds[1] = v;  // 0x880190 -> 0x87F6E0
}

void PhysicsBody::setSleepingStillDuration(f32 t) {
    // 0x729BD0: in a floating zone only kept (+0xAC)
    if (floatingZone)
        savedSleeping[2] = t;
    else if (LyN::MotionLibrary::RigidBody* r = rigid())
        r->sleepThresholds[2] = t;  // 0x8801D0 -> 0x87F910
}

f32 PhysicsBody::sleepingThreshold(u32 i) const {
    // 0x87FD90 / 0x87FD50 / 0x87FDC0: the library's (−1 without its own); 0 for a static body
    const auto* r = dynamic_cast<const LyN::MotionLibrary::RigidBody*>(library_.get());
    return r ? r->sleepThresholds[i] : 0.0f;
}

bool PhysicsBody::asleep() const { return !isStatic() && library_->proxy.state == 2; }

void PhysicsBody::setEnabled(bool on) {
    // 0x729120
    if (on == enabled()) return;
    flags = on ? flags | 1 : flags & ~1u;
    if (motionBody) motionBody->enableWriteBack();  // 0x72A2A0
    updateActive();
}

Gear::Vec3 PhysicsBody::shotImpulse(Gear::Vec3 j) const {
    // 0x7247C0, in its order
#pragma clang fp contract(off)
    const f32 m = mass();  // vt+0x44
    const f32 d = std::sqrt((1.0f * 1.0f - m) * 0.4f + m);
    const f32 k = m / d;

    j = {j.x * k, j.y * k, j.z * k};
    const f32 s = shootSensibility;  // +0x88
    j = {j.x * s, j.y * s, j.z * s};
    const f32 f = floatingZone ? floatingZone->floating.shotFactor : 1.0f;  // +0x98's +0x118

    return {j.x * f, j.y * f, j.z * f};
}

void PhysicsBody::applyImpulse(Gear::Vec3 j, bool shot, bool wake) {
    // 0x7249B0
    if (isStatic()) return;  // vt+0xC
    if (shot) j = shotImpulse(j);

    // 0x87FB90
    LyN::MotionLibrary::RigidBody* r = rigid();
    if (!r) return;
    if (r->proxy.state != 2 || wake) {
        r->applyLinearImpulse({j.x, j.y, j.z});  // 0x8EBEE0
        if (wake)
            if (LyN::MotionLibrary::World* w = r->world()) w->wakeBody(*r);  // 0x890C60
    }
}

Gear::Vec3 PhysicsBody::shotPoint(Gear::Vec3 p) const {
    // 0x724660 with 0: vt+0x5C (0x725FB0: vt+0x58 through vt+0x7C, 0x48D030)
#pragma clang fp contract(off)
    const Gear::Vec3 l = localCenterOfMass();
    const Gear::Mat4 m = matrix();
    const Gear::Vec3 c{m.m[4] * l.y + l.x * m.m[0] + m.m[8] * l.z + m.m[12],
                       m.m[1] * l.x + m.m[5] * l.y + m.m[9] * l.z + m.m[13],
                       m.m[2] * l.x + m.m[6] * l.y + m.m[10] * l.z + m.m[14]};

    return {p.x * 0.39999998f + c.x * 0.6f, p.y * 0.39999998f + c.y * 0.6f, p.z * 0.39999998f + c.z * 0.6f};
}

void PhysicsBody::applyImpulseAt(Gear::Vec3 j, Gear::Vec3 p, bool shot, bool wake) {
    // 0x724A30
    if (isStatic()) return;  // vt+0xC
    if (shot) j = shotImpulse(j);

    // 0x87FC10: unless asleep (+0x4B & 0xF) and not woken
    LyN::MotionLibrary::RigidBody* r = rigid();
    if (!r) return;
    if (r->sleepState() != 2 || wake) {
        r->applyImpulse({j.x, j.y, j.z}, {p.x, p.y, p.z});  // 0x8EBCA0
        if (wake)
            if (LyN::MotionLibrary::World* w = r->world()) w->wakeBody(*r);  // 0x890C60
    }
}

void PhysicsBody::setInserted(bool on) {
    // 0x752160
    if (on == bool(flags & 0x800)) return;
    flags = on ? flags | 0x800 : flags & ~0x800u;
    updateActive();
}

void PhysicsBody::setApplied(bool on) {
    // 0x7403F0
    if (on == bool(flags & 2)) return;
    flags = on ? flags | 2 : flags & ~2u;
    updateActive();
}

void PhysicsBody::updateActive() {
    // 0x729D10: active with flags 2, 1 and 0x800. An inactive one first has its overlaps' exits
    // marked (0x799F00) and, a floating zone, its bodies let go (0x79C010). [I] Its overlaps'
    // ignore (0x726010) isn't released: none exist yet (docs/deviations.md T51 (9))
    const bool active = (flags & 2) && enabled() && (flags & 0x800);
    if (!active) {
        markOverlapsExited();
        if (isFloatingZone()) releaseFloatingZone();
    }

    library_->setEnabled(active);  // 0x878BF0
    if (!active)
        if (LyN::MotionLibrary::RigidBody* r = rigid()) r->linearVelocity = r->angularVelocity = {};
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
    return library_->kind() == LyN::MotionLibrary::Body::kRigid && library_->keyframed();
}

void PhysicsBody::setKeyframed(bool on) {
    // 0x729350
    if (isStatic() || on == keyframed()) return;
    library_->setKeyframed(on);  // 0x880090 (vt+0x44, then the wake)
    if (LyN::MotionLibrary::World* w = library_->world()) w->wakeBody(*library_);

    // [I] 0x72A380: its .mtn body's type set to 1 or 2 (a readback into the file's data, not
    // mirrored: docs/deviations.md T51 (5))
    for (auto& s : shapes_) s->swapRagdollGroup(on);  // 0x79FD00, 0x7A0320
    updateLists(false);
    entity_.updateLists();

    // Leaving it, the bodies its box overlaps ignored until apart (0x726080, the .mtn flag 0x800).
    // 0x72A700 then calls an empty function (0x627F00) for each shape: nothing to do
    if (!on) ignoreOverlappedBodies();
}

void PhysicsBody::setIgnoreOverlapOnUnkeyframe(bool on) { flags = on ? flags | 0x2000 : flags & ~0x2000u; }

void PhysicsBody::setFlag1000(bool on) {
    // 0x728FF0 -> 0x878BC0
    library_->flags6E = u8(on ? library_->flags6E | LyN::MotionLibrary::Body::Flag40
                              : library_->flags6E & ~LyN::MotionLibrary::Body::Flag40);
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
    if (in && floatingZone)
        PhysicsWorld::listAdd(world.buoyancy, this);  // 0x724110: in a floating zone (+0x98)
    else
        PhysicsWorld::listRemove(world.buoyancy, this);  // 0x7285D0
}

void PhysicsBody::setGroup(u32 group, bool fromTable) {
    // 0x728BB0
    for (auto& s : shapes_) s->setGroup(group, fromTable);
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
        for (size_t j = 0; j < i; j++)
            if (contacts_[j].other == contacts_[i].other) {
                seen = true;
                break;
            }
        if (seen) continue;
        ContactReport r = ContactReport::from(contacts_[i]);  // 0x7A0990

        // 0x7A07F0 / 0x7A08E0: each side's object (its entity's MTN modifier's, +0x20), destroyed
        auto destroyed = [](const PhysicsBody* b) {
            const LyN::Objects::GameObject* o = b ? b->entity().ownerObject() : nullptr;
            return o && o->destroyed;
        };

        if (!destroyed(r.body) && !destroyed(r.other)) reports_.push_back(r);  // 0x79AE00
    }

    contacts_.clear();  // 0x7991B0
}

void PhysicsBody::gatherOverlaps() {
    // 0x799DB0: the buffer's growth (50, then 1.2 times what's needed, 0x79B4B0) only sizes its
    // allocation
    const u32 n = LyN::MotionLibrary::bodyOverlaps(*library_, overlaps_);  // 0x878AB0, appended (0x79B160)
    overlapCounts_.push_back(n);                             // 0x857EC0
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
        for (size_t j = 0; j < start; j++)
            if (overlaps_[j].other == overlaps_[i].other && overlaps_[j].state == overlaps_[i].state) {
                seen = true;
                break;
            }
        if (seen) continue;

        // 0x798FE0, 0x846EC0: the state and the library bodies' wrappers (0xA78BE0)
        OverlapReport r;
        r.state = overlaps_[i].state;
        r.body = static_cast<PhysicsBody*>(overlaps_[i].body->userData);
        r.other = static_cast<PhysicsBody*>(overlaps_[i].other->userData);

        // 0x846D50 / 0x846E80: each side's object (its entity's MTN modifier's, +0x20), destroyed
        auto destroyed = [](const PhysicsBody* b) {
            const LyN::Objects::GameObject* o = b ? b->entity().ownerObject() : nullptr;
            return o && o->destroyed;
        };

        if (!destroyed(r.body) && !destroyed(r.other)) overlapReports_.push_back(r);  // 0x79AEC0
    }

    overlaps_.clear();       // 0x799210
    overlapCounts_.clear();  // 0x6B00D0
}

bool PhysicsBody::collides() const {
    // 0x7262A0
    for (const auto& sh : shapes_)
        if (sh->detects()) return true;
    return false;
}

void PhysicsBody::boxGet(Gear::Vec3 minMax[2]) const {
    // 0x725480 -> 0x8789A0: the proxy's box (+4)
    minMax[0] = library_->proxy.aabb.min;
    minMax[1] = library_->proxy.aabb.max;
}

void PhysicsBody::queryFlagsSet(u64 flags) {
    // 0x728DA0 -> 0x7A0180 -> 0x87B640
    for (auto& s : shapes_) s->setQueryFlags(flags);
}

void PhysicsBody::collisionSet(bool on) {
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

void PhysicsBody::worldCenterOfMassGet(Gear::Vec3* out) const {
    // 0x725FB0 -> 0x48D030: local centre through the body's matrix.
#pragma clang fp contract(off)
    const Gear::Vec3 c = localCenterOfMass();
    const Gear::Mat4 m = matrix();
    *out = {((m.m[4] * c.y + c.x * m.m[0]) + m.m[8] * c.z) + m.m[12],
            ((m.m[1] * c.x + m.m[5] * c.y) + m.m[9] * c.z) + m.m[13],
            ((m.m[2] * c.x + m.m[6] * c.y) + m.m[10] * c.z) + m.m[14]};
}

// The body wrapper's two halves of the pairs it ignores (docs/formats/motion.md 4.2): ignoring the
// bodies its box overlaps when its collision comes on (0x726080), and taking them back once they're
// apart (0x72A600).
void PhysicsBody::ignoreOverlappedBodies() {
    // 0x726080: only a body with the .mtn flag 0x800 (the wrapper's 0x2000: the ragdolls' bodies, the
    // doors')
    if (!(flags & 0x2000)) return;

    // Its box asked of the Main World, room for 20 hits (0xC94640), the context's queries run
    BodyBoxQuery query;
    query.setBox(*this);
    query.queryWorld(0, 0x14);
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
    u32 mask = 0x1000;
    for (auto& shape : body.shapes()) {
        const u32 group = shape->group();
        if (group == 0xC || group == 1) {
            mask |= 0x20000;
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

PhysicsBody* BodyBoxQuery::hitBody(u32 i) const {
    // 0x725C80: the hit at `i` of the result's count, else none; the hit's +8
    if (!result_ || i >= hitCount()) return nullptr;
    const physics::CastHit* h = result_->hitGet(i32(i));
    return h ? dynamic_cast<PhysicsBody*>(h->bodyGet()) : nullptr;
}

}  // namespace LyN::Motion
