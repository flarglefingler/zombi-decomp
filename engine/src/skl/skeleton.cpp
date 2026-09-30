#include "skl/skeleton.h"

#include "core/log.h"

namespace skl {

Skeleton Skeleton::load(const res::Resource& resource) {
    resource.expectTag("SKN_");
    res::Reader r(resource.data());
    Skeleton s;
    const u32 count = r.readU32();
    s.bones_.reserve(count);
    for (u32 i = 0; i < count; i++) {
        // bonePose: a 4x4 matrix stored as rows (X, Y, Z axes, then the translation; row
        // vectors); father; u16 m_flags, u32 m_symmetric; u32 m_channel (the hash); u16
        // m_oldChannel; u32 nameLen and the name (u32 size, bytes)
        f32 m[16];
        for (f32& v : m) v = r.readF32();
        Bone b;
        b.local = core::Mat4::fromRowAxes(m, {m[12], m[13], m[14]});
        b.parent = i32(r.readU32());
        r.skip(2 + 2 + 2);
        b.hash = r.readU32();
        r.skip(2);
        const u32 nameLength = r.readU32();
        const u32 nameSize = r.readU32();
        if (nameLength > nameSize) throw core::LoadError(".skn: bad bone name");
        b.name = r.readFixedString(nameSize);
        if (b.parent >= i32(i)) throw core::LoadError(core::format(".skn: bone %u's parent %d comes after it", i, b.parent));
        s.parents_.push_back(b.parent);
        s.bones_.push_back(std::move(b));
    }
    // u32 b_HasMorph (0x636950): morph targets follow when set, and they aren't read
    if (r.readU32()) {
        LOG_WARN(".skn: morph targets aren't read; no Edge skeleton");
        return s;
    }
    // u32 numBps + body parts: u32 name length, the name, u32 numWeights, (u32 rank, f32 weight) each
    const u32 parts = r.readU32();
    for (u32 i = 0; i < parts; i++) {
        r.skip(r.readU32());
        r.skip(8 * size_t(r.readU32()));
    }
    // u32 skeletonLenPC + the Edge skeleton (kept at skn+0x74); u32 skeletonLenPS3 + the PS3's
    const u32 pc = r.readU32();
    if (pc) s.edge_ = edge::Skeleton::parse({r.take(pc), pc});
    if (s.edge_ && s.edge_->numJoints() != count) {
        LOG_WARN(".skn: the Edge skeleton has %u joints for %u bones; not used", s.edge_->numJoints(), count);
        s.edge_.reset();
    }
    return s;
}

int Skeleton::find(u32 hash) const {
    for (size_t i = 0; i < bones_.size(); i++)
        if (bones_[i].hash == hash) return int(i);
    return -1;
}

core::Mat4 Skeleton::ownerBind(int bone) const {
    core::Mat4 m = core::Mat4::identity();
    for (int i = bone; i >= 0 && i < int(bones_.size()); i = bones_[i].parent) m = bones_[i].local * m;
    return m;
}

}  // namespace skl
