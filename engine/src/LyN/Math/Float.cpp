#include "Math/Float.h"

#include <cmath>

#include "Gear/Math/Random.h"
#include "K3D/Curve.h"

// Float: the scalar maths natives, in four parts, in this order.
//  - The MTH_Float*/MTH_Int* natives: the null test, blend, max, min, abs and the engine-generator random draw.
//  - The MTH_FloatCurve* natives, which read a k3d::Curve through the AI's curve handle (null gives 0).
//  - MTH_FloatCos and MTH_FloatRand (the engine's random table).
//  - RandomSeed (mth::RandomSeedInterface, 0xB928A0): the seeded Mersenne Twister, and its three AI natives.
// Was: float.cpp, float_curve.cpp, float_math.cpp, RandomSeed.cpp (the headers float.h, float_curve.h, float_math.h,
// Sse.h, RandomSeed.h). The addresses are at each function; docs/formats/motion_library.md 7 for the SSE parts.

namespace LyN::Math {
namespace {

// The "is null" tolerance of MTH_FloatNullEpsilon: 0.0001 (0xC94B14)
constexpr f32 kFloatNullEpsilon = 0.0001f;

// The Mersenne Twister of RandomSeed (0xB92C10 seeds it, 0xB92A20 generates, 0xB92990 tempers)
constexpr u32 kSeedMultiplier = 0x6C078965u;  // the seeding recurrence's multiplier (0xB92C10)
constexpr int kSeedShift = 30;                // (previous >> 30 ^ previous) in that recurrence
constexpr u32 kUpperBitMask = 0x80000000u;    // the word's top bit (0xB92A20)
constexpr u32 kLowerBitsMask = 0x7FFFFFFFu;   // the successor word's low 31 bits (0xB92A20)
constexpr u32 kMiddleWordOffset = 397;        // the word 397 on, which each new word is XORed with (0xB92A20)
constexpr u32 kOddMatrix = 0x9908B0DFu;       // XORed in when the sum is odd (0xB92A20)
constexpr int kTemperShiftA = 11;             // y ^= y >> 11 (arithmetic, 0xB92990)
constexpr int kTemperShiftB = 7;              // y ^= (y << 7) & kTemperMaskB
constexpr u32 kTemperMaskB = 0x9D2C5680u;     // the mask of the 7-bit step
constexpr int kTemperShiftC = 15;             // y ^= (y << 15) & kTemperMaskC
constexpr u32 kTemperMaskC = 0xEFC60000u;     // the mask of the 15-bit step
constexpr int kTemperShiftD = 18;             // y ^= y >> 18 (arithmetic)
constexpr f32 kWordToUnitScale = 0x1p-32f;    // 2^-32, the first scaling of the float draw (0xB92B30)

const LyN::K3D::Curve* asCurve(MathCurve* curveHandle) { return reinterpret_cast<const LyN::K3D::Curve*>(curveHandle); }

}  // namespace

i64 MTH_FloatNullEpsilon(f32 value) { return kFloatNullEpsilon >= std::fabs(value) ? 1 : 0; }

f32 MTH_FloatBlend(f32 a, f32 b, f32 t) {
    // 0x64F540
    const f32 lowClamped = t - 0.0f < 0.0f ? 0.0f : t;
    const f32 clampedT = 1.0f - t < 0.0f ? 1.0f : lowClamped;

    return (b - a) * clampedT + a;
}

f32 MTH_FloatMax(f32 a, f32 b) { return a - b < 0.0f ? b : a; }

f32 MTH_FloatMin(f32 a, f32 b) { return b - a < 0.0f ? b : a; }

i64 MTH_IntAbs(i64 value) {
    const u32 low = u32(value);
    const u32 sign = u32(i32(low) >> 31);

    return i64(i32((low ^ sign) - sign));
}

i64 MTH_IntRand(i64 min, i64 max) {
    const i32 random = i32(Gear::rand17().step());
    const i32 low = i32(min);
    const i32 span = i32(max) - low;
    const i32 magnitude = span < 0 ? -span : span;

    return i64(magnitude == 0 ? low : random % magnitude + low);
}

f32 MTH_FloatCurve(MathCurve* curve, f32 x) { return curve ? asCurve(curve)->evaluate(x) : 0.0f; }

f32 MTH_FloatCurveMaxXGet(MathCurve* curve) { return curve ? asCurve(curve)->maxX : 0.0f; }

f32 MTH_FloatCurveMaxYGet(MathCurve* curve) { return curve ? asCurve(curve)->maxY : 0.0f; }

f32 MTH_FloatCurveMinXGet(MathCurve* curve) { return curve ? asCurve(curve)->minX : 0.0f; }

f32 MTH_FloatCos(f32 x) { return std::cos(x); }

f32 MTH_FloatRand(f32 min, f32 max) { return (max - min) * Gear::randomTable().next() + min; }

RandomSeed::RandomSeed() {
    // 0xB928A0
    seed(1);
    generate();
}

void RandomSeed::seed(u32 seedValue) {
    // 0xB92C10
    state_[0] = seedValue;
    index_ = 0;

    for (u32 i = 1; i < kStateSize; i++) {
        const u32 previous = state_[i - 1];
        state_[i] = (previous >> kSeedShift ^ previous) * kSeedMultiplier + i;
    }
}

void RandomSeed::generate() {
    // 0xB92A20
    for (u32 i = 0; i < kStateSize; i++) {
        const u32 mixed = (state_[i] & kUpperBitMask) + (state_[(i + 1) % kStateSize] & kLowerBitsMask);
        state_[i] = mixed >> 1 ^ state_[(i + kMiddleWordOffset) % kStateSize];
        if (mixed % 2 == 1) state_[i] ^= kOddMatrix;
    }
}

u32 RandomSeed::next() {
    // 0xB92990
    if (index_ == 0) generate();

    u32 word = state_[index_];
    word = u32(i32(word) >> kTemperShiftA) ^ word;
    word = (word << kTemperShiftB & kTemperMaskB) ^ word;
    word = (word << kTemperShiftC & kTemperMaskC) ^ word;
    index_ = (index_ + 1) % kStateSize;

    return u32(i32(word) >> kTemperShiftD) ^ word;
}

i32 RandomSeed::range(i32 min, i32 max) {
    // 0xB92B70
    const u32 word = next();

    return i32(word % u32(max - min) + u32(min));
}

f32 RandomSeed::floatRange(f32 min, f32 max) {
    // 0xB92940 converts the unsigned word through a double, rounds it to f32,
    // then multiplies by 2^-32 and 2. 0xB92B30 uses that result as its factor.
    f32 factor = f32(double(next()));
    factor *= kWordToUnitScale;
    factor *= 2.0f;

    return factor * (max - min) + min;
}

RandomSeed& randomSeed() {
    static RandomSeed instance;  // DAT_00D91EB8

    return instance;
}

i64 MTH_IntRandSeed(i64 min, i64 max) { return randomSeed().range(i32(min), i32(max)); }

void MTH_RandSeedSet(i64 seed) { randomSeed().seed(u32(seed)); }

}  // namespace LyN::Math
