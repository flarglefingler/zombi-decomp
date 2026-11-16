#include "Math/float_curve.h"

#include "K3D/Curve.h"

namespace LyN::Math {

namespace {
const LyN::K3D::Curve* of(MathCurve* c) { return reinterpret_cast<const LyN::K3D::Curve*>(c); }
}  // namespace

f32 MTH_FloatCurve(MathCurve* curve, f32 x) { return curve ? of(curve)->evaluate(x) : 0.0f; }
f32 MTH_FloatCurveMaxXGet(MathCurve* curve) { return curve ? of(curve)->maxX : 0.0f; }
f32 MTH_FloatCurveMaxYGet(MathCurve* curve) { return curve ? of(curve)->maxY : 0.0f; }
f32 MTH_FloatCurveMinXGet(MathCurve* curve) { return curve ? of(curve)->minX : 0.0f; }

}  // namespace LyN::Math
