#include "Skeleton/Skeleton.h"

#include "Gear/Logging/Log.h"
#include "Math/matrix.h"

namespace LyN::Skeleton {

Skeleton Skeleton::load(const LyN::Resource::Resource& resource) {
    resource.expectTag("SKN_");
    LyN::Resource::Reader r(resource.data());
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
        b.local = Gear::Mat4::fromRowAxes(m, {m[12], m[13], m[14]});
        b.parent = i32(r.readU32());
        r.skip(2 + 2 + 2);
        b.hash = r.readU32();
        r.skip(2);
        const u32 nameLength = r.readU32();
        const u32 nameSize = r.readU32();
        if (nameLength > nameSize) throw Gear::LoadError(".skn: bad bone name");
        b.name = r.readFixedString(nameSize);
        if (b.parent >= i32(i))
            throw Gear::LoadError(Gear::format(".skn: bone %u's parent %d comes after it", i, b.parent));
        s.parents_.push_back(b.parent);
        s.bones_.push_back(std::move(b));
    }

    // The end of the load (0x636850..0x63692A): per bone, its bind matrix in the object's space
    // (skn+0x18: a root's local copied, 0x476350; else local x the parent's, 0x4B0EE0) and its
    // inverse (0x4B0A90) pushed onto skn+0x38. Computed here, before the rest is read: they
    // depend on the bones alone.
    std::vector<Gear::Mat4> global(count);
    s.invBind_.reserve(count);
    for (u32 i = 0; i < count; i++) {
        const i32 p = s.parents_[i];
        global[i] = p < 0 ? s.bones_[i].local : LyN::Math::mul(s.bones_[i].local, global[size_t(p)]);
        s.invBind_.push_back(LyN::Math::invertAffine(global[i]));
    }

    s.bind_ = global;  // skn+0x18

    // u32 b_HasMorph (0x636950): morph targets follow when set, and they aren't read
    if (r.readU32()) {
        // Not read: no Edge skeleton (OT-1229)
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
    if (pc) s.edge_ = LyN::EdgeAnimation::Skeleton::parse({r.take(pc), pc});
    if (s.edge_ && s.edge_->numJoints() != count) {
        Gear::logCoded("SKL", Gear::Severity::Warning, 9001, "the Edge skeleton has %u joints for %u bones; not used",
                       s.edge_->numJoints(), count);
        s.edge_.reset();
    }

    return s;
}

int Skeleton::find(u32 hash) const {
    for (size_t i = 0; i < bones_.size(); i++)
        if (bones_[i].hash == hash) return int(i);
    return -1;
}

}  // namespace LyN::Skeleton
