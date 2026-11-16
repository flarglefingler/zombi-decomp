#pragma once

#include "Abi/Handles.h"

// The MTH_FloatCurve* natives of the AI function table (Abi/AiFunctionTable.h): a curve
// handle is a k3d::Curve (K3D/Curve.h). A null curve gives 0.
namespace LyN::Math {

f32 MTH_FloatCurve(MathCurve* curve, f32 x);  // 0x64FB60 -> k3d::Curve::evaluate (0xB61450)
f32 MTH_FloatCurveMaxXGet(MathCurve* curve);  // 0x64F820: pCurve->maxx
f32 MTH_FloatCurveMaxYGet(MathCurve* curve);  // 0x64F8A0: pCurve->maxy
f32 MTH_FloatCurveMinXGet(MathCurve* curve);  // 0x64F920: pCurve->minx

}  // namespace LyN::Math
