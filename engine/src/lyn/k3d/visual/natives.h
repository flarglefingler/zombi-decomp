#pragma once

#include "abi/handles.h"

// The VIS_* natives of the AI function table (abi/ai_function_table.h), on a visual modifier
// (k3d/visual/visual_modifier.h). A handle that isn't a visual modifier does nothing.
namespace scr {
class Registry;
}

namespace k3d {

// 1692 (0x7DA590): the instance's draw mask (vi +0x18); 0 for a handle that isn't a visual modifier
u32 VIS_DrawMaskGet(zd_MDF* visual);

// 1693 (0x7DA740 -> 0x4C2E50): the instance's draw mask (vi +0x18) |= set, &= ~clear
void VIS_DrawMaskSet(zd_MDF* visual, i64 set, i64 clear);
void VIS_InstanceColorSet(zd_MDF* visual, u32 rgba);
void VIS_InstanceExtraSet(zd_MDF* visual, f32 x, f32 y, f32 z);

// 1758 (0x7DB960): the .mat its parts' materials come from: the .vii's own (vi +0x94), else its
// visual's (+0x98's +0x14); null without one
zd_MAT* VIS_MaterialGet(zd_MDF* visual);

// 649 (0x7D7620): how many entries the .mat has (its +0xA)
i64 MAT_SubCountGet(zd_MAT* mat);

// VIS_MaterialGet and VIS_InstanceColorSet's stack wrappers, which the visual component's
// interface 3 registers for the scripts (0x7D7630: 0x000D0003, 0x00290003)
void zd_VisScrRegister(scr::Registry& registry);

}  // namespace k3d
