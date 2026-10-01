#pragma once

#include <memory>
#include <vector>

#include "big/archive.h"
#include "core/math.h"
#include "obj/modifier.h"
#include "skl/skeleton.h"

// The skeleton modifier (component class 6, .skl, which names the .skn): the skeleton instance,
// each bone's local matrix (+0x3C) and its matrix in the object's space (the owner matrices,
// +0x4C), with a flag saying the owner matrices are up to date (+0x64). The action kit's
// animation job writes both every frame (act/modifier.h); a set through SKL_OwnerSet changes a
// local and the owners are recomputed from the locals at the next access, so the bones under it
// follow. The gamecode reads and changes them through the SKL_* natives (skl/natives.h).
namespace skl {

constexpr u32 kComponent = 6;

class Modifier final : public obj::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, u32 sknKey, Skeleton skeleton);
    // Loads the .skl and the .skn it references. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const big::Library& library, u32 sklKey, u32 objectKey);

    std::unique_ptr<obj::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    u32 sknKey() const { return sknKey_; }  // the .skn
    const Skeleton& skeleton() const { return skeleton_; }

    // The animation job's result (0xC2E3A0, waited for at the first access, 0x638D90): every
    // bone's local and owner matrix (the game's row layout, core::Mat4's storage), up to date.
    void poseSet(const std::vector<core::Mat4>& locals, const std::vector<core::Mat4>& owners);
    // A bone's matrix in the object's space (0x637F50, SKL_OwnerGet), the owners recomputed first
    // when a set left them out of date. Unknown bones read as identity.
    core::Mat4 bone(u32 boneHash);
    // SKL_OwnerSet (0x71A050): the bone's local becomes the matrix against its parent's owner
    // matrix (0x4B0A90, 0x4B0EE0), and the owners are out of date. Unknown bones are ignored.
    void boneSet(u32 boneHash, const core::Mat4& m);
    // SKL_OwnerTranslationGet (0x71A450): the translation of bone(). Unknown bones: zero.
    core::Vec3 boneTranslation(u32 boneHash);
    // SKL_OwnerTranslationSet (0x71A640): the bone's local translation becomes `t` taken into its
    // parent's owner space (0x4B0A90, 0x48D030; a root's is `t`), its rotation kept (0x71A890), and
    // the owners are out of date. Unknown bones are ignored.
    void boneTranslationSet(u32 boneHash, core::Vec3 t);

private:
    // 0x638420: the owner matrices from the locals, down the parents.
    void ownersUpdate();

    u32 sknKey_ = 0;
    Skeleton skeleton_;
    std::vector<core::Mat4> locals_;  // +0x3C
    std::vector<core::Mat4> owners_;  // +0x4C
    bool ownersValid_ = false;        // +0x64
};

}  // namespace skl
