#include "Skeleton/SkeletonModifier.h"

#include "Gear/Logging/Log.h"
#include "Math/matrix.h"
#include "Objects/GameObject.h"
#include "Resource/ResourceContainer.h"

namespace LyN::Skeleton {

namespace {
constexpr u32 kHips = 0xDED10611;  // "Hips" (0x6382C0 pushes the hash)
ReadStats stats;
}  // namespace

ReadStats readStats() { return stats; }

Modifier::Modifier(u32 fileKey, u32 objectKey, u32 sknKey, Skeleton skeleton)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), sknKey_(sknKey), skeleton_(std::move(skeleton)) {
    // The bind pose: the bones' locals, the owners computed at the first access
    for (const Bone& b : skeleton_.bones()) locals_.push_back(b.local);
    owners_[0].resize(locals_.size());
    owners_[1].resize(locals_.size());
}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 sklKey, u32 objectKey) {
    auto read = [&](u32 key) {
        auto bytes = library.read(key);
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
        return LyN::Resource::Resource(std::move(*bytes));
    };

    // The .skl names the .skn among its references
    u32 sknKey = 0;
    const LyN::Resource::Resource skl = read(sklKey);
    for (const LyN::Resource::Ref& r : skl.refs())
        if (library.nameOf(r.key).ends_with(".skn")) sknKey = r.key;
    if (!sknKey) throw Gear::LoadError(Gear::format("%s: no .skn", library.nameOf(sklKey).c_str()));

    return std::make_unique<Modifier>(sklKey, objectKey, sknKey, Skeleton::load(read(sknKey)));
}

void Modifier::poseSet(const std::vector<Gear::Mat4>& locals, const std::vector<Gear::Mat4>& owners) {
    if (locals.size() != locals_.size() || owners.size() != owners_[0].size()) return;

    // The action kit's update (0x6E8F70) writes the locals and clears +0x64, sets +0x65 (0x476350); the
    // job's owners (the same matrices the exe's compute makes from them) are the next read's or the
    // pre-render update's
    locals_ = locals;
    localsChanged();
    job_ = owners;
    jobValid_ = true;
}

void Modifier::localsChanged() {
    ownersValid_ = false;  // +0x64
    changed_ = true;       // +0x65
    jobValid_ = false;
}

void Modifier::ownersUpdate() {
    // 0x638420 into the buffer at the index: the leading roots copied, then owner = local × the
    // parent's owner, row by row ((x·P.X + y·P.Y) + z·P.Z, + P.T for the translation row). [I] A root
    // after the first non-root would read before the buffer in the exe (none in the skeletons read so
    // far): it's copied like the leading ones.
    std::vector<Gear::Mat4>& owners = owners_[index_];
    latest_ = index_;
    if (jobValid_) {  // the animation job's result for these locals
        owners = job_;
        ownersValid_ = true;
        return;
    }

    const std::vector<i32>& parents = skeleton_.parents();
    for (size_t i = 0; i < locals_.size(); i++) {
        const i32 p = parents[i];
        if (p < 0) {
            owners[i] = locals_[i];
            continue;
        }

        const f32* l = locals_[i].m;
        const f32* P = owners[size_t(p)].m;
        f32* o = owners[i].m;

        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++) {
                f32 v = (l[4 * r] * P[c] + l[4 * r + 1] * P[4 + c]) + l[4 * r + 2] * P[8 + c];
                if (r == 3) v = v + P[12 + c];
                o[4 * r + c] = v;
            }
    }

    ownersValid_ = true;
}

Gear::Mat4 Modifier::bone(u32 boneHash) {
    const int b = skeleton_.find(boneHash);  // 0x635660
    if (b < 0) return Gear::Mat4::identity();
    if (!ownersValid_) ownersUpdate();  // 0x637F50
    stats.reads++;
    if (index_ != latest_) stats.older++;

    return owners_[index_][size_t(b)];
}

Gear::Mat4 Modifier::boneDrawn(u32 boneHash) {
    const int b = skeleton_.find(boneHash);
    if (b < 0) return Gear::Mat4::identity();
    return renderOwners()[size_t(b)];
}

const std::vector<Gear::Mat4>& Modifier::owners() {
    if (!ownersValid_) ownersUpdate();
    return owners_[index_];
}

const std::vector<Gear::Mat4>& Modifier::renderOwners() {
    if (!ownersValid_) ownersUpdate();
    return owners_[latest_];
}

