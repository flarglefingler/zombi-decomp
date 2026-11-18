#include "Skeleton/Skeleton.h"

#include "Gear/Logging/Log.h"
#include "Math/Matrices.h"
#include "Gear/Logging/NanTrace.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"

// Skeleton: the .skn loader (Skeleton::load, 0x635D20) and the SKL_* natives of the AI function table.
// Order: the .skn constants, Skeleton::load and Skeleton::find, then the natives in the table's order, followed by
// the ones the gamecode calls that have no table slot of their own (SKL_GlobalSet and the local sight, horizon,
// banking and rotation ones). Each native finds the object's skeleton modifier (component 6) and does what the
// exe's native does with the bone found by its hash (0x635660); an unknown bone reads as identity or zero.
// Was: the old Skeleton source (the loader) and the old SkeletonNatives source (the SKL_* natives).
// Specified by docs/formats/animation.md 1.6 (the .skn) and the modifier's header, Skeleton/SkeletonModifier.h.

namespace LyN::Skeleton {

namespace {

// The .skn layout (loader 0x635D20)
constexpr u32 kBoneMatrixFloats = 16;                      // a bone's bonePose: a 4x4 matrix, stored as rows
constexpr size_t kBoneFlagsAndSymmetricBytes = 2 + 2 + 2;  // u16 m_flags, u32 m_symmetric (read as 2 + 2 + 2)
constexpr size_t kBoneOldChannelBytes = 2;                 // u16 m_oldChannel
constexpr size_t kBodyPartWeightBytes = 8;                 // one (u32 rank, f32 weight) of a body part

// logCoded: the code of the Edge skeleton / bone count mismatch (the tag "SKL" stays inline, a string argument)
constexpr int kLogEdgeJointMismatch = 9001;

}  // namespace

Skeleton Skeleton::load(const LyN::Resource::Resource& resource) {
    resource.expectTag("SKN_");  // the file's tag (a string tag stays inline)
    LyN::Resource::Reader reader(resource.data());
    Skeleton skeleton;
    const u32 count = reader.readU32();

    skeleton.bones_.reserve(count);
    for (u32 i = 0; i < count; i++) {
        // bonePose: a 4x4 matrix stored as rows (X, Y, Z axes, then the translation; row
        // vectors); father; u16 m_flags, u32 m_symmetric; u32 m_channel (the hash); u16
        // m_oldChannel; u32 nameLen and the name (u32 size, bytes)
        f32 rows[kBoneMatrixFloats];
        for (f32& value : rows) value = reader.readF32();

        Bone bone;
        bone.local = Gear::Mat4::fromRowAxes(rows, {rows[12], rows[13], rows[14]});  // the translation row
        bone.parent = i32(reader.readU32());
        reader.skip(kBoneFlagsAndSymmetricBytes);
        bone.hash = reader.readU32();
        reader.skip(kBoneOldChannelBytes);

        const u32 nameLength = reader.readU32();
        const u32 nameSize = reader.readU32();
        if (nameLength > nameSize) throw Gear::LoadError(".skn: bad bone name");
        bone.name = reader.readFixedString(nameSize);

        if (bone.parent >= i32(i))
            throw Gear::LoadError(Gear::format(".skn: bone %u's parent %d comes after it", i, bone.parent));

        skeleton.parents_.push_back(bone.parent);
        skeleton.bones_.push_back(std::move(bone));
    }

    // The end of the load (0x636850..0x63692A): per bone, its bind matrix in the object's space
    // (skn+0x18: a root's local copied, 0x476350; else local x the parent's, 0x4B0EE0) and its
    // inverse (0x4B0A90) pushed onto skn+0x38. Computed here, before the rest is read: they
    // depend on the bones alone.
    std::vector<Gear::Mat4> global(count);
    skeleton.invBind_.reserve(count);
    for (u32 i = 0; i < count; i++) {
        const i32 parent = skeleton.parents_[i];
        global[i] =
            parent < 0 ? skeleton.bones_[i].local : LyN::Math::mul(skeleton.bones_[i].local, global[size_t(parent)]);
        skeleton.invBind_.push_back(LyN::Math::invertAffine(global[i]));
    }

    skeleton.bind_ = global;  // skn+0x18

    // u32 b_HasMorph (0x636950): morph targets follow when set, and they aren't read
    if (reader.readU32()) {
        // Not read: no Edge skeleton (OT-1229)
        return skeleton;
    }

    // u32 numBps + body parts: u32 name length, the name, u32 numWeights, (u32 rank, f32 weight) each
    const u32 bodyParts = reader.readU32();
    for (u32 i = 0; i < bodyParts; i++) {
        reader.skip(reader.readU32());
        reader.skip(kBodyPartWeightBytes * size_t(reader.readU32()));
    }

    // u32 skeletonLenPC + the Edge skeleton (kept at skn+0x74); u32 skeletonLenPS3 + the PS3's
    const u32 edgeSkeletonSize = reader.readU32();
    if (edgeSkeletonSize)
        skeleton.edge_ = LyN::EdgeAnimation::Skeleton::parse({reader.take(edgeSkeletonSize), edgeSkeletonSize});

    if (skeleton.edge_ && skeleton.edge_->numJoints() != count) {
        Gear::logCoded("SKL", Gear::Severity::Warning, kLogEdgeJointMismatch,
                       "the Edge skeleton has %u joints for %u bones; not used", skeleton.edge_->numJoints(), count);
        skeleton.edge_.reset();
    }

    return skeleton;
}

int Skeleton::find(u32 hash) const {
    for (size_t i = 0; i < bones_.size(); i++)
        if (bones_[i].hash == hash) return int(i);
    return -1;
}

// The SKL_* natives. `skeleton` is the skeleton modifier's handle (MDF), `joint` the bone name's hash.

void SKL_OwnerGet(MDF* skeleton, i64 joint, Gear::Mat4* out) {
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    *out = modifier ? modifier->bone(u32(joint)) : Gear::Mat4::identity();
}

i64 SKL_BoneExists(MDF* skeleton, i64 joint) {
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    return modifier && modifier->skeleton().find(u32(joint)) != -1 ? 1 : 0;
}

void SKL_GlobalGet(MDF* skeleton, i64 joint, Gear::Mat4* out) {
    // The bone's owner matrix through the object's world matrix (0x7158E0 -> 0x6379F0)
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    *out = modifier ? modifier->owner()->matrix * modifier->bone(u32(joint)) : Gear::Mat4::identity();
}

void SKL_OwnerSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix) {
    if (Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent)) {
        modifier->boneSet(u32(joint), *matrix);
        modifier->posedSet();
    }
}

