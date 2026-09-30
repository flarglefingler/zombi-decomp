#include "skl/modifier.h"

#include "core/log.h"
#include "res/resource.h"

namespace skl {

Modifier::Modifier(u32 fileKey, u32 objectKey, u32 sknKey, Skeleton skeleton)
    : obj::Modifier(kComponent, fileKey, objectKey), sknKey_(sknKey), skeleton_(std::move(skeleton)) {
    for (size_t i = 0; i < skeleton_.bones().size(); i++) bind_.push_back(skeleton_.ownerBind(int(i)));
    pose_ = bind_;
}

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 sklKey, u32 objectKey) {
    auto read = [&](u32 key) {
        auto bytes = library.read(key);
        if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", key));
        return res::Resource(std::move(*bytes));
    };
    // The .skl names the .skn among its references
    u32 sknKey = 0;
    const res::Resource skl = read(sklKey);
    for (const res::Ref& r : skl.refs())
        if (library.nameOf(r.key).ends_with(".skn")) sknKey = r.key;
    if (!sknKey) throw core::LoadError(core::format("%s: no .skn", library.nameOf(sklKey).c_str()));
    return std::make_unique<Modifier>(sklKey, objectKey, sknKey, Skeleton::load(read(sknKey)));
}

core::Mat4 Modifier::bone(u32 boneHash) const {
    const int b = skeleton_.find(boneHash);
    return b < 0 ? core::Mat4::identity() : pose_[size_t(b)];
}

void Modifier::boneSet(u32 boneHash, const core::Mat4& m) {
    // SKL_OwnerSet (0x71A050) stores the bone's local matrix against its parent's, so the bones
    // under it keep theirs and follow: here they're turned and moved with it.
    const int b = skeleton_.find(boneHash);
    if (b < 0) return;
    const std::vector<Bone>& bones = skeleton_.bones();
    bool hasChildren = false;
    for (const Bone& c : bones) hasChildren = hasChildren || c.parent == b;
    if (hasChildren) {
        const core::Mat4 delta = m * pose_[size_t(b)].inverse();
        for (size_t i = size_t(b) + 1; i < bones.size(); i++) {  // (parents come before their children)
            bool under = false;
            for (int p = bones[i].parent; p >= 0 && !under; p = bones[size_t(p)].parent) under = p == b;
            if (under) pose_[i] = delta * pose_[i];
        }
    }
    pose_[size_t(b)] = m;
}

}  // namespace skl
