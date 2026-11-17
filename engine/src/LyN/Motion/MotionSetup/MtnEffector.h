#pragma once

#include <memory>

#include "Gear/Types.h"

// The .mtn file's effectors and constraints as they run in the world, made from the data File.h reads.
//   MtnEffector         a .mtn effector (0x7A0D70): a command, its timer or a body's contact switches the modifier's
//                       bodies to a configuration; a pending one is in its world's list (+0xBC).
//   applyConfiguration  one configuration on one body (0x7A1630): the immediate values, then a pose blend or a motor
//                       evolution.
//   MtnConstraint       a .mtn constraint (0x7C3F10) linked to the modifier and body it attaches to; it makes the
//                       engine's joint (0x7C3590) once both bodies are in one world.
// Was: effector.h (MtnEffector, applyConfiguration), mtn_constraint.h (MtnConstraint).
// Specified in docs/formats/motion.md 1e, 1f, 4.5, 4.6.

namespace LyN::Motion {

class Joint;
class Modifier;
class MotionBody;
struct Configuration;
struct Constraint;
struct Effector;

// A .mtn effector at run time (0x7A0D70; docs/formats/motion.md 4.5): its data (Motion/MotionSetup/File.h,
// +4 .. +0x38) and its modifier (+0), its timer (+0x18). A command (0x7A0DA0) triggers it: it
// switches its modifier's bodies to its configurations at once, or when its timer runs out, or when
// one of its contact bodies touches something; pending, it's in its world's list (+0xBC), which the
// post-frame updates last to first.
class MtnEffector {
public:
    MtnEffector(Modifier& owner, const Effector& data) : owner_(owner), data_(data) {}
    MtnEffector(const MtnEffector&) = delete;
    MtnEffector& operator=(const MtnEffector&) = delete;

    const Effector& data() const { return data_; }
    Modifier& owner() const { return owner_; }

    // 0x7A1FC0: the world's pending effectors of its modifier cancelled (0x731560); applied now
    // without a timer or a contact trigger, or with a timer and f = 0; else pending (0x7A10F0), the
    // timer f (× the exe's random table's next value with m_applyOnTimerRandomDeadline), its contact
    // bodies flagged (the body's 0x100, its wrapper's effector-on-contact switch, 0x79B9B0)
    // (timerValue is the exe's f)
    void trigger(f32 timerValue);

    // 0x7A1200 (post-frame): the timer counts down by dt and fires at 0; a contact body with a
    // contact (wrapper vt+0xF4) fires and clears every contact body's flag; firing applies and
    // leaves the world's list (0x7315F0)
    void update(f32 dt);

    // 0x7A14A0: each configuration on each of its bodies (0x7A1520), then the extraction when
    // m_extractBonesAfterApply (entity vt+0x44)
    void apply();

    f32 timer = 0;  // +0x18

private:
    void contactFlagsSet(bool on);

    Modifier& owner_;  // +0
    const Effector& data_;
};

// 0x7A1630: a configuration on a body: a positive mass (vt+0x40), each damping not negative
// (vt+0x68, +0x70), a motor strength not negative (its parent joint's, 0x728F90), a move mode
// other than −1 (2 → 0 for a body without a parent body; vt+0x148), the collision group when it
// changes it (vt+0x88(group, 1)), then a pose blend (0x73F4B0) or a motor evolution (0x73F570) at
// 1/|duration| per second
void applyConfiguration(const Configuration& configuration, MotionBody& body);

// A .mtn constraint at run time (the object 0x7C3F10 reads, 0x2C bytes; docs/formats/motion.md 1e,
// 4.6): its info (+0x28, Motion/MotionSetup/File.h), the modifier it belongs to (+0xC) and its base body's
// index (+0x10), the modifier its attached body is in (+0x20, linked at AfterLoading, 0x7C2DA0)
// with that body's index (+0x24), and the engine's joint (+0, Motion/PhysicsEntity.h) once made.
struct MtnConstraint {
    MtnConstraint(const Constraint& constraintInfo, Modifier& ownerModifier);
    ~MtnConstraint();
    MtnConstraint(const MtnConstraint&) = delete;
    MtnConstraint& operator=(const MtnConstraint&) = delete;

    // 0x7C2DA0: the owner object, the loader's resource of the info's key (DAT_00DB9258, loa::Interface
    // vt+0x28 = 0xB92EE0 -> 0xB88A00: the world's object of that key, as OBJ_IsLoaded), its MOTION
    // modifier of the given rank (0x6339A0(0x44, rank)) linked (0x7C48C0) with the attached body's
    // index; none when the object has no such modifier. [I] An owner key the world has no object of
    // (the ragdolls' Zombie_Puppet_Fixed_Part_Ref.obj: a zombie's body is a copy) names the
    // modifier's own object, and a level component without an object links its own bodies
    // (docs/deviations.md T55 (1))
    void link();

    // 0x7C48C0: a new target is linked: out of the old one's back list (+0x70, 0x73EEF0), into the
    // new one's (0x857EC0), then the joint tried (0x7C3590)
    void linkTo(Modifier* newTarget, u32 bodyIndex);

    // Its target is destroyed before it: the target's vt+0x14 (0x751E80) lets the joint's wrapper go
    // (0x7C3A00 -> 0x72B4C0, 0x87C580; the library's joint goes with the bodies), no target
    void targetLost();

    // 0x7C3590: the joint, made once when both bodies have wrappers in one world, differ and aren't
    // both static (0x7C2E20): the info's kind (vt+4: 0x7C3610 hinge, 0x7C3840 spherical, 0x72B1E0
    // point-to-point; 6-DOF [I] not made: no shipped file has one)
    void createJoint();

    const Constraint& info;        // +0x28
    Modifier& own;                 // +0xC (and the base body's index, info.baseBodyIndex)
    Modifier* target = nullptr;    // +0x20
    u32 attachedIndex = ~0u;       // +0x24
    std::unique_ptr<Joint> joint;  // +0

    // The info's motor strength (a hinge's +0x68, a spherical joint's +0x8C), which the joint's
    // strength (0x72B5E0, 0x72B790) and the motor evolutions (0x740460) write and 0x73F160 reads. [I]
    // Kept here: the info is the shared file's (docs/deviations.md T51 (5))
    f32 strength = 0;
};

}  // namespace LyN::Motion
