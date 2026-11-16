#pragma once

#include "Abi/handles.h"

// The MTH_FloatCurve* natives of the AI function table (Abi/ai_function_table.h): a curve
// handle is a k3d::Curve (k3d/curve.h). A null curve gives 0.
namespace mth {

f32 MTH_FloatCurve(MathCurve* curve, f32 x);  // 0x64FB60 -> k3d::Curve::evaluate (0xB61450)
f32 MTH_FloatCurveMaxXGet(MathCurve* curve);  // 0x64F820: pCurve->maxx
f32 MTH_FloatCurveMaxYGet(MathCurve* curve);  // 0x64F8A0: pCurve->maxy
f32 MTH_FloatCurveMinXGet(MathCurve* curve);  // 0x64F920: pCurve->minx

}  // namespace mth
