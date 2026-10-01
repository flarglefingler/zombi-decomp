#pragma once

#include "abi/handles.h"

// The TBL_* natives of the AI function table (abi/ai_function_table.h), on a table modifier
// (tbl/modifier.h). A handle that isn't a table does nothing (reads give 0 or null).
namespace tbl {

void TBL_SetShape(zd_MDF* table, i64 shape);                         // 0x73AD90 -> 0x69EC70(shape + 1)
i64 TBL_NumShapesGet(zd_MDF* table);                                 // 0x73AA40 -> 0x6A0DF0
zd_OBJ* TBL_ObjGetById(zd_MDF* table, i64 channel, i64 id);          // 0x73AC20 -> 0x6A0D50
i64 TBL_NumShapeObjsGet(zd_MDF* table);                              // 2693, 0x73A8E0 -> 0x6A0E10
i64 TBL_ShapeObjsGet(zd_MDF* table, zd_OBJ** out, i64 count);        // 2694, 0x73B0B0 -> 0x6A0EB0

}  // namespace tbl
