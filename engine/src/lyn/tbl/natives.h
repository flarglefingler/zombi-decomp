#pragma once

#include "abi/handles.h"
#include "gear/math.h"

// The TBL_* natives of the AI function table (abi/ai_function_table.h), on a table modifier
// (tbl/modifier.h). A handle that isn't a table does nothing (reads give 0 or null).
namespace tbl {

void TBL_SetShape(zd_MDF* table, i64 shape);                         // 0x73AD90 -> 0x69EC70(shape + 1)
i64 TBL_NumShapesGet(zd_MDF* table);                                 // 0x73AA40 -> 0x6A0DF0
zd_OBJ* TBL_ObjGetById(zd_MDF* table, i64 channel, i64 id);          // 0x73AC20 -> 0x6A0D50

// 2724 (0x739D00): a copy of the table's shape object of that bone and id (0x6A0D50; copied
// 0x633320(1, 0, 1) and initialised 0x632560); with the table's skeleton (+0x3C) knowing the bone
// (0x635660): `bind` = the bone's bind matrix in the object's space (the .skn's +0x18, 0x476350),
// and the copy's transform = its inverse (0x4B0A90) composed with the copy's own (0xB64820,
// 0x4E41F0: a × b, row vectors), set (0x62F880(.., 1, 1)); then the copy's +0x18 bits 0x30C000
// from the shape object's (0x63E710, [I] not mirrored: no reader here). Null without the object.
zd_OBJ* TBL_DuplicateShapeObj(zd_MDF* table, i64 channel, i64 id, core::Mat4* bind);
i64 TBL_NumShapeObjsGet(zd_MDF* table);                              // 2693, 0x73A8E0 -> 0x6A0E10
i64 TBL_ShapeObjsGet(zd_MDF* table, zd_OBJ** out, i64 count);        // 2694, 0x73B0B0 -> 0x6A0EB0
i64 TBL_LinkCreate(zd_MDF* table, i64 channel, zd_OBJ* object);      // 2344, 0x73A010 -> 0x6A0580
void TBL_LinkDestroy(zd_MDF* table, i64 link);                       // 2345, 0x73A1D0 -> 0x6A09F0
i64 TBL_LinkExists(zd_MDF* table, i64 link);                         // 2703, 0x73A380
void TBL_LinkOffsetSet(zd_MDF* table, i64 link, const core::Mat4* offset);  // 2346, 0x73A740

}  // namespace tbl
