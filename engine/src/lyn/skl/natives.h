#pragma once

#include "abi/handles.h"
#include "gear/math.h"

// The SKL_* natives of the AI function table (abi/ai_function_table.h), on a skeleton modifier
// (skl/modifier.h). The joint is a bone name's hash (the DLL pushes it sign-extended to 64 bits);
// the exe finds the bone with 0x635660. A handle that isn't a skeleton, or an unknown bone, gives
// identity and ignores writes.
namespace skl {

void SKL_OwnerGet(zd_MDF* skeleton, i64 joint, core::Mat4* out);
i64 SKL_BoneExists(zd_MDF* skeleton, i64 joint);  // 1886 (0x714A90): 0x635660 finds it
void SKL_GlobalGet(zd_MDF* skeleton, i64 joint, core::Mat4* out);
void SKL_OwnerSet(zd_MDF* skeleton, i64 joint, const core::Mat4* m);
void SKL_GlobalRotationGet(zd_MDF* skeleton, i64 joint, core::Mat4* out);         // 1473 (0x715C70)
void SKL_GlobalRotationSet(zd_MDF* skeleton, i64 joint, const core::Mat4* m);     // 1474 (0x715EA0)
void SKL_GlobalTranslationGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);      // 1477
void SKL_GlobalTranslationSet(zd_MDF* skeleton, i64 joint, const core::Vec3* t);  // 1478 (0x716C50)
void SKL_OwnerTranslationGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);       // 1499
void SKL_OwnerTranslationSet(zd_MDF* skeleton, i64 joint, const core::Vec3* t);   // 1500
void SKL_LocalGet(zd_MDF* skeleton, i64 joint, core::Mat4* out);                  // 1888 (0x717460)
void SKL_LocalSet(zd_MDF* skeleton, i64 joint, const core::Mat4* m);              // 1892 (0x7189E0)
void SKL_GlobalHorizonGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);          // 2004 (0x715A90)
void SKL_GlobalSightGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);            // 2005 (0x716850)
i64 SKL_RankByChannelGet(zd_MDF* skeleton, i64 joint);                            // 2458 (0x71A870)

void SKL_GlobalSet(zd_MDF* skeleton, i64 joint, const core::Mat4* matrix);
void SKL_LocalSightGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);
void SKL_LocalHorizonGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);
void SKL_LocalRotationSet(zd_MDF* skeleton, i64 joint, const core::Mat4* matrix);
void SKL_LocalBankingGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);
void SKL_GlobalBankingGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);

}  // namespace skl
