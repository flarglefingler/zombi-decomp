#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Gear/Math/Math.h"
#include "EdgeAnimation/EdgeSkeleton.h"
#include "Resource/ResourceContainer.h"

// Skeletons (.skn, tag SKN_, version 21, loader 0x635D20): the bones of a skinned character, as
// the SKL_* natives see them, and the Edge skeleton the animation job poses
// (docs/formats/animation.md 1.6).
namespace LyN::Skeleton {

struct Bone {
    std::string name;
    u32 hash = 0;         // bone.m_channel, the name's hash, the id SKL_* calls take (e.g. 0x9FD413BF CamProp1)
    i32 parent = -1;      // father: the parent bone's index, -1 for a root
    Gear::Mat4 local;     // bonePose: the bind transform relative to the parent (column vectors)
};

class Skeleton {
public:
    // Throws core::LoadError.
    static Skeleton load(const LyN::Resource::Resource& resource);

    const std::vector<Bone>& bones() const { return bones_; }

    // The bones' fathers, which the animation job composes with (0xC2E3A0).
    const std::vector<i32>& parents() const { return parents_; }

    // The PC Edge skeleton (skn+0x74), none when the file has none (or has morph targets, which
    // aren't read).
    const LyN::EdgeAnimation::Skeleton* edge() const { return edge_ ? &*edge_ : nullptr; }

    // Index of the bone with this hash, or -1 (0x635660).
    int find(u32 hash) const;

    // The bind pose's inverse per bone (skn+0x38): each bone's matrix in the object's space at bind
    // (skn+0x18: its local times its parent's, 0x4B0EE0; a root's local) inverted (0x4B0A90), at
    // the end of the load (0x635D20). A skinned mesh's vertices are in the object's space at bind,
    // and its palette takes them to the bones' (K3D/Visual/Skin.h).
    const std::vector<Gear::Mat4>& invBind() const { return invBind_; }

    // skn+0x18: each bone's matrix in the object's space at bind (TBL_DuplicateShapeObj's)
    const std::vector<Gear::Mat4>& bind() const { return bind_; }

private:
    std::vector<Bone> bones_;
    std::vector<i32> parents_;
    std::vector<Gear::Mat4> invBind_;
    std::vector<Gear::Mat4> bind_;
    std::optional<LyN::EdgeAnimation::Skeleton> edge_;
};

}  // namespace LyN::Skeleton
