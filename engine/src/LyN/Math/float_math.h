#pragma once

#include "Gear/Core/Types.h"

// MTH's scalar natives of the AI function table (Abi/AiFunctionTable.h).
namespace LyN::Math {

// 745, 0x64F630: cos(x) (__libm_sse2_cosf). [I] The system's cosf, which may differ from the exe's
// in the last bit.
f32 MTH_FloatCos(f32 x);

// 764, 0x650800: min + (max − min) × the engine's random table's next value (DAT_00DB9360, its
// cursor DAT_00DBB360: core::randomTable)
f32 MTH_FloatRand(f32 min, f32 max);

}  // namespace LyN::Math
