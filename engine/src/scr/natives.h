#pragma once

#include "core/types.h"

// The SCR_* natives of the AI function table (abi/ai_function_table.h): the script module's
// services the gamecode calls.
namespace scr {

// 1329 (0x667E20 -> 0x63C7C0): a filter (its type in the low 16 bits, < 5; up to 5 dwords) queued
// in the world's query context (+0x6958) for the next zone or ray query, which clears it (0x63C8C0).
// [I] The queries that read the filters (ZDE_OverlapSnPBvBvGetAllObj, the RAY_ natives) aren't
// implemented: nothing is kept (docs/deviations.md T26).
void SCR_AddFilter(i64 filter, i64 a, i64 b, i64 c, i64 d);

}  // namespace scr
