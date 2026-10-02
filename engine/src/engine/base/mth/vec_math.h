#pragma once

#include "core/math.h"

// MTH's vector natives of the AI function table (abi/ai_function_table.h).
namespace mth {

// 823 (0x653680 -> 0x478EA0): the length: (x·x + y·y) + z·z in floats, then its square root
f32 MTH_VecNorm(core::Vec3* v);

}  // namespace mth
