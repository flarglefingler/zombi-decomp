#include "mth/float.h"

#include <cmath>

namespace mth {

i64 MTH_FloatNullEpsilon(f32 value) { return 0.0001f >= std::fabs(value) ? 1 : 0; }

f32 MTH_FloatBlend(f32 a, f32 b, f32 t) {
    // 0x64F540
    const f32 lo = t - 0.0f < 0.0f ? 0.0f : t;
    const f32 k = 1.0f - t < 0.0f ? 1.0f : lo;
    return (b - a) * k + a;
}

}  // namespace mth
