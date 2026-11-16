#pragma once

#include <memory>

#include "Abi/Physics.h"
#include "Gear/Math/Math.h"
#include "Gear/Core/Types.h"

namespace LyN::MotionLibrary {
struct Constraint;
}

// The engine's joint wrapper (0x72AB70, 0x24 bytes, vtable 0xCA2198; docs/formats/motion.md 4.6):
// the library joint it was made with, its base (+8) and attached (+0xC) body wrappers, and the
// motor's state the engine keeps beside the library's: a spherical joint's motor switch (+0x14)
// and strength (+0x18), a hinge's motor mode (+0x1C) and strength (+0x20). The strength s in
// [0, 1] becomes the library's maximum impulse rate 10^(6·s) − 1 (0x72AC60); a strength of 0
// turns the motor off (0x72B900, 0x72B970).
namespace LyN::Motion {

class PhysicsBody;
struct MtnConstraint;

class Joint final : public physics::Joint {
public:
    Joint(LyN::MotionLibrary::Constraint& library, PhysicsBody& base, PhysicsBody& attached)
        : library_(&library), base_(&base), attached_(&attached) {}

    // 0x72AC10: nothing of the library's joint released
    ~Joint() = default;

    // 0x87C2D0 / 0x87C4B0 / 0x87C3A0: the library joint of the base and attached bodies, in the
    // entity when they're of one (0x8E4420), else in the world (0x890D00)
    static LyN::MotionLibrary::Constraint& addLibrary(PhysicsBody& base, PhysicsBody& attached,
                                                      std::unique_ptr<LyN::MotionLibrary::Constraint> j);

    // 0x72B1E0: a point-to-point joint (the library's, 0x87C3A0, its name a debug name) from `base`
    // at `anchorBase` to `attached` at `anchorAttached`; `attached`'s parent joint when both are of
    // one entity
    static std::unique_ptr<Joint> pointToPoint(PhysicsBody& base, PhysicsBody& attached, Gear::Vec3 anchorBase,
                                               Gear::Vec3 anchorAttached);

    LyN::MotionLibrary::Constraint& library() { return *library_; }
    PhysicsBody& base() const { return *base_; }
    PhysicsBody& attached() const { return *attached_; }
    MtnConstraint* link = nullptr;  // +4: the engine constraint that made it

    // vt+4 (0x72B5A0 -> 0x87C1E0): the library joint's kind (3 hinge, 5 spherical, 1 point-to-point)
    u32 kind() const;

    // vt+0x10 / +0x14 (0x72B5C0, 0x72B8D0): a spherical joint's motor switch (then 0x72B970 and the
    // constraint's info +0x60, 0x72BA10)
    bool sphericalMotor() const { return sphericalMotor_; }
    void setSphericalMotor(bool on);

    // vt+0x18 (0x72B840): a spherical joint's motor target (the relative rotation, 0x79F8A0), when
    // its motor is on (0x87C800, then a wake of body A)
    void setSphericalTarget(const Gear::Mat4& m);

    // vt+0x1C / +0x20 (0x72B580, 0x72B6D0): a hinge's motor mode (then 0x72B900 and the info +0x5C,
    // 0x72B9D0)
    u32 hingeMode() const { return hingeMode_; }
    void setHingeMode(u32 mode);

    // vt+0x24 (0x72B680): a hinge's motor target, when its mode isn't 0 (0x87C670, a wake of A)
    void setHingeTarget(f32 target);

    // 0x72B5E0 / 0x72B790 (through 0x7297B0): the motor's strength: the library's gain, then the
    // motor applied, the strength kept in the constraint's info (+0x68 / +0x8C)
    void setStrength(f32 s);

    // Set at the creation (0x72B030, 0x72B2C0)
    bool sphericalMotor_ = false;  // +0x14
    f32 sphericalStrength_ = 0;    // +0x18
    u32 hingeMode_ = 0;            // +0x1C
    f32 hingeStrength_ = 0;        // +0x20

    void applyHingeMotor();      // 0x72B900
    void applySphericalMotor();  // 0x72B970

private:
    LyN::MotionLibrary::Constraint* library_;  // +0x10
    PhysicsBody* base_;         // +8
    PhysicsBody* attached_;     // +0xC
};

// 0x72AC60: 10^(6·clamp(s, 0, 1)) − 1 (__libm_sse2_powf)
f32 motorGain(f32 strength);

}  // namespace LyN::Motion
