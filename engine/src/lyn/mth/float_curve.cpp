#include "mth/float_curve.h"

#include "k3d/curve.h"

namespace mth {

namespace {
const k3d::Curve* of(zd_MTH_tt_Curve* c) { return reinterpret_cast<const k3d::Curve*>(c); }
}  // namespace

f32 MTH_FloatCurve(zd_MTH_tt_Curve* curve, f32 x) { return curve ? of(curve)->evaluate(x) : 0.0f; }
f32 MTH_FloatCurveMaxXGet(zd_MTH_tt_Curve* curve) { return curve ? of(curve)->maxX : 0.0f; }
f32 MTH_FloatCurveMaxYGet(zd_MTH_tt_Curve* curve) { return curve ? of(curve)->maxY : 0.0f; }
f32 MTH_FloatCurveMinXGet(zd_MTH_tt_Curve* curve) { return curve ? of(curve)->minX : 0.0f; }

}  // namespace mth
