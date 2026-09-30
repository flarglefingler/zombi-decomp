#pragma once

#include "abi/handles.h"
#include "core/math.h"

// The OBJ_* natives of the AI function table (abi/ai_function_table.h), on game objects
// (obj/game_object.h). A null object does nothing (reads give 0 or null).
namespace obj {

i64 OBJ_ApplyRankGet(zd_OBJ* object);                             // 0x6CC910
void OBJ_ApplyRankSet(zd_OBJ* object, i64 rank);                  // 0x6CC9B0
zd_OBJ* OBJ_Duplicate(zd_OBJ* model);                             // 0x6CE3F0
zd_MDF* OBJ_MDFGet(zd_OBJ* object, i64 type, i64 index);          // 0x754850 -> 0x633A10
void OBJ_PosSetCut(zd_OBJ* object, const core::Vec3* position);   // 0x6D0730

}  // namespace obj
