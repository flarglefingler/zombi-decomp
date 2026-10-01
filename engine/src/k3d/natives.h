#pragma once

#include "abi/handles.h"

// The VIS_* natives of the AI function table (abi/ai_function_table.h), on a visual modifier
// (k3d/visual_modifier.h). A handle that isn't a visual modifier does nothing.
namespace k3d {

// 1693 (0x7DA740 -> 0x4C2E50): the instance's draw mask (vi +0x18) |= set, &= ~clear
void VIS_DrawMaskSet(zd_MDF* visual, i64 set, i64 clear);

}  // namespace k3d
