#pragma once

#include "core/types.h"

// MTH's scalar natives of the AI function table (abi/ai_function_table.h).
namespace mth {

// 745, 0x64F630: cos(x) (__libm_sse2_cosf). [I] The system's cosf, which may differ from the exe's
// in the last bit.
f32 MTH_FloatCos(f32 x);

}  // namespace mth
