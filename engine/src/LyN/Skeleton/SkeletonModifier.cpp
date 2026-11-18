#include "Skeleton/SkeletonModifier.h"

#include "Gear/Logging/Log.h"
#include "Math/Matrices.h"
#include "Objects/GameObject.h"
#include "Resource/ResourceContainer.h"

// The skeleton modifier (component class 6): its pose buffers and the setters the SKL_* natives call.
// Order: the file-local constants and read statistics, construction and loading, the pose buffers (poseSet,
// localsChanged, ownersUpdate and the owner readers), the component's hooks (prepare, stateChange, enterWorld, bind),
// then the bone setters and getters, which each compose a bone's local or owner matrix with its parent's.
// The class comment (the three flags, the two owner buffers) is in Skeleton/SkeletonModifier.h; the natives are in
// Skeleton/Skeleton.h. Specified by docs/formats/animation.md 1.6 and docs/gore.md 7.2.

namespace LyN::Skeleton {

namespace {

constexpr u32 kHips = 0xDED10611;  // "Hips" (0x6382C0 pushes the hash)

// stateChange's flags (0x6382C0): the object moved
constexpr u32 kStateObjectMoved = 2;

ReadStats stats;

}  // namespace

ReadStats readStats() { return stats; }

Modifier::Modifier(u32 fileKey, u32 objectKey, u32 sknKey, Skeleton skeleton)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), sknKey_(sknKey), skeleton_(std::move(skeleton)) {
    // The bind pose: the bones' locals, the owners computed at the first access
    for (const Bone& bone : skeleton_.bones()) locals_.push_back(bone.local);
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
    for (const LyN::Resource::Ref& ref : skl.refs())
        if (library.nameOf(ref.key).ends_with(".skn")) sknKey = ref.key;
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
        const i32 parent = parents[i];
        if (parent < 0) {
            owners[i] = locals_[i];
            continue;
        }

        const f32* localRows = locals_[i].m;
        const f32* parentRows = owners[size_t(parent)].m;
        f32* ownerRows = owners[i].m;

        // The 4x4 matrix as four rows of four; row 3 is the translation row
        for (int row = 0; row < 4; row++) {
            for (int column = 0; column < 4; column++) {
                f32 value =
                    (localRows[4 * row] * parentRows[column] + localRows[4 * row + 1] * parentRows[4 + column]) +
                    localRows[4 * row + 2] * parentRows[8 + column];

                if (row == 3) value = value + parentRows[12 + column];
                ownerRows[4 * row + column] = value;
            }
        }
    }

    ownersValid_ = true;
}

Gear::Mat4 Modifier::bone(u32 boneHash) {
    const int boneIndex = skeleton_.find(boneHash);  // 0x635660
    if (boneIndex < 0) return Gear::Mat4::identity();

    if (!ownersValid_) ownersUpdate();  // 0x637F50

    stats.reads++;
    if (index_ != latest_) stats.older++;

    return owners_[index_][size_t(boneIndex)];
}

Gear::Mat4 Modifier::boneDrawn(u32 boneHash) {
    const int boneIndex = skeleton_.find(boneHash);
    if (boneIndex < 0) return Gear::Mat4::identity();
    return renderOwners()[size_t(boneIndex)];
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
    if (!(flags & kStateObjectMoved) || !owner()) return;

    LyN::Objects::GameObject& object = *owner();
    const Gear::Mat4 world = object.matrix;  // 0xB652B0 of the object's transform block (+0x74)
    Gear::Vec3 position{world.m[12], world.m[13], world.m[14]};

    // The Hips' world translation (0x635660, 0x6379F0: its owner matrix through the object's);
    // without a Hips, the object's volume's centre (+0x64's vt+0x10, 0x6383A3: through the
    // matrix, as k3d::placeObject's) when it has one (obj::GameObject::volumeUpdate), else its
    // position
    if (const int hips = skeleton_.find(kHips); hips >= 0) {
        if (!ownersValid_) ownersUpdate();
        const Gear::Mat4 hipsWorld = LyN::Math::mul(owners_[index_][size_t(hips)], world);
        position = {hipsWorld.m[12], hipsWorld.m[13], hipsWorld.m[14]};
    } else if (object.volume && object.volume->kind != LyN::K3D::ObjectVolume::Kind::None) {
        position = LyN::K3D::volumeCenter(*object.volume, world);
    }

    for (const auto& objectModifier : object.modifiers())
        objectModifier->skinPlace(world, position, *this);  // 0x63DAC0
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
    for (const auto& objectModifier : object.modifiers()) objectModifier->skinBind(*this);
}

