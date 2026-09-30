#pragma once

#include <string>
#include <vector>

#include "core/math.h"
#include "res/resource.h"

// Skeletons (.skn, tag SKN_): the bones of a skinned character, as the SKL_* natives see them.
// Only the bone list is read (names, hashes, parents, bind matrices); what follows it isn't
// needed yet. Used for the first-person camera bone (docs/player.md, Camera).
namespace skl {

struct Bone {
    std::string name;
    u32 hash = 0;         // the name's hash, the id SKL_* calls take (e.g. 0x9FD413BF CamProp1)
    i32 parent = -1;      // index of the parent bone, -1 for a root
    core::Mat4 local;     // bind transform relative to the parent (column vectors)
};

class Skeleton {
public:
    // Throws core::LoadError.
    static Skeleton load(const res::Resource& resource);

    const std::vector<Bone>& bones() const { return bones_; }
    // Index of the bone with this hash, or -1.
    int find(u32 hash) const;
    // The bone's bind transform in the skeleton's owner space (object space: the parents' locals
    // composed down to the root), what SKL_OwnerGet returns before any animation.
    core::Mat4 ownerBind(int bone) const;

private:
    std::vector<Bone> bones_;
};

}  // namespace skl