void Modifier::prepare() {
    // 0x637560 (vt+0x3C): with a skeleton and the locals changed, the owners are computed into the
    // buffer at the index (0x6375E0 queues the job when +0x64 is clear; a read waits for it) and the
    // update is noted for the hand-over's flip
    if (skeleton_.bones().empty() || !changed_) return;
    if (!ownersValid_) ownersUpdate();
    updated_ = true;
    changed_ = false;
}

void Modifier::stateChange(u32 flags) {
    // 0x6382C0
    if (!(flags & 2) || !owner()) return;
    LyN::Objects::GameObject& o = *owner();
    const Gear::Mat4 world = o.matrix;  // 0xB652B0 of the object's transform block (+0x74)
    Gear::Vec3 position{world.m[12], world.m[13], world.m[14]};

    // The Hips' world translation (0x635660, 0x6379F0: its owner matrix through the object's);
    // without a Hips, the object's volume's centre (+0x64's vt+0x10, 0x6383A3: through the
    // matrix, as k3d::placeObject's) when it has one (obj::GameObject::volumeUpdate), else its
    // position
    if (const int hips = skeleton_.find(kHips); hips >= 0) {
        if (!ownersValid_) ownersUpdate();
        const Gear::Mat4 bone = LyN::Math::mul(owners_[index_][size_t(hips)], world);
        position = {bone.m[12], bone.m[13], bone.m[14]};
    } else if (o.volume && o.volume->kind != LyN::K3D::ObjectVolume::Kind::None) {
        position = LyN::K3D::volumeCenter(*o.volume, world);
    }

    for (const auto& m : o.modifiers()) m->skinPlace(world, position, *this);  // 0x63DAC0
    if (updated_) {  // 0x6382A0: the index flips, +0x64 kept
        index_ = 1 - index_;
        updated_ = false;
    }
}

void Modifier::enterWorld() {
    // 0x637FA0 (0x63EBC0, the base's control flags: obj::Modifier's)
    if (skeleton_.bones().empty()) return;  // (+0x2C: no .skn)
    for (size_t i = 0; i < locals_.size(); i++) locals_[i] = skeleton_.bones()[i].local;  // 0x637FE0
    jobValid_ = false;
    ownersUpdate();  // (the .skn's owner matrices, +0x64 = 1)
    owners_[1 - index_] = owners_[index_];
    changed_ = updated_ = false;
    if (owner()) bind(*owner());  // 0x638050(+0x20)
}

void Modifier::bind(LyN::Objects::GameObject& object) {
    // 0x638050 -> 0x63DA50
    for (const auto& m : object.modifiers()) m->skinBind(*this);
}

void Modifier::boneSet(u32 boneHash, const Gear::Mat4& m) {
    // 0x71A050
    const int b = skeleton_.find(boneHash);
    if (b < 0) return;
    const i32 parent = skeleton_.parents()[size_t(b)];
    if (parent < 0) {
        locals_[size_t(b)] = m;
    } else {
        if (!ownersValid_) ownersUpdate();
        locals_[size_t(b)] = LyN::Math::mul(m, LyN::Math::invertAffine(owners_[index_][size_t(parent)]));
    }

    localsChanged();
}

Gear::Mat4 Modifier::local(u32 boneHash) const {
    const int b = skeleton_.find(boneHash);  // 0x635660
    return b < 0 ? Gear::Mat4::identity() : locals_[size_t(b)];
}

void Modifier::localSet(u32 boneHash, const Gear::Mat4& m) {
    const int b = skeleton_.find(boneHash);
    if (b < 0) return;
    locals_[size_t(b)] = m;  // 0x476350
    localsChanged();
}

Gear::Vec3 Modifier::boneTranslation(u32 boneHash) {
    const Gear::Mat4 m = bone(boneHash);
    return {m.m[12], m.m[13], m.m[14]};
}

Gear::Mat4 Modifier::globalRotation(u32 boneHash) {
    // 0x715C70
    const Gear::Mat4 world = owner() ? owner()->matrix : Gear::Mat4::identity();
    const int b = skeleton_.find(boneHash);  // 0x635660
    if (b < 0) return world;
    if (!ownersValid_) ownersUpdate();
    Gear::Mat4 g = LyN::Math::mul(owners_[index_][size_t(b)], world);  // 0x6379F0
    g.m[12] = g.m[13] = g.m[14] = 0.0f;

    return g;
}

