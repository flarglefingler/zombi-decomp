#pragma once

#include <memory>

#include "Gear/Types.h"

// A .mtn constraint at run time (the object 0x7C3F10 reads, 0x2C bytes; docs/formats/motion.md 1e,
// 4.6): its info (+0x28, Motion/MotionSetup/File.h), the modifier it belongs to (+0xC) and its base body's
// index (+0x10), the modifier its attached body is in (+0x20, linked at AfterLoading, 0x7C2DA0)
// with that body's index (+0x24), and the engine's joint (+0, Motion/PhysicsEntity.h) once made.
namespace LyN::Motion {

class Joint;
class Modifier;
struct Constraint;

struct MtnConstraint {
    MtnConstraint(const Constraint& info, Modifier& own);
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
    void linkTo(Modifier* m, u32 index);

    // Its target is destroyed before it: the target's vt+0x14 (0x751E80) lets the joint's wrapper go
    // (0x7C3A00 -> 0x72B4C0, 0x87C580; the library's joint goes with the bodies), no target
    void targetLost();

    // 0x7C3590: the joint, made once when both bodies have wrappers in one world, differ and aren't
    // both static (0x7C2E20): the info's kind (vt+4: 0x7C3610 hinge, 0x7C3840 spherical, 0x72B1E0
    // point-to-point; 6-DOF [I] not made: no shipped file has one)
    void createJoint();

    const Constraint& info;           // +0x28
    Modifier& own;                    // +0xC (and the base body's index, info.baseBodyIndex)
    Modifier* target = nullptr;       // +0x20
    u32 attachedIndex = ~0u;          // +0x24
    std::unique_ptr<Joint> joint;     // +0

    // The info's motor strength (a hinge's +0x68, a spherical joint's +0x8C), which the joint's
    // strength (0x72B5E0, 0x72B790) and the motor evolutions (0x740460) write and 0x73F160 reads. [I]
    // Kept here: the info is the shared file's (docs/deviations.md T51 (5))
    f32 strength = 0;
};

}  // namespace LyN::Motion
