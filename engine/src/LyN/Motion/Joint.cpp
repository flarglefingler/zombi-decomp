#include "Motion/Joint.h"

#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Joints/JointHinge.h"
#include "MotionLibrary/Joints/joint_point_to_point.h"
#include "MotionLibrary/Joints/joint_spherical.h"
#include "MotionLibrary/MotWorld.h"
#include "Motion/MotionSetup/mtn_constraint.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"

namespace LyN::Motion {

LyN::MotionLibrary::Constraint& Joint::addLibrary(PhysicsBody& base, PhysicsBody& attached,
                                                  std::unique_ptr<LyN::MotionLibrary::Constraint> j) {
    LyN::MotionLibrary::Entity* eb = base.library().entity();
    LyN::MotionLibrary::Entity* ea = attached.library().entity();
    if (ea != eb) return eb->world()->addConstraint(std::move(j));
    return eb->addConstraint(std::move(j));
}

std::unique_ptr<Joint> Joint::pointToPoint(PhysicsBody& base, PhysicsBody& attached, Gear::Vec3 anchorBase,
                                           Gear::Vec3 anchorAttached) {
    // 0x72B1E0
    LyN::MotionLibrary::Constraint& lib =
        addLibrary(base, attached,
                   std::make_unique<LyN::MotionLibrary::PointToPoint>(base.library(), &attached.library(), anchorBase,
                                                                      anchorAttached));
    auto joint = std::make_unique<Joint>(lib, base, attached);

    if (&base.entity() == &attached.entity()) attached.parentJoint = joint.get();
    return joint;
}

namespace {

// 0x890C60 on the library joint's body A (the library's setters end with it)
void wakeA(LyN::MotionLibrary::Constraint& c) {
    if (LyN::MotionLibrary::World* w = c.bodyA->world()) w->wakeBody(*c.bodyA);
}

}  // namespace

f32 motorGain(f32 s) {
    // 0x72AC60: c = (s − 0 ≥ 0) ? s : 0, then (1 − s ≥ 0) ? c : 1
    f32 c = (s - 0.0f >= 0.0f) ? s : 0.0f;
    if (!(1.0f - s >= 0.0f)) c = 1.0f;
    return LyN::CRuntime::libm_sse2_powf(10.0f, 6.0f * c) - 1.0f;
}

u32 Joint::kind() const { return library_->type(); }

void Joint::applyHingeMotor() {
    // 0x72B900 -> 0x87C740 (0x8F0D20: the mode, then a wake of A); the lists (0x72F9A0)
    auto& hinge = static_cast<LyN::MotionLibrary::Hinge&>(*library_);
    hinge.desc.motorMode = hingeStrength_ == 0.0f ? 0 : hingeMode_;
    wakeA(hinge);
    base_->entity().updateLists();
}

void Joint::applySphericalMotor() {
    // 0x72B970 -> 0x87C960 (0x8F19A0, a wake of A); the lists
    auto& spherical = static_cast<LyN::MotionLibrary::Spherical&>(*library_);
    spherical.desc.motorOn = sphericalStrength_ == 0.0f ? false : sphericalMotor_;
    wakeA(spherical);
    base_->entity().updateLists();
}

void Joint::setSphericalMotor(bool on) {
    // 0x72B8D0. [I] The write-back into the constraint's info (0x72BA10) isn't mirrored: the file
    // is shared (docs/deviations.md T51 (5))
    sphericalMotor_ = on;
    applySphericalMotor();
}

void Joint::setHingeMode(u32 mode) {
    // 0x72B6D0 (the info's +0x5C, 0x72B9D0, likewise)
    hingeMode_ = mode;
    applyHingeMotor();
}

void Joint::setSphericalTarget(const Gear::Mat4& m) {
    // 0x72B840: only with the motor on; the matrix's 3x3 (0x79F8A0) into the description (0x87C800)
    auto& spherical = static_cast<LyN::MotionLibrary::Spherical&>(*library_);
    if (!spherical.desc.motorOn) return;
    for (int r = 0; r < 3; r++) spherical.desc.target.row[r] = {m.m[4 * r], m.m[4 * r + 1], m.m[4 * r + 2]};
    wakeA(spherical);
}

void Joint::setHingeTarget(f32 target) {
    // 0x72B680: only when the mode isn't 0 (0x87C670 -> 0x8F0DB0)
    auto& hinge = static_cast<LyN::MotionLibrary::Hinge&>(*library_);
    if (hinge.desc.motorMode == 0) return;
    hinge.desc.motorTarget = target;
    wakeA(hinge);
}

void Joint::setStrength(f32 s) {
    // 0x7297B0: 0x72B5E0 for a hinge, 0x72B790 for a spherical joint: the gain into the
    // description (0x87C6A0 / 0x87C8A0, a wake of A), the motor applied, the strength into the
    // constraint's info (+0x68 / +0x8C: MtnConstraint::strength)
    if (link &&
        (kind() == LyN::MotionLibrary::Constraint::kHinge || kind() == LyN::MotionLibrary::Constraint::kSpherical))
        link->strength = s;
    if (kind() == LyN::MotionLibrary::Constraint::kHinge) {
        hingeStrength_ = s;
        auto& hinge = static_cast<LyN::MotionLibrary::Hinge&>(*library_);
        hinge.desc.maxForce = motorGain(s);
        wakeA(hinge);
        applyHingeMotor();
    } else if (kind() == LyN::MotionLibrary::Constraint::kSpherical) {
        sphericalStrength_ = s;
        auto& spherical = static_cast<LyN::MotionLibrary::Spherical&>(*library_);
        spherical.desc.maxForce = motorGain(s);
        wakeA(spherical);
        applySphericalMotor();
    }
}

}  // namespace LyN::Motion
