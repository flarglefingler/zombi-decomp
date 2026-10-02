#include "mth/float.h"

#include <cmath>

namespace mth {

i64 MTH_FloatNullEpsilon(f32 value) { return 0.0001f >= std::fabs(value) ? 1 : 0; }

}  // namespace mth