void Modifier::boneSet(u32 boneHash, const Gear::Mat4& matrix) {
    // 0x71A050
    const int boneIndex = skeleton_.find(boneHash);
    if (boneIndex < 0) return;

    const i32 parent = skeleton_.parents()[size_t(boneIndex)];
    if (parent < 0) {
        locals_[size_t(boneIndex)] = matrix;
    } else {
        if (!ownersValid_) ownersUpdate();
        locals_[size_t(boneIndex)] = LyN::Math::mul(matrix, LyN::Math::invertAffine(owners_[index_][size_t(parent)]));
    }

    localsChanged();
}

Gear::Mat4 Modifier::local(u32 boneHash) const {
    const int boneIndex = skeleton_.find(boneHash);  // 0x635660
    return boneIndex < 0 ? Gear::Mat4::identity() : locals_[size_t(boneIndex)];
}

void Modifier::localSet(u32 boneHash, const Gear::Mat4& matrix) {
    const int boneIndex = skeleton_.find(boneHash);
    if (boneIndex < 0) return;

    locals_[size_t(boneIndex)] = matrix;  // 0x476350
    localsChanged();
}

Gear::Vec3 Modifier::boneTranslation(u32 boneHash) {
    const Gear::Mat4 ownerMatrix = bone(boneHash);
    return {ownerMatrix.m[12], ownerMatrix.m[13], ownerMatrix.m[14]};
}

Gear::Mat4 Modifier::globalRotation(u32 boneHash) {
    // 0x715C70
    const Gear::Mat4 world = owner() ? owner()->matrix : Gear::Mat4::identity();
    const int boneIndex = skeleton_.find(boneHash);  // 0x635660
    if (boneIndex < 0) return world;

    if (!ownersValid_) ownersUpdate();
    Gear::Mat4 boneWorld = LyN::Math::mul(owners_[index_][size_t(boneIndex)], world);  // 0x6379F0
    boneWorld.m[12] = boneWorld.m[13] = boneWorld.m[14] = 0.0f;

    return boneWorld;
}

void Modifier::globalRotationSet(u32 boneHash, const Gear::Mat4& matrix) {
    // 0x715EA0
    const int boneIndex = skeleton_.find(boneHash);
    if (boneIndex < 0) return;

    const Gear::Mat4 world = owner() ? owner()->matrix : Gear::Mat4::identity();
    const i32 parent = skeleton_.parents()[size_t(boneIndex)];
    Gear::Mat4 parentWorld = world;  // 0xB65140 of the object's transform block (+0x74)

    if (parent >= 0) {
        if (!ownersValid_) ownersUpdate();
        parentWorld = LyN::Math::mul(owners_[index_][size_t(parent)], world);  // 0x6379F0
    }

    const Gear::Mat4 relative = LyN::Math::mul(matrix, LyN::Math::invertAffine(parentWorld));  // 0x4B0A90, 0x4B0EE0
    Gear::Mat4& localMatrix = locals_[size_t(boneIndex)];
    for (int row = 0; row < 3; row++)
        for (int column = 0; column < 3; column++)
            localMatrix.m[4 * row + column] = relative.m[4 * row + column];  // 0xB62580: the 3x3 only
    localsChanged();
}