void SKL_GlobalRotationGet(MDF* skeleton, i64 joint, Gear::Mat4* out) {
    // 0x715C70 (skl::Modifier::globalRotation); nothing written without a skeleton
    if (Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent))
        *out = modifier->globalRotation(u32(joint));
}

void SKL_GlobalRotationSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix) {
    // 0x715EA0 (skl::Modifier::globalRotationSet)
    if (Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent)) {
        modifier->globalRotationSet(u32(joint), *matrix);
        modifier->posedSet();
    }
}

void SKL_GlobalTranslationGet(MDF* skeleton, i64 joint, Gear::Vec3* out) {
    // 0x716A30: a known bone's world matrix's translation (0x6379F0), else the owner object's
    // position (its transform's +0x80)
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    if (!modifier) return;

    if (modifier->skeleton().find(u32(joint)) == -1) {
        *out = modifier->owner()->posGet();
        return;
    }

    const Gear::Mat4 world = modifier->owner()->matrix * modifier->bone(u32(joint));
    *out = {world.at(0, 3), world.at(1, 3), world.at(2, 3)};
}

void SKL_GlobalTranslationSet(MDF* skeleton, i64 joint, const Gear::Vec3* translation) {
    // 0x716C50 (skl::Modifier::globalTranslationSet)
    Gear::nanTraceCheck("SKL_GlobalTranslationSet", &translation->x, 3);  // 3: the vector's x, y, z
    if (Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent)) {
        modifier->globalTranslationSet(u32(joint), *translation);
        modifier->posedSet();
    }
}

void SKL_OwnerTranslationGet(MDF* skeleton, i64 joint, Gear::Vec3* out) {
    // 0x71A450: the owner matrix's translation (0x637F50); an unknown bone gives a global vector
    // (DAT_00DB932C), [I] taken as zero
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    *out = modifier ? modifier->boneTranslation(u32(joint)) : Gear::Vec3{};
}

