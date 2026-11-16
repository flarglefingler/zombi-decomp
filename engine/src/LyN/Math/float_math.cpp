#include "Math/float_math.h"

#include <cmath>

#include "Gear/Math/Random.h"

namespace LyN::Math {

f32 MTH_FloatCos(f32 x) { return std::cos(x); }

f32 MTH_FloatRand(f32 min, f32 max) { return (max - min) * Gear::randomTable().next() + min; }

}  // namespace LyN::Math
