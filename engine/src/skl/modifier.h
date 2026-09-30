#pragma once

#include <memory>
#include <vector>

#include "big/archive.h"
#include "core/math.h"
#include "obj/modifier.h"
#include "skl/skeleton.h"

// The skeleton modifier (component class 6, .skl, which names the .skn): the bones and their
// current pose, each bone's matrix in the object's space. The animation sets the pose every frame
// (the action kit, act/modifier.h; the bind pose until animations are decoded, docs/deviations.md
// T1) and the gamecode reads and changes it through the SKL_* natives (skl/natives.h).
namespace skl {

constexpr u32 kComponent = 6;

class Modifier final : public obj::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, u32 sknKey, Skeleton skeleton);
    // Loads the .skl and the .skn it references. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const big::Library& library, u32 sklKey, u32 objectKey);

    std::unique_ptr<obj::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    u32 sknKey() const { return sknKey_; }  // the .skn
    // The pose back to the bind pose (the animation's, until animations exist).
    void poseReset() { pose_ = bind_; }
    // A bone's matrix in the object's space; SKL_OwnerSet's write moves its children with it.
    // Unknown bones read as identity and ignore writes.
    core::Mat4 bone(u32 boneHash) const;
    void boneSet(u32 boneHash, const core::Mat4& m);

private:
    u32 sknKey_ = 0;
    Skeleton skeleton_;
    std::vector<core::Mat4> bind_;  // each bone's bind matrix in the object's space
    std::vector<core::Mat4> pose_;
};

}  // namespace skl
