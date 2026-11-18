#include "Math/Float.h"

#include <cmath>

#include "Gear/Math/Random.h"
#include "K3D/Curve.h"

// Float (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   float.cpp                          (no class of its own)
//   float_curve.cpp                    (no class of its own)
//   float_math.cpp                     (no class of its own)
//   RandomSeed.cpp                     (no class of its own)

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

namespace {
const LyN::K3D::Curve* of(MathCurve* c) { return reinterpret_cast<const LyN::K3D::Curve*>(c); }
}  // namespace

f32 MTH_FloatCurve(MathCurve* curve, f32 x) { return curve ? of(curve)->evaluate(x) : 0.0f; }
f32 MTH_FloatCurveMaxXGet(MathCurve* curve) { return curve ? of(curve)->maxX : 0.0f; }
f32 MTH_FloatCurveMaxYGet(MathCurve* curve) { return curve ? of(curve)->maxY : 0.0f; }
f32 MTH_FloatCurveMinXGet(MathCurve* curve) { return curve ? of(curve)->minX : 0.0f; }

f32 MTH_FloatCos(f32 x) { return std::cos(x); }

f32 MTH_FloatRand(f32 min, f32 max) { return (max - min) * Gear::randomTable().next() + min; }

RandomSeed::RandomSeed() {
    // 0xB928A0
    seed(1);
    generate();
}

void RandomSeed::seed(u32 s) {
    // 0xB92C10
    state_[0] = s;
    index_ = 0;
    for (u32 i = 1; i < 624; i++) {
        const u32 p = state_[i - 1];
        state_[i] = (p >> 30 ^ p) * 0x6C078965u + i;
    }
}

void RandomSeed::generate() {
    // 0xB92A20
    for (u32 i = 0; i < 624; i++) {
        const u32 y = (state_[i] & 0x80000000u) + (state_[(i + 1) % 624] & 0x7FFFFFFFu);
        state_[i] = y >> 1 ^ state_[(i + 397) % 624];
        if (y % 2 == 1) state_[i] ^= 0x9908B0DFu;
    }
}

u32 RandomSeed::next() {
    // 0xB92990
    if (index_ == 0) generate();
    u32 y = state_[index_];
    y = u32(i32(y) >> 11) ^ y;
    y = (y << 7 & 0x9D2C5680u) ^ y;
    y = (y << 15 & 0xEFC60000u) ^ y;
    index_ = (index_ + 1) % 624;

    return u32(i32(y) >> 18) ^ y;
}

i32 RandomSeed::range(i32 min, i32 max) {
    // 0xB92B70
    const u32 v = next();
    return i32(v % u32(max - min) + u32(min));
}

f32 RandomSeed::floatRange(f32 min, f32 max) {
    // 0xB92940 converts the unsigned word through a double, rounds it to f32,
    // then multiplies by 2^-32 and 2. 0xB92B30 uses that result as its factor.
    f32 factor = f32(double(next()));
    factor *= 0x1p-32f;
    factor *= 2.0f;

    return factor * (max - min) + min;
}

RandomSeed& randomSeed() {
    static RandomSeed s;  // DAT_00D91EB8
    return s;
}

i64 MTH_IntRandSeed(i64 min, i64 max) { return randomSeed().range(i32(min), i32(max)); }

void MTH_RandSeedSet(i64 seed) { randomSeed().seed(u32(seed)); }

}  // namespace LyN::Math
