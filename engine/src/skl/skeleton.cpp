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
        // A 4x4 matrix stored as rows (X, Y, Z axes, then the translation; row vectors), then
        // the parent, three shorts, the name hash, an index and the name.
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
        s.bones_.push_back(std::move(b));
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