void Modifier::globalRotationSet(u32 boneHash, const Gear::Mat4& m) {
    // 0x715EA0
    const int b = skeleton_.find(boneHash);
    if (b < 0) return;
    const Gear::Mat4 world = owner() ? owner()->matrix : Gear::Mat4::identity();
    const i32 parent = skeleton_.parents()[size_t(b)];
    Gear::Mat4 p = world;  // 0xB65140 of the object's transform block (+0x74)

    if (parent >= 0) {
        if (!ownersValid_) ownersUpdate();
        p = LyN::Math::mul(owners_[index_][size_t(parent)], world);  // 0x6379F0
    }

    const Gear::Mat4 t = LyN::Math::mul(m, LyN::Math::invertAffine(p));  // 0x4B0A90, 0x4B0EE0
    Gear::Mat4& l = locals_[size_t(b)];
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) l.m[4 * r + c] = t.m[4 * r + c];  // 0xB62580: the 3x3 only
    localsChanged();
}

void Modifier::globalSet(u32 boneHash, const Gear::Mat4& m) {
    // 0x7165F0: ignore an unknown channel; otherwise invert the bone's parent world matrix.
    const int b = skeleton_.find(boneHash);
    if (b < 0) return;
    const Gear::Mat4 world = owner() ? owner()->matrix : Gear::Mat4::identity();
    const i32 parent = skeleton_.parents()[size_t(b)];
    Gear::Mat4 p = world;

    if (parent >= 0) {
        if (!ownersValid_) ownersUpdate();
        p = LyN::Math::mul(owners_[index_][size_t(parent)], world);
    }

    locals_[size_t(b)] = LyN::Math::mul(m, LyN::Math::invertAffine(p));
    localsChanged();
}

void Modifier::globalTranslationSet(u32 boneHash, Gear::Vec3 t) {
    // 0x716C50
    const int b = skeleton_.find(boneHash);
    if (b < 0) return;
    const Gear::Mat4 world = owner() ? owner()->matrix : Gear::Mat4::identity();
    const i32 parent = skeleton_.parents()[size_t(b)];
    Gear::Mat4 p = world;  // 0xB65140 of the object's transform block (+0x74)

    if (parent >= 0) {
        if (!ownersValid_) ownersUpdate();
        p = LyN::Math::mul(owners_[index_][size_t(parent)], world);  // 0x6379F0
    }

    // 0x4B0A90, then 0x48D030: the point through the inverse (row vectors)
    const Gear::Mat4 inv = LyN::Math::invertAffine(p);
    const f32* r = inv.m;
    const Gear::Vec3 local{r[4] * t.y + t.x * r[0] + r[8] * t.z + r[12], r[1] * t.x + r[5] * t.y + r[9] * t.z + r[13],
                           r[2] * t.x + r[6] * t.y + r[10] * t.z + r[14]};

    // 0x71A890: the local's translation; the owners out of date
    Gear::Mat4& l = locals_[size_t(b)];
    l.m[12] = local.x;
    l.m[13] = local.y;
    l.m[14] = local.z;
    localsChanged();
}

void Modifier::boneTranslationSet(u32 boneHash, Gear::Vec3 t) {
    // 0x71A640
    const int b = skeleton_.find(boneHash);
    if (b < 0) return;
    const i32 parent = skeleton_.parents()[size_t(b)];
    Gear::Vec3 local = t;
    if (parent >= 0) {
        if (!ownersValid_) ownersUpdate();

        // 0x48D030: the point through the parent's inverse (row vectors)
        const Gear::Mat4 inv = LyN::Math::invertAffine(owners_[index_][size_t(parent)]);
        const f32* r = inv.m;
        local = {r[4] * t.y + t.x * r[0] + r[8] * t.z + r[12], r[1] * t.x + r[5] * t.y + r[9] * t.z + r[13],
                 r[2] * t.x + r[6] * t.y + r[10] * t.z + r[14]};
    }

    // 0x71A890: the local's translation; the owners out of date (+0x64 = 0; +0x65 = 1, which
    // prepare() reads, 0x637560)
    Gear::Mat4& l = locals_[size_t(b)];
    l.m[12] = local.x;
    l.m[13] = local.y;
    l.m[14] = local.z;
    localsChanged();
}

}  // namespace LyN::Skeleton
