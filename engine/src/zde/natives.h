#pragma once

#include "abi/handles.h"
#include "core/math.h"

// The ZDE_* natives of the AI function table (abi/ai_function_table.h), on ZDE modifiers
// (zde/modifier.h). A null or non-ZDE modifier reads as outside.
namespace zde {

// 2406, 0x80A610 -> 0x775D90: the zone is active and the point is inside it (0 or 1; EDX cleared)
i64 ZDE_OverlapBvPos(zd_MDF* zde, const core::Vec3* position);

}  // namespace zde
