#pragma once

#include "abi/handles.h"

// The MTH_FloatCurve* natives of the AI function table (abi/ai_function_table.h): a curve
// handle is a k3d::Curve (k3d/curve.h). A null curve gives 0.
namespace mth {

f32 MTH_FloatCurve(zd_MTH_tt_Curve* curve, f32 x);  // 0x64FB60 -> k3d::Curve::evaluate (0xB61450)
f32 MTH_FloatCurveMaxXGet(zd_MTH_tt_Curve* curve);  // 0x64F820: pCurve->maxx
f32 MTH_FloatCurveMaxYGet(zd_MTH_tt_Curve* curve);  // 0x64F8A0: pCurve->maxy
f32 MTH_FloatCurveMinXGet(zd_MTH_tt_Curve* curve);  // 0x64F920: pCurve->minx

}  // namespace mth
