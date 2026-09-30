#pragma once

#include "abi/handles.h"
#include "core/math.h"

// The ACT_* natives of the AI function table (abi/ai_function_table.h), on an action kit modifier
// (act/modifier.h). As the DLL pushes them: `tree` is 0 for the component's own tree (+0xFF0,
// 0x75BAB0) or an item's tree as ACT_TreeGet returns it; `node` is a node's pointer, as
// ACT_NodeAdd returns it. The exe dereferences both as given; here a handle that isn't the
// component's gives the default and changes nothing.
namespace act {

void ACT_MBFinalPosGet(zd_MDF* kit, i64 action, i64 item, core::Vec3* out);                 // 96
i64 ACT_NodeActionGet(zd_MDF* kit, i64 tree, i64 node);                                    // 123
void ACT_NodeActionSet(zd_MDF* kit, i64 tree, i64 node, i64 action, i64 flags);            // 126
void ACT_NodeActionSpeedSet(zd_MDF* kit, i64 tree, i64 node, f32 speed);                   // 127
i64 ACT_NodeAdd(zd_MDF* kit, i64 tree, i64 type, i64 parent);                              // 128
void ACT_NodeRatioSet(zd_MDF* kit, i64 tree, i64 node, f32 ratio);                         // 153
void ACT_TreeClear(zd_MDF* kit);                                                           // 157
i64 ACT_TreeGet(zd_MDF* kit, i64 node, i64 item);                                          // 158
i64 ACT_ActionCustomBitGet(zd_MDF* kit, i64 action, i64 item);                             // 1954
i64 ACT_ActionExists(zd_MDF* kit, i64 action);                                             // 1957
void ACT_CurActionNodeSet(zd_MDF* kit, i64 node);                                          // 1965
void ACT_TreeVarFloatSet(zd_MDF* kit, i64 tree, i64 key, f32 value);                       // 2272
i64 ACT_NodeActionIsFinished(zd_MDF* kit, i64 tree, i64 node);                             // 2476
i64 ACT_NodeActionIsTransition(zd_MDF* kit, i64 tree, i64 node);                           // 2695
i64 ACT_NodeActionNextGet(zd_MDF* kit, i64 tree, i64 node);                                // 2696
i64 ACT_TreeVarExists(zd_MDF* kit, i64 tree, i64 key);                                     // 2711

}  // namespace act
