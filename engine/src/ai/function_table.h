#pragma once

#include "abi/ai_function_table.h"

// The AI function table the engine hands the gamecode (ai::EngineInterface vt+0xC): every native
// the engine implements, at its ABI index; the rest null. The natives live with their modules
// (act/natives.h, dyn/natives.h, skl/natives.h, obj/natives.h, mth/float_curve.h, cam/view.h, io/input.h,
// time/time.h); this is the one place they're registered.
namespace ai {

const AIFunctionTable& functionTable();

}  // namespace ai
