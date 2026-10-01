#pragma once

#include "abi/handles.h"
#include "core/math.h"

// The ZDE_* natives of the AI function table (abi/ai_function_table.h), on ZDE modifiers
// (zde/modifier.h). A null or non-ZDE modifier reads as outside.
namespace zde {

// 2406, 0x80A610 -> 0x775D90: the zone is active and the point is inside it (0 or 1; EDX cleared)
i64 ZDE_OverlapBvPos(zd_MDF* zde, const core::Vec3* position);
// 2402, 0x80A9F0 -> 0x7752E0: the objects whose bodies the zone's body overlaps in the physics
// library's sweep-and-prune pairs (each once, of an active object, through the filters SCR_AddFilter
// queued, then cleared, 0x63C8C0), at most `max` into `out`; how many. [I] The pairs are the
// overlapping boxes of the zones' bodies (zde/world.h, docs/deviations.md T26).
i64 ZDE_OverlapSnPBvBvGetAllObj(zd_MDF* zde, zd_OBJ** out, i64 max);

}  // namespace zde
