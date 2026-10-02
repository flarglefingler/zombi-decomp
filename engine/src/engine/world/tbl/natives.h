#pragma once

#include "abi/handles.h"
#include "core/math.h"

// The TBL_* natives of the AI function table (abi/ai_function_table.h), on a table modifier
// (tbl/modifier.h). A handle that isn't a table does nothing (reads give 0 or null).
namespace tbl {

void TBL_SetShape(zd_MDF* table, i64 shape);                         // 0x73AD90 -> 0x69EC70(shape + 1)
i64 TBL_NumShapesGet(zd_MDF* table);                                 // 0x73AA40 -> 0x6A0DF0
zd_OBJ* TBL_ObjGetById(zd_MDF* table, i64 channel, i64 id);          // 0x73AC20 -> 0x6A0D50
i64 TBL_NumShapeObjsGet(zd_MDF* table);                              // 2693, 0x73A8E0 -> 0x6A0E10
i64 TBL_ShapeObjsGet(zd_MDF* table, zd_OBJ** out, i64 count);        // 2694, 0x73B0B0 -> 0x6A0EB0
i64 TBL_LinkCreate(zd_MDF* table, i64 channel, zd_OBJ* object);      // 2344, 0x73A010 -> 0x6A0580
void TBL_LinkDestroy(zd_MDF* table, i64 link);                       // 2345, 0x73A1D0 -> 0x6A09F0
i64 TBL_LinkExists(zd_MDF* table, i64 link);                         // 2703, 0x73A380
void TBL_LinkOffsetSet(zd_MDF* table, i64 link, const core::Mat4* offset);  // 2346, 0x73A740

}  // namespace tbl
