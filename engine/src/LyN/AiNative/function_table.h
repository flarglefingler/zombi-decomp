#pragma once

#include "Abi/AiFunctionTable.h"

// The AI function table the engine hands the gamecode (ai::EngineInterface vt+0xC): every native
// the engine implements, at its ABI index; the rest null. The natives live with their modules
// (Actions/ActionNatives.h, Dynamics/DynamicsModifier.h, Skeleton/SkeletonNatives.h, Objects/ObjectNatives.h, Math/float_curve.h, Camera/View.h, Input/Input.h,
// Time/Time.h); this is the one place they're registered.
namespace LyN::AiNative {

const ::ai::AIFunctionTable& functionTable();

}  // namespace LyN::AiNative
