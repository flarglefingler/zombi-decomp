#pragma once

#include <cmath>

#include "core/types.h"

// The MTH_Float* natives of the AI function table that aren't curves, and MTH_IntAbs
// (abi/ai_function_table.h).
namespace mth {

// 743 (0xBCDAD0): |x| (the sign bit cleared)
inline f32 MTH_FloatAbs(f32 x) { return std::fabs(x); }
// 0x6503D0: 1 when |value| <= 0.0001 (the constant at 0xC94B14), else 0
i64 MTH_FloatNullEpsilon(f32 value);
// 778 (0x651360): the larger of the two (a signed 64-bit compare)
inline i64 MTH_IntMax(i64 a, i64 b) { return a > b ? a : b; }
// 0x64F540: a + (b − a) × t, t clamped to 0..1
f32 MTH_FloatBlend(f32 a, f32 b, f32 t);
// 0x64FF80: b when a − b < 0, else a
f32 MTH_FloatMax(f32 a, f32 b);
// 0x6501F0: b when b − a < 0, else a
f32 MTH_FloatMin(f32 a, f32 b);
// 0x651280: the low half's absolute value, sign-extended (CDQ, XOR, SUB, CDQ: 0x80000000 stays itself)
i64 MTH_IntAbs(i64 value);

}  // namespace mth