void SKL_OwnerTranslationSet(MDF* skeleton, i64 joint, const Gear::Vec3* translation) {
    Gear::nanTraceCheck("SKL_OwnerTranslationSet", &translation->x, 3);  // 3: the vector's x, y, z
    if (Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent)) {
        modifier->boneTranslationSet(u32(joint), *translation);
        modifier->posedSet();
    }
}

void SKL_LocalGet(MDF* skeleton, i64 joint, Gear::Mat4* out) {
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    *out = modifier ? modifier->local(u32(joint)) : Gear::Mat4::identity();
}

void SKL_LocalSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix) {
    if (Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent)) {
        modifier->localSet(u32(joint), *matrix);
        modifier->posedSet();
    }
}

void SKL_GlobalHorizonGet(MDF* skeleton, i64 joint, Gear::Vec3* out) {
    // 0x715A90: the bone's world matrix (0x6379F0), its first row; zero for an unknown bone
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    if (!modifier || modifier->skeleton().find(u32(joint)) == -1) {
        *out = {};
        return;
    }

    const Gear::Mat4 world = modifier->owner()->matrix * modifier->bone(u32(joint));
    *out = {world.at(0, 0), world.at(1, 0), world.at(2, 0)};
}

void SKL_GlobalSightGet(MDF* skeleton, i64 joint, Gear::Vec3* out) {
    // 0x716850: the bone's world matrix (0x6379F0), its second row; zero for an unknown bone
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    if (!modifier || modifier->skeleton().find(u32(joint)) == -1) {
        *out = {};
        return;
    }

    const Gear::Mat4 world = modifier->owner()->matrix * modifier->bone(u32(joint));
    *out = {world.at(0, 1), world.at(1, 1), world.at(2, 1)};
}

i64 SKL_RankByChannelGet(MDF* skeleton, i64 joint) {
    // 0x71A870: the bone's index (0x635660)
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    return modifier ? modifier->skeleton().find(u32(joint)) : -1;
}

void SKL_GlobalSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix) {
    if (Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent)) {
        modifier->globalSet(u32(joint), *matrix);
        modifier->posedSet();
    }
}

void SKL_LocalSightGet(MDF* skeleton, i64 joint, Gear::Vec3* out) {
    // 0x718B90: row Y of the local pose, zero for an unknown channel.
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    *out = {};
    if (!modifier || modifier->skeleton().find(u32(joint)) == -1) return;

    const Gear::Mat4 local = modifier->local(u32(joint));
    *out = {local.m[4], local.m[5], local.m[6]};
}

void SKL_LocalHorizonGet(MDF* skeleton, i64 joint, Gear::Vec3* out) {
    // 0x717620: resolve the local pose and return its X row, zero for an unknown channel.
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    *out = {};
    if (!modifier || modifier->skeleton().find(u32(joint)) == -1) return;

    const Gear::Mat4 local = modifier->local(u32(joint));
    *out = {local.m[0], local.m[1], local.m[2]};
}

void SKL_LocalRotationSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix) {
    // 0x718490 -> 0xB62580 copies only the nine rotation components.
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    if (!modifier || modifier->skeleton().find(u32(joint)) == -1) return;

    Gear::Mat4 local = modifier->local(u32(joint));
    for (int axis = 0; axis < 3; ++axis) {
        for (int component = 0; component < 3; ++component)
            local.m[axis * 4 + component] = matrix->m[axis * 4 + component];
    }

    modifier->localSet(u32(joint), local);
    modifier->posedSet();
}

void SKL_LocalBankingGet(MDF* skeleton, i64 joint, Gear::Vec3* out) {
    // 0x716EA0: row Z of the local pose.
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    *out = {};
    if (!modifier || modifier->skeleton().find(u32(joint)) == -1) return;

    const Gear::Mat4 local = modifier->local(u32(joint));
    *out = {local.m[8], local.m[9], local.m[10]};
}

void SKL_GlobalBankingGet(MDF* skeleton, i64 joint, Gear::Vec3* out) {
    // 0x715700: row Z of the global pose.
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(skeleton, kComponent);
    *out = {};
    if (!modifier || modifier->skeleton().find(u32(joint)) == -1) return;

    const Gear::Mat4 world = modifier->owner()->matrix * modifier->bone(u32(joint));
    *out = {world.m[8], world.m[9], world.m[10]};
}

}  // namespace LyN::Skeleton
