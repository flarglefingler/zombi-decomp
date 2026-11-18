#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Gear/Math/Math.h"
#include "EdgeAnimation/EdgeAnimation.h"
#include "Resource/ResourceContainer.h"
#include "Abi/Handles.h"

// Skeleton: the .skn skeleton file and the SKL_* natives that read and write a skeleton modifier's bones.
// Holds, in order: Bone (one joint of a skinned character), Skeleton (the bones, their bind poses and the Edge
// skeleton the animation job poses), then the declarations of the SKL_* natives of the AI function table.
// Was: the old Skeleton header (Bone, Skeleton) and the old SkeletonNatives header (the SKL_* natives).
// Specified by docs/formats/animation.md 1.6 (the .skn); the modifier the natives work on is
// Skeleton/SkeletonModifier.h.

namespace LyN::Skeleton {

// Skeletons (.skn, tag SKN_, version 21, loader 0x635D20): the bones of a skinned character, as
// the SKL_* natives see them, and the Edge skeleton the animation job poses
// (docs/formats/animation.md 1.6).
struct Bone {
    std::string name;
    u32 hash = 0;         // bone.m_channel, the name's hash, the id SKL_* calls take (e.g. 0x9FD413BF CamProp1)
    i32 parent = -1;      // father: the parent bone's index, -1 for a root
    Gear::Mat4 local;     // bonePose: the bind transform relative to the parent (column vectors)
};

class Skeleton {
public:
    // Throws core::LoadError.
    static Skeleton load(const LyN::Resource::Resource& resource);

    const std::vector<Bone>& bones() const { return bones_; }

    // The bones' fathers, which the animation job composes with (0xC2E3A0).
    const std::vector<i32>& parents() const { return parents_; }

    // The PC Edge skeleton (skn+0x74), none when the file has none (or has morph targets, which
    // aren't read).
    const LyN::EdgeAnimation::Skeleton* edge() const { return edge_ ? &*edge_ : nullptr; }

    // Index of the bone with this hash, or -1 (0x635660).
    int find(u32 hash) const;

    // The bind pose's inverse per bone (skn+0x38): each bone's matrix in the object's space at bind
    // (skn+0x18: its local times its parent's, 0x4B0EE0; a root's local) inverted (0x4B0A90), at
    // the end of the load (0x635D20). A skinned mesh's vertices are in the object's space at bind,
    // and its palette takes them to the bones' (K3D/Visual/Skin.h).
    const std::vector<Gear::Mat4>& invBind() const { return invBind_; }

    // skn+0x18: each bone's matrix in the object's space at bind (TBL_DuplicateShapeObj's)
    const std::vector<Gear::Mat4>& bind() const { return bind_; }

private:
    std::vector<Bone> bones_;
    std::vector<i32> parents_;
    std::vector<Gear::Mat4> invBind_;
    std::vector<Gear::Mat4> bind_;
    std::optional<LyN::EdgeAnimation::Skeleton> edge_;
};

// The SKL_* natives of the AI function table (Abi/AiFunctionTable.h), on a skeleton modifier
// (Skeleton/SkeletonModifier.h). The joint is a bone name's hash (the DLL pushes it sign-extended to 64 bits);
// the exe finds the bone with 0x635660. A handle that isn't a skeleton, or an unknown bone, gives
// identity and ignores writes.
void SKL_OwnerGet(MDF* skeleton, i64 joint, Gear::Mat4* out);
i64 SKL_BoneExists(MDF* skeleton, i64 joint);  // 1886 (0x714A90): 0x635660 finds it
void SKL_GlobalGet(MDF* skeleton, i64 joint, Gear::Mat4* out);
void SKL_OwnerSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix);
void SKL_GlobalRotationGet(MDF* skeleton, i64 joint, Gear::Mat4* out);         // 1473 (0x715C70)
void SKL_GlobalRotationSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix);  // 1474 (0x715EA0)
void SKL_GlobalTranslationGet(MDF* skeleton, i64 joint, Gear::Vec3* out);      // 1477
void SKL_GlobalTranslationSet(MDF* skeleton, i64 joint, const Gear::Vec3* translation);  // 1478 (0x716C50)
void SKL_OwnerTranslationGet(MDF* skeleton, i64 joint, Gear::Vec3* out);       // 1499
void SKL_OwnerTranslationSet(MDF* skeleton, i64 joint, const Gear::Vec3* translation);  // 1500
void SKL_LocalGet(MDF* skeleton, i64 joint, Gear::Mat4* out);                  // 1888 (0x717460)
void SKL_LocalSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix);  // 1892 (0x7189E0)
void SKL_GlobalHorizonGet(MDF* skeleton, i64 joint, Gear::Vec3* out);          // 2004 (0x715A90)
void SKL_GlobalSightGet(MDF* skeleton, i64 joint, Gear::Vec3* out);            // 2005 (0x716850)
i64 SKL_RankByChannelGet(MDF* skeleton, i64 joint);                            // 2458 (0x71A870)

void SKL_GlobalSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix);
void SKL_LocalSightGet(MDF* skeleton, i64 joint, Gear::Vec3* out);
void SKL_LocalHorizonGet(MDF* skeleton, i64 joint, Gear::Vec3* out);
void SKL_LocalRotationSet(MDF* skeleton, i64 joint, const Gear::Mat4* matrix);
void SKL_LocalBankingGet(MDF* skeleton, i64 joint, Gear::Vec3* out);
void SKL_GlobalBankingGet(MDF* skeleton, i64 joint, Gear::Vec3* out);

}  // namespace LyN::Skeleton
