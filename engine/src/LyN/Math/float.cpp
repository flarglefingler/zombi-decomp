#include "Math/float.h"

#include <cmath>

#include "Gear/Math/Random.h"

namespace LyN::Math {

i64 MTH_FloatNullEpsilon(f32 value) { return 0.0001f >= std::fabs(value) ? 1 : 0; }

f32 MTH_FloatBlend(f32 a, f32 b, f32 t) {
    // 0x64F540
    const f32 lo = t - 0.0f < 0.0f ? 0.0f : t;
    const f32 k = 1.0f - t < 0.0f ? 1.0f : lo;
    return (b - a) * k + a;
}

f32 MTH_FloatMax(f32 a, f32 b) { return a - b < 0.0f ? b : a; }

f32 MTH_FloatMin(f32 a, f32 b) { return b - a < 0.0f ? b : a; }

i64 MTH_IntAbs(i64 value) {
    const u32 low = u32(value);
    const u32 sign = u32(i32(low) >> 31);
    return i64(i32((low ^ sign) - sign));
}

i64 MTH_IntRand(i64 min, i64 max) {
    const i32 r = i32(Gear::rand17().step());
    const i32 lo = i32(min), n = i32(max) - lo;
    const i32 d = n < 0 ? -n : n;

    return i64(d == 0 ? lo : r % d + lo);
}

}  // namespace LyN::Math
