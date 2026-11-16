#include "Skeleton/SkeletonNatives.h"

#include "Gear/Logging/NanTrace.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"

namespace LyN::Skeleton {

void SKL_OwnerGet(MDF* m, i64 joint, Gear::Mat4* out) {
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    *out = s ? s->bone(u32(joint)) : Gear::Mat4::identity();
}

i64 SKL_BoneExists(MDF* m, i64 joint) {
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    return s && s->skeleton().find(u32(joint)) != -1 ? 1 : 0;
}

void SKL_GlobalGet(MDF* m, i64 joint, Gear::Mat4* out) {
    // The bone's owner matrix through the object's world matrix (0x7158E0 -> 0x6379F0)
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    *out = s ? s->owner()->matrix * s->bone(u32(joint)) : Gear::Mat4::identity();
}

void SKL_OwnerSet(MDF* m, i64 joint, const Gear::Mat4* matrix) {
    if (Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent)) {
        s->boneSet(u32(joint), *matrix);
        s->posedSet();
    }
}

void SKL_GlobalRotationGet(MDF* m, i64 joint, Gear::Mat4* out) {
    // 0x715C70 (skl::Modifier::globalRotation); nothing written without a skeleton
    if (Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent)) *out = s->globalRotation(u32(joint));
}

void SKL_GlobalRotationSet(MDF* m, i64 joint, const Gear::Mat4* matrix) {
    // 0x715EA0 (skl::Modifier::globalRotationSet)
    if (Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent)) {
        s->globalRotationSet(u32(joint), *matrix);
        s->posedSet();
    }
}

void SKL_GlobalTranslationGet(MDF* m, i64 joint, Gear::Vec3* out) {
    // 0x716A30: a known bone's world matrix's translation (0x6379F0), else the owner object's
    // position (its transform's +0x80)
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    if (!s) return;
    if (s->skeleton().find(u32(joint)) == -1) {
        *out = s->owner()->posGet();
        return;
    }

    const Gear::Mat4 g = s->owner()->matrix * s->bone(u32(joint));
    *out = {g.at(0, 3), g.at(1, 3), g.at(2, 3)};
}

void SKL_GlobalTranslationSet(MDF* m, i64 joint, const Gear::Vec3* t) {
    // 0x716C50 (skl::Modifier::globalTranslationSet)
    Gear::nanTraceCheck("SKL_GlobalTranslationSet", &t->x, 3);
    if (Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent)) {
        s->globalTranslationSet(u32(joint), *t);
        s->posedSet();
    }
}

void SKL_OwnerTranslationGet(MDF* m, i64 joint, Gear::Vec3* out) {
    // 0x71A450: the owner matrix's translation (0x637F50); an unknown bone gives a global vector
    // (DAT_00DB932C), [I] taken as zero
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    *out = s ? s->boneTranslation(u32(joint)) : Gear::Vec3{};
}

void SKL_OwnerTranslationSet(MDF* m, i64 joint, const Gear::Vec3* t) {
    Gear::nanTraceCheck("SKL_OwnerTranslationSet", &t->x, 3);
    if (Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent)) {
        s->boneTranslationSet(u32(joint), *t);
        s->posedSet();
    }
}

void SKL_LocalGet(MDF* m, i64 joint, Gear::Mat4* out) {
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    *out = s ? s->local(u32(joint)) : Gear::Mat4::identity();
}

void SKL_LocalSet(MDF* m, i64 joint, const Gear::Mat4* matrix) {
    if (Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent)) {
        s->localSet(u32(joint), *matrix);
        s->posedSet();
    }
}

void SKL_GlobalHorizonGet(MDF* m, i64 joint, Gear::Vec3* out) {
    // 0x715A90: the bone's world matrix (0x6379F0), its first row; zero for an unknown bone
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    if (!s || s->skeleton().find(u32(joint)) == -1) {
        *out = {};
        return;
    }

    const Gear::Mat4 g = s->owner()->matrix * s->bone(u32(joint));
    *out = {g.at(0, 0), g.at(1, 0), g.at(2, 0)};
}

void SKL_GlobalSightGet(MDF* m, i64 joint, Gear::Vec3* out) {
    // 0x716850: the bone's world matrix (0x6379F0), its second row; zero for an unknown bone
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    if (!s || s->skeleton().find(u32(joint)) == -1) {
        *out = {};
        return;
    }

    const Gear::Mat4 g = s->owner()->matrix * s->bone(u32(joint));
    *out = {g.at(0, 1), g.at(1, 1), g.at(2, 1)};
}

i64 SKL_RankByChannelGet(MDF* m, i64 joint) {
    // 0x71A870: the bone's index (0x635660)
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    return s ? s->skeleton().find(u32(joint)) : -1;
}

void SKL_GlobalSet(MDF* m, i64 joint, const Gear::Mat4* matrix) {
    if (Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent)) {
        s->globalSet(u32(joint), *matrix);
        s->posedSet();
    }
}

void SKL_LocalSightGet(MDF* m, i64 joint, Gear::Vec3* out) {
    // 0x718B90: row Y of the local pose, zero for an unknown channel.
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    *out = {};
    if (!s || s->skeleton().find(u32(joint)) == -1) return;
    const Gear::Mat4 local = s->local(u32(joint));
    *out = {local.m[4], local.m[5], local.m[6]};
}

void SKL_LocalHorizonGet(MDF* m, i64 joint, Gear::Vec3* out) {
    // 0x717620: resolve the local pose and return its X row, zero for an unknown channel.
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    *out = {};
    if (!s || s->skeleton().find(u32(joint)) == -1) return;
    const Gear::Mat4 local = s->local(u32(joint));
    *out = {local.m[0], local.m[1], local.m[2]};
}

void SKL_LocalRotationSet(MDF* m, i64 joint, const Gear::Mat4* matrix) {
    // 0x718490 -> 0xB62580 copies only the nine rotation components.
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    if (!s || s->skeleton().find(u32(joint)) == -1) return;
    Gear::Mat4 local = s->local(u32(joint));
    for (int axis = 0; axis < 3; ++axis) {
        for (int component = 0; component < 3; ++component)
            local.m[axis * 4 + component] = matrix->m[axis * 4 + component];
    }

    s->localSet(u32(joint), local);
    s->posedSet();
}

void SKL_LocalBankingGet(MDF* m, i64 joint, Gear::Vec3* out) {
    // 0x716EA0: row Z of the local pose.
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    *out = {};
    if (!s || s->skeleton().find(u32(joint)) == -1) return;
    const Gear::Mat4 local = s->local(u32(joint));
    *out = {local.m[8], local.m[9], local.m[10]};
}

void SKL_GlobalBankingGet(MDF* m, i64 joint, Gear::Vec3* out) {
    // 0x715700: row Z of the global pose.
    Modifier* s = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    *out = {};
    if (!s || s->skeleton().find(u32(joint)) == -1) return;
    const Gear::Mat4 world = s->owner()->matrix * s->bone(u32(joint));
    *out = {world.m[8], world.m[9], world.m[10]};
}

}  // namespace LyN::Skeleton