void Modifier::globalSet(u32 boneHash, const Gear::Mat4& matrix) {
    // 0x7165F0: ignore an unknown channel; otherwise invert the bone's parent world matrix.
    const int boneIndex = skeleton_.find(boneHash);
    if (boneIndex < 0) return;

    const Gear::Mat4 world = owner() ? owner()->matrix : Gear::Mat4::identity();
    const i32 parent = skeleton_.parents()[size_t(boneIndex)];
    Gear::Mat4 parentWorld = world;

    if (parent >= 0) {
        if (!ownersValid_) ownersUpdate();
        parentWorld = LyN::Math::mul(owners_[index_][size_t(parent)], world);
    }

    locals_[size_t(boneIndex)] = LyN::Math::mul(matrix, LyN::Math::invertAffine(parentWorld));
    localsChanged();
}

void Modifier::globalTranslationSet(u32 boneHash, Gear::Vec3 translation) {
    // 0x716C50
    const int boneIndex = skeleton_.find(boneHash);
    if (boneIndex < 0) return;

    const Gear::Mat4 world = owner() ? owner()->matrix : Gear::Mat4::identity();
    const i32 parent = skeleton_.parents()[size_t(boneIndex)];
    Gear::Mat4 parentWorld = world;  // 0xB65140 of the object's transform block (+0x74)

    if (parent >= 0) {
        if (!ownersValid_) ownersUpdate();
        parentWorld = LyN::Math::mul(owners_[index_][size_t(parent)], world);  // 0x6379F0
    }

    // 0x4B0A90, then 0x48D030: the point through the inverse (row vectors)
    const Gear::Mat4 inverse = LyN::Math::invertAffine(parentWorld);
    const f32* rows = inverse.m;
    const Gear::Vec3 localTranslation{
        rows[4] * translation.y + translation.x * rows[0] + rows[8] * translation.z + rows[12],
        rows[1] * translation.x + rows[5] * translation.y + rows[9] * translation.z + rows[13],
        rows[2] * translation.x + rows[6] * translation.y + rows[10] * translation.z + rows[14]};

    // 0x71A890: the local's translation; the owners out of date
    Gear::Mat4& localMatrix = locals_[size_t(boneIndex)];
    localMatrix.m[12] = localTranslation.x;
    localMatrix.m[13] = localTranslation.y;
    localMatrix.m[14] = localTranslation.z;
    localsChanged();
}

void Modifier::boneTranslationSet(u32 boneHash, Gear::Vec3 translation) {
    // 0x71A640
    const int boneIndex = skeleton_.find(boneHash);
    if (boneIndex < 0) return;

    const i32 parent = skeleton_.parents()[size_t(boneIndex)];
    Gear::Vec3 localTranslation = translation;
    if (parent >= 0) {
        if (!ownersValid_) ownersUpdate();

        // 0x48D030: the point through the parent's inverse (row vectors)
        const Gear::Mat4 inverse = LyN::Math::invertAffine(owners_[index_][size_t(parent)]);
        const f32* rows = inverse.m;
        localTranslation = {rows[4] * translation.y + translation.x * rows[0] + rows[8] * translation.z + rows[12],
                            rows[1] * translation.x + rows[5] * translation.y + rows[9] * translation.z + rows[13],
                            rows[2] * translation.x + rows[6] * translation.y + rows[10] * translation.z + rows[14]};
    }

    // 0x71A890: the local's translation; the owners out of date (+0x64 = 0; +0x65 = 1, which
    // prepare() reads, 0x637560)
    Gear::Mat4& localMatrix = locals_[size_t(boneIndex)];
    localMatrix.m[12] = localTranslation.x;
    localMatrix.m[13] = localTranslation.y;
    localMatrix.m[14] = localTranslation.z;
    localsChanged();
}

}  // namespace LyN::Skeleton
