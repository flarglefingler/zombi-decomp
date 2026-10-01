#pragma once

#include "abi/handles.h"
#include "core/types.h"

// The SCR_* natives of the AI function table (abi/ai_function_table.h): the script module's
// services the gamecode calls.
namespace scr {

// 1329 (0x667E20 -> 0x63C7C0): a filter (its type in the low 16 bits, < 5; up to 5 dwords) queued
// in the world's query context (+0x6958, wor/query_filters.h) for the next zone or ray query, which
// clears it (0x63C8C0): ZDE_OverlapSnPBvBvGetAllObj reads them (the RAY_ natives aren't implemented).
void SCR_AddFilter(i64 filter, i64 a, i64 b, i64 c, i64 d);
// 1381 (0x66E120 -> 0x606D50): the object a reference names (OBJ_ObjRefGet), null once it's
// destroyed
zd_OBJ* SCR_ObjRefResolve(zd_OBJRef* ref);

}  // namespace scr
