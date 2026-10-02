#pragma once

#include <cmath>

#include "abi/handles.h"
#include "rabbids/interfaces.h"

// The gamecode's curves: a curve field's curve (ai::EngineInterface::zd_CurveGet, a stand-in for
// the engine resolving it when it applies the .reflx), evaluated with MTH_FloatCurve (ABI 746,
// exe 0xB61450: k3d::Curve::evaluate) and measured with MTH_FloatCurveMaxXGet / MaxYGet (748 /
// 749).
namespace rabbids {

// Null for key 0 or a curve that can't be read.
inline zd_MTH_tt_Curve* curveGet(u32 key) { return g_ai_EngineInterface->zd_CurveGet(key); }

// MTH_FloatCurve on a curve the data may leave null: the gamecode tests the handle first and
// uses a fixed value instead (`ifNull`).
inline f32 evalCurve(zd_MTH_tt_Curve* curve, f32 x, f32 ifNull) {
    return curve ? g_AIFunctionTable->MTH_FloatCurve(curve, x) : ifNull;
}

// FUN_100113d0: `from` moved toward `to` by at most `step`.
inline f32 moveToward(f32 from, f32 to, f32 step) {
    if (step < std::fabs(to - from)) return to - from >= 0 ? step * 1.0f + from : step * -1.0f + from;
    return to;
}

}  // namespace rabbids
