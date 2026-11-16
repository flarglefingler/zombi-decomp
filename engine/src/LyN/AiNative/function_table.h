#pragma once

#include "Abi/ai_function_table.h"

// The AI function table the engine hands the gamecode (ai::EngineInterface vt+0xC): every native
// the engine implements, at its ABI index; the rest null. The natives live with their modules
// (Actions/natives.h, Dynamics/natives.h, Skeleton/natives.h, Objects/natives.h, Math/float_curve.h, Camera/view.h, Input/input.h,
// Time/time.h); this is the one place they're registered.
namespace ai {

const AIFunctionTable& functionTable();

}  // namespace ai
