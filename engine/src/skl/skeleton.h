#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/math.h"
#include "edge/skeleton.h"
#include "res/resource.h"

// Skeletons (.skn, tag SKN_, version 21, loader 0x635D20): the bones of a skinned character, as
// the SKL_* natives see them, and the Edge skeleton the animation job poses
// (docs/formats/animation.md 1.6).
namespace skl {

struct Bone {
    std::string name;
    u32 hash = 0;         // bone.m_channel, the name's hash, the id SKL_* calls take (e.g. 0x9FD413BF CamProp1)
    i32 parent = -1;      // father: the parent bone's index, -1 for a root
    core::Mat4 local;     // bonePose: the bind transform relative to the parent (column vectors)
};

class Skeleton {
public:
    // Throws core::LoadError.
    static Skeleton load(const res::Resource& resource);

    const std::vector<Bone>& bones() const { return bones_; }
    // The bones' fathers, which the animation job composes with (0xC2E3A0).
    const std::vector<i32>& parents() const { return parents_; }
    // The PC Edge skeleton (skn+0x74), none when the file has none (or has morph targets, which
    // aren't read).
    const edge::Skeleton* edge() const { return edge_ ? &*edge_ : nullptr; }
    // Index of the bone with this hash, or -1 (0x635660).
    int find(u32 hash) const;
    // The bone's bind transform in the skeleton's owner space (object space: the parents' locals
    // composed down to the root), what SKL_OwnerGet returns before any animation.
    core::Mat4 ownerBind(int bone) const;

private:
    std::vector<Bone> bones_;
    std::vector<i32> parents_;
    std::optional<edge::Skeleton> edge_;
};

}  // namespace skl
