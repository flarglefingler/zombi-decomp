#pragma once

#include <memory>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "Objects/ObjectModifier.h"
#include "Skeleton/Skeleton.h"

// The skeleton modifier (component class 6, .skl, which names the .skn): the skeleton instance,
// each bone's local matrix (+0x3C) and its matrix in the object's space (the owner matrices, two
// buffers at +0x4C and +0x58 with the index +0x48), with three flags: +0x64 (the buffer at the
// index holds the owners of the current locals), +0x65 (the locals changed) and +0x66 (an update
// ran since the last hand-over). The action kit's animation job writes the locals every frame
// (Actions/ActionModifier.h); a set through SKL_OwnerSet changes a local and the owners are recomputed from
// the locals at the next access, so the bones under it follow. The pre-render update (vt+0x3C,
// 0x637560) computes the owners of changed locals and the state change with flag 2 (0x6382C0)
// hands them to the skins and flips the index, keeping +0x64: a read before the next frame's
// animation returns the other buffer, the pose before the last update (gore.md 7.2). The gamecode
// reads and changes them through the SKL_* natives (Skeleton/Skeleton.h).
namespace LyN::Skeleton {

constexpr u32 kComponent = 6;

// (tools) What the bone reads (Modifier::bone) found: all of them, and those that returned the pose before
// the last update (the buffer flipped with +0x64 kept, gore.md 7.2)
struct ReadStats {
    u64 reads = 0;
    u64 older = 0;
};

ReadStats readStats();

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, u32 sknKey, Skeleton skeleton);

    // Loads the .skl and the .skn it references. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 sklKey, u32 objectKey);

    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    u32 sknKey() const { return sknKey_; }  // the .skn
    const Skeleton& skeleton() const { return skeleton_; }

    // The animation job's result (0xC2E3A0, waited for at the first access, 0x638D90): every
    // bone's local and owner matrix (the game's row layout, core::Mat4's storage), up to date.
    void poseSet(const std::vector<Gear::Mat4>& locals, const std::vector<Gear::Mat4>& owners);

    // A bone's matrix in the object's space (0x637F50, SKL_OwnerGet): the buffer at the index, the
    // owners recomputed first when +0x64 is clear (a set, or the animation's new locals, left them
    // out of date). After a flip with +0x64 kept that is the pose before the last update.
    // Unknown bones read as identity.
    Gear::Mat4 bone(u32 boneHash);

    // (tools) The bone's matrix as the skinned visuals draw it (renderOwners), not counted as a read.
    Gear::Mat4 boneDrawn(u32 boneHash);

    // SKL_OwnerSet (0x71A050): the bone's local becomes the matrix against its parent's owner
    // matrix (0x4B0A90, 0x4B0EE0), and the owners are out of date. Unknown bones are ignored.
    void boneSet(u32 boneHash, const Gear::Mat4& matrix);

    // SKL_OwnerTranslationGet (0x71A450): the translation of bone(). Unknown bones: zero.
    Gear::Vec3 boneTranslation(u32 boneHash);

    // SKL_OwnerTranslationSet (0x71A640): the bone's local translation becomes `translation` taken into its
    // parent's owner space (0x4B0A90, 0x48D030; a root's is `t`), its rotation kept (0x71A890), and
    // the owners are out of date. Unknown bones are ignored.
    void boneTranslationSet(u32 boneHash, Gear::Vec3 translation);

    // SKL_GlobalTranslationSet (0x716C50): the bone's local translation becomes the world point `translation`
    // through its parent's world matrix (0x6379F0; a root's, the object's world matrix, 0xB65140)
    // inverted (0x4B0A90, 0x48D030), its rotation kept (0x71A890), and the owners out of date.
    // Unknown bones are ignored.
    void globalTranslationSet(u32 boneHash, Gear::Vec3 translation);

    // [I] Whether a native set a bone (SKL_OwnerSet, SKL_OwnerTranslationSet, SKL_GlobalRotationSet,
    // SKL_GlobalTranslationSet, SKL_LocalSet): a level object's skinned visuals then draw with this
    // skeleton's pose instead of the scene's static draw (wor::Objects::renderUpdate)
    bool posed() const { return posed_; }
    void posedSet() { posed_ = true; }

    // SKL_GlobalRotationGet (0x715C70): the bone's world matrix (0x6379F0: its owner matrix
    // through the object's world matrix, 0x4B0EE0) with its translation the global vector
    // DAT_00DB932C ([I] zero); for an unknown bone the object's matrix ([I] the copy of its
    // transform block's +0x40, 0x476350, taken as its world matrix), translation included.
    Gear::Mat4 globalRotation(u32 boneHash);

    // SKL_GlobalRotationSet (0x715EA0): the bone's local 3x3 becomes `matrix` against its parent's world
    // matrix (0x6379F0; a root's, the object's world matrix, 0xB65140) inverted (0x4B0A90): the 3x3
    // of matrix × P⁻¹ (0x4B0EE0, copied by 0xB62580), its local translation kept, and the owners out of
    // date (+0x64 = 0; +0x65 = 1, which prepare() reads, 0x637560). Unknown bones are ignored.
    void globalRotationSet(u32 boneHash, const Gear::Mat4& matrix);

    // 0x7165F0: the entire matrix against the parent world matrix, including translation.
    void globalSet(u32 boneHash, const Gear::Mat4& matrix);

    // SKL_LocalGet (0x717460): the bone's local matrix (+0x3C; the animation job waited for,
    // 0x638D90), the identity (DAT_00DB9218) for an unknown bone.
    Gear::Mat4 local(u32 boneHash) const;

    // SKL_LocalSet (0x7189E0): the bone's local matrix, the owners out of date (+0x64 = 0; +0x65 = 1,
    // which prepare() reads, 0x637560). Unknown bones are ignored.
    void localSet(u32 boneHash, const Gear::Mat4& matrix);

    // Every bone's owner matrix as a read finds them (0x637F50: the buffer skl+0x4C + skl[0x48]·0xC,
    // recomputed first when +0x64 is clear).
    const std::vector<Gear::Mat4>& owners();

    // The owners the skinned visuals draw with: the buffer the last update or recompute wrote (the
    // exe's bindings hold that buffer from the hand-over, 0x63DAC0, before the flip), recomputed
    // first when +0x64 is clear. [I] The bindings' hand-over only on a state change with flag 2 isn't
    // mirrored: a skin always takes the latest pose.
    const std::vector<Gear::Mat4>& renderOwners();

    // vt+0x3C (0x637560), before the frame renders: with the locals changed (+0x65), their owners are
    // computed into the buffer at the index (0x6375E0), +0x66 set and +0x65 cleared.
    void prepare() override;

    // vt+0x1C (0x637FA0), the component's (re)init: the modifier's own (0x63EBC0: the control
    // flags), then, with its skeleton, the bind pose back in its buffers (0x637FE0: the locals and
    // the owners copied from the .skn's, 0x637770, the owners up to date, +0x64) and its own
    // object's skinned visuals bound to it (0x638050): an object with a skeleton of its own (a
    // weapon's puppet, WPN_*_PuppetFirst.obj) draws its visual with its own bones. [I] 0x71B220
    // (with +0x68: 0x71B1C0 empties a 0x408-byte block, whose readers aren't traced) isn't mirrored.
    void enterWorld() override;

    // vt+0x40 (0x6382C0): when its object moved (flag 2), its object's modifiers get the object's
    // world matrix, the Hips bone's world position (the object's own without a Hips) and this
    // skeleton (0x63DAC0 -> their vt+0x48, obj::Modifier::skinPlace); then, with an update run
    // (+0x66), the buffer index flips (0x6382A0) and +0x66 clears, +0x64 kept.
    void stateChange(u32 flags) override;

    // 0x638050: binds an object's skinned visuals to this skeleton (0x63DA50: each of the object's
    // modifiers' vt+0x44 with the bone count, the matrix buffer, the inverse bind poses (skn+0x38)
    // and the bones' hashes; obj::Modifier::skinBind).
    void bind(LyN::Objects::GameObject& object);

private:
    // 0x638420: the owner matrices from the locals, down the parents, into the buffer at the index
    // (+0x64 set). After the animation job, the job's own result (the exe's job writes the same
    // matrices, 0x6375E0).
    void ownersUpdate();

    // 0x6381C0 and the other setters: +0x64 cleared, +0x65 set
    void localsChanged();

    u32 sknKey_ = 0;
    Skeleton skeleton_;
    std::vector<Gear::Mat4> locals_;  // +0x3C
    std::vector<Gear::Mat4> owners_[2];  // +0x4C, +0x58
    u32 index_ = 0;                      // +0x48
    u32 latest_ = 0;                     // the buffer written last (renderOwners)
    std::vector<Gear::Mat4> job_;        // the animation job's owners for the current locals
    bool jobValid_ = false;
    bool posed_ = false;
    bool ownersValid_ = false;        // +0x64
    bool changed_ = false;            // +0x65
    bool updated_ = false;            // +0x66
};

}  // namespace LyN::Skeleton
