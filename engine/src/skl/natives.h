#pragma once

#include "abi/handles.h"
#include "core/math.h"

// The SKL_* natives of the AI function table (abi/ai_function_table.h), on a skeleton modifier
// (skl/modifier.h). The joint is a bone name's hash (the DLL pushes it sign-extended to 64 bits);
// the exe finds the bone with 0x635660. A handle that isn't a skeleton, or an unknown bone, gives
// identity and ignores writes.
namespace skl {

void SKL_OwnerGet(zd_MDF* skeleton, i64 joint, core::Mat4* out);
i64 SKL_BoneExists(zd_MDF* skeleton, i64 joint);  // 1886 (0x714A90): 0x635660 finds it
void SKL_GlobalGet(zd_MDF* skeleton, i64 joint, core::Mat4* out);
void SKL_OwnerSet(zd_MDF* skeleton, i64 joint, const core::Mat4* m);
void SKL_GlobalTranslationGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);      // 1477
void SKL_OwnerTranslationGet(zd_MDF* skeleton, i64 joint, core::Vec3* out);       // 1499
void SKL_OwnerTranslationSet(zd_MDF* skeleton, i64 joint, const core::Vec3* t);   // 1500

}  // namespace skl
