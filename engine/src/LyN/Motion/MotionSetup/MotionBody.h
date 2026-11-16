#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Motion/MotionSetup/File.h"
#include "Sound/SLib/Resources/Smp.h"

// A .mtn body at run time (0x73C050, vtable 0xCA2E84 and its type's: static 0xCA2EA0, dynamic
// 0xCA2EBC, the zones 0xCA2ED8 / 0xCA2EF4 / 0xCA2F10; docs/formats/motion.md 1c, 4.3): its data,
// its modifier, its body wrapper (+0x10), and what the engine does with it each frame: its target
// (the object or its bone), the drive toward it, the evolutions.
namespace LyN::MotionLibrary {
class ShapeMesh;
}
namespace LyN::Objects {
class GameObject;
}

namespace LyN::Motion {

class Modifier;
class PhysicsBody;
class PhysicsEntity;
struct MeshGeometry;

class MotionBody {
public:
    MotionBody(Modifier& owner, const Body& data, u32 index)
        : disabled(data.flags & 0x40), owner_(owner), data_(data), index_(index) {}
    MotionBody(const MotionBody&) = delete;
    MotionBody& operator=(const MotionBody&) = delete;

    const Body& data() const { return data_; }
    u32 index() const { return index_; }
    Modifier& owner() const { return owner_; }
    PhysicsBody* wrapper() const { return wrapper_; }  // +0x10

    // vt+0xC: the library body of its type (static 0x73EAB0, dynamic 0x73E5C0, floating zone
    // 0x73E630, repulsive zone 0x73E8C0, door zone 0x73E4E0) and its wrapper in the entity, bound
    // (0x741160), its shapes made and its properties applied (0x73E0F0)
    void create(PhysicsEntity& entity);

    // 0x73F200: the matrix it follows: linked 0 its object's, linked 1 its bone's in the world
    // (0x637A70: skeleton[bone] × object); without a skeleton or an unknown channel the identity;
    // then orthonormalised (0xB6B760)
    Gear::Mat4 target() const;

    // 0x740350: placed on its target (vt+0x78); a body that isn't static has its velocities zeroed
    void resetToTarget();

    // 0x741220: the frame's drive (the pre-frame list, with the frame dt), by its wrapper's move
    // mode (vt+0x14C): 0 a body that isn't bone-linked teleported to its target when it's left it
    // (by more than 1e−4 on a row's x, y or z); 1 driven by velocity (0x7267B0, at most 100 m/s and
    // 1000π rad/s) toward its target or, in a pose blend, toward the blend of the captured pose
    // and the animation's local matrix (0xBB8290) in its parent body's frame (or its object's);
    // 2 its parent joint's motor toward the animation (0x7264D0 with the inverse of the local
    // matrix); 3 teleported to its target
    void prePhysics(f32 dt);

    // 0x73CEF0: its bone's matrix in its object (0x637F50) against its parent body's bone's
    // (mth::mulRigidInverse); a root's own; the identity when the object has no skeleton
    Gear::Mat4 animLocal() const;

    // The post-frame write-back (0x752260's per body): 0x740E40, the bones between its bone and its
    // parent body's (excluded) back at their bind locals, then 0x741D70: unless in mode 3, in mode 1
    // outside a pose blend, or in mode 0 asleep and not bone-linked, its physics matrix into its
    // object (0x62FA40, 0x62FBE0) or into its bone's local against the bone's parent's world matrix
    // (or the object's for a root; 0x740540, 0x73C930)
    void writeBack();

    // The evolutions (0x742030's state, docs/formats/motion.md 4.5): a pose blend (0x73F4B0) from
    // the pose captured now to the animation at `rate` per second, or a motor evolution (0x73F570)
    // of its parent joint's strength toward `goal`
    void startPoseBlend(f32 rate);
    void startMotorEvolution(f32 rate, f32 goal);

    // 0x742030 (the world's list +0xCC, post-frame, last to first)
    void updateEvolution(f32 dt);

    // 0x741EA0: the evolution's state reset, out of the world's list, the lists
    void endEvolution();

    // 0x73F160 / 0x740460: the strength of the .mtn constraint whose attached body it is (0x7A8990:
    // a hinge's +0x68, a spherical joint's +0x8C), set through its joint when made (0x72B5E0,
    // 0x72B790)
    f32 motorStrength() const;
    void setMotorStrength(f32 s);

    // +0x48: the evolution's type (−1 none, 0 a pose blend, 1 a motor evolution)
    i32 evolutionType = -1;
    f32 evolutionGoal = -1;   // +0x4C
    f32 evolutionRate = 0;    // +0x50
    f32 evolutionProgress = 0;  // +0x54
    Gear::Mat4 evolutionStart;  // +0x60: the pose a blend starts from (the identity at rest)

    // The .mtn body flag 0x100 the effectors set on their contact bodies (0x7A1FC0; [I] kept here,
    // the file being shared: docs/deviations.md T51 (5))
    bool effectorContact = false;

    // The .mtn body flag 0x40 (disabled), which its properties apply (0x73E0F0) and its wrapper's
    // enable writes back (0x72A2A0: set while the wrapper is disabled); [I] kept here likewise
    bool disabled = false;

    // 0x72A2A0: with a wrapper, `disabled` from its enable (vt+0xE0)
    void enableWriteBack();

    // A floating zone's effects (docs/formats/motion.md 4.8): its two visual templates (+0xE8,
    // +0xEC: the loader's objects of the keys at +0xE0, +0xE4, 0x742250 from its after-loading
    // 0x73CEB0; the splash and the ripples), null without; its sound (+0xF8: the key and SLib type
    // at +0xF0, +0xF4, 0x742140), null without
    LyN::Objects::GameObject* floatingEffect(u32 i) const { return i < 2 ? floatingEffects_[i] : nullptr; }
    const SLibSound* floatingSound(u32 i) const;

private:
    void applyProperties();  // 0x73E0F0
    void createShapes();     // each shape's vt+8 (0x7A75D0, 0x7A71F0, 0x7A72A0, 0x7A7430, 0x7A7360)
    void setTriangleMaterials(LyN::MotionLibrary::ShapeMesh& mesh, const MeshGeometry& geometry);  // 0x7A7A10
    MotionBody* parentBody() const;  // its parent body (m_parentBodyIndex), null without one
    Gear::Mat4 parentFrame() const;  // its parent body's physics matrix, or its object's
    void bindInBetween();            // 0x740E40

    void resolveFloatingEffects();  // 0x73CEB0's 0x742250 (both), 0x742140 (the sound)

    Modifier& owner_;   // +0x14
    const Body& data_;
    u32 index_;
    PhysicsBody* wrapper_ = nullptr;
    LyN::Objects::GameObject* floatingEffects_[2] = {};  // +0xE8, +0xEC
    LyN::Sound::Bank::Item floatingSound_{};           // +0xF8 (as the key and type it was loaded from)
};

}  // namespace LyN::Motion
