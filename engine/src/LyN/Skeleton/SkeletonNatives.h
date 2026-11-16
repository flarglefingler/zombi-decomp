#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// The SKL_* natives of the AI function table (Abi/AiFunctionTable.h), on a skeleton modifier
// (Skeleton/SkeletonModifier.h). The joint is a bone name's hash (the DLL pushes it sign-extended to 64 bits);
// the exe finds the bone with 0x635660. A handle that isn't a skeleton, or an unknown bone, gives
// identity and ignores writes.
namespace LyN::Skeleton {

void SKL_OwnerGet(MDF* skeleton, i64 joint, Gear::Mat4* out);
i64 SKL_BoneExists(MDF* skeleton, i64 joint);  // 1886 (0x714A90): 0x635660 finds it
void SKL_GlobalGet(MDF* skeleton, i64 joint, Gear::Mat4* out);
void SKL_OwnerSet(MDF* skeleton, i64 joint, const Gear::Mat4* m);
void SKL_GlobalRotationGet(MDF* skeleton, i64 joint, Gear::Mat4* out);         // 1473 (0x715C70)
void SKL_GlobalRotationSet(MDF* skeleton, i64 joint, const Gear::Mat4* m);     // 1474 (0x715EA0)
void SKL_GlobalTranslationGet(MDF* skeleton, i64 joint, Gear::Vec3* out);      // 1477
void SKL_GlobalTranslationSet(MDF* skeleton, i64 joint, const Gear::Vec3* t);  // 1478 (0x716C50)
void SKL_OwnerTranslationGet(MDF* skeleton, i64 joint, Gear::Vec3* out);       // 1499
void SKL_OwnerTranslationSet(MDF* skeleton, i64 joint, const Gear::Vec3* t);   // 1500
void SKL_LocalGet(MDF* skeleton, i64 joint, Gear::Mat4* out);                  // 1888 (0x717460)
void SKL_LocalSet(MDF* skeleton, i64 joint, const Gear::Mat4* m);              // 1892 (0x7189E0)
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
