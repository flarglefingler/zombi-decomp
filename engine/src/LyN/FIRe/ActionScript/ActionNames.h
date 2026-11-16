#pragma once

#include "Gear/Core/Types.h"

// The SWF specification's names of the actions (SWF 3-8, and Flash Lite's FSCommand2 0x2D), for
// the trace and the errors
namespace LyN::FIRe::ActionScript {

const char* actionName(u8 code);

}  // namespace LyN::FIRe::ActionScript
