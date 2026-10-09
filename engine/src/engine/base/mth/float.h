#pragma once

#include "core/types.h"

// The MTH_Float* natives of the AI function table that aren't curves (abi/ai_function_table.h).
namespace mth {

// 0x6503D0: 1 when |value| <= 0.0001 (the constant at 0xC94B14), else 0
i64 MTH_FloatNullEpsilon(f32 value);
// 0x64F540: a + (b − a) × t, t clamped to 0..1
f32 MTH_FloatBlend(f32 a, f32 b, f32 t);

}  // namespace mth
