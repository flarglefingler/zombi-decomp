#include "CRuntime/Msvcr110.h"

#include <cmath>
#include <limits>

// The C runtime's maths and quicksort, as our own code (see Msvcr110.h for what each routine stands in for):
//   the kernels   log, exp, the sine and cosine series, the argument reduction and the arctangent series, all
//                 in double precision from IEEE operations only (no system libm call)
//   libm_sse2_*   the CRT's exports built on them: powf, sinf, cosf, atan2, asinf, acosf
//   ftol2         the float-to-integer conversion (0xAA23D6)
//   qsort         the CRT's quicksort: a median-of-three partition with an explicit stack and a selection
//                 sort for the partitions of at most 8 elements
// Was: Libm.cpp (the maths and ftol2), Qsort.cpp (qsort).
// Built with -ffp-contract=off: every expression keeps its shape, nothing is fused or reassociated.
// Specified in docs/deviations.md #9 and docs/formats/motion_library.md 7.

namespace LyN::CRuntime {
namespace {

// Double-precision kernels from IEEE operations only (+, −, ×, ÷ and the exact frexp, ldexp,
// nearbyint, fmod): no system libm call, so the results don't depend on the platform's.

constexpr f64 kLn2Hi = 6.93147180369123816490e-01;  // the high bits of ln 2 (a multiple of it by an
constexpr f64 kLn2Lo = 1.90821492927058770002e-10;  // integer under 2^11 is exact), and the rest
constexpr f64 kInvLn2 = 1.44269504088896338700e+00;
constexpr f64 kPio2Hi = 1.57079632673412561417e+00;  // π/2's first 33 bits, and the rest
constexpr f64 kPio2Lo = 6.07710050650619224932e-11;
constexpr f64 kTwoOverPi = 6.36619772367581382433e-01;
constexpr f64 kSqrtHalf = 7.07106781186547524401e-01;

// 2^63 as a float: the first magnitude _ftol2 cannot convert (0xAA23D6)
constexpr f32 kTwoPow63 = 9.2233720368547758e18f;

// The last odd denominator of ln m's atanh series (s^23); the loop below adds the terms down from 21
constexpr int kLogSeriesLastDenominator = 23;

// exp's range: above kExpOverflowLimit the double result is infinity, below kExpUnderflowLimit it is 0
constexpr f64 kExpOverflowLimit = 709.8;
constexpr f64 kExpUnderflowLimit = -745.2;

// The Taylor series' orders: e^r to r^16, sin to r^21, cos to r^22
constexpr int kExpTaylorOrder = 16;
constexpr int kSinTaylorOrder = 21;
constexpr int kCosTaylorOrder = 22;

// The reduction by quadrants: beyond kFarArgument the angle is first taken modulo one turn (4 quadrants,
// kQuadrantsPerTurn · π/2); the quadrant index is k mod 4
constexpr f64 kFarArgument = 1.0e6;
constexpr f64 kQuadrantsPerTurn = 4.0;
constexpr i64 kQuadrantMask = 3;

// 2^24: from here on every float is an even integer, so a power with such an exponent is never odd
constexpr f32 kFloatIntegerLimit = 16777216.0f;

// atan z's series: the argument is halved kAtanHalvings times, then the series runs over the odd
// denominators from kAtanSeriesLastDenominator down to 1; the result is multiplied by
// 2^kAtanHalvings = kAtanUndoHalvings
constexpr int kAtanHalvings = 2;
constexpr int kAtanSeriesLastDenominator = 31;
constexpr f64 kAtanUndoHalvings = 4.0;

// ln x for a finite x > 0: x = m·2^e with m in [√½, √2), ln m = 2·atanh((m − 1)/(m + 1)) by its
// series to s^23 (|s| ≤ 0.1716: the next term is below 1e−17)
f64 log(f64 x) {
    int exponent = 0;
    f64 mantissa = std::frexp(x, &exponent);

    if (mantissa < kSqrtHalf) {
        mantissa = mantissa * 2.0;
        exponent = exponent - 1;
    }

    const f64 ratio = (mantissa - 1.0) / (mantissa + 1.0);
    const f64 ratioSquared = ratio * ratio;
    f64 series = 1.0 / f64(kLogSeriesLastDenominator);

    for (int denominator = kLogSeriesLastDenominator - 2; denominator >= 1; denominator -= 2) {
        series = series * ratioSquared + 1.0 / f64(denominator);
    }

    const f64 lnMantissa = 2.0 * ratio * series;
    return f64(exponent) * kLn2Hi + (f64(exponent) * kLn2Lo + lnMantissa);
}

// e^t: t = k·ln 2 + r with |r| ≤ ln 2 / 2, e^r by its Taylor series to r^16
f64 exp(f64 power) {
    if (power > kExpOverflowLimit) return std::numeric_limits<f64>::infinity();
    if (power < kExpUnderflowLimit) return 0.0;

    const f64 ln2Multiple = std::nearbyint(power * kInvLn2);
    const f64 remainder = (power - ln2Multiple * kLn2Hi) - ln2Multiple * kLn2Lo;
    f64 taylor = 1.0;

    for (int order = kExpTaylorOrder; order >= 1; order--) {
        taylor = 1.0 + taylor * remainder / f64(order);
    }

    return std::ldexp(taylor, int(ln2Multiple));
}

// sin and cos of |r| ≤ π/4 by their Taylor series (to r^21 and r^22)
f64 sinKernel(f64 angle) {
    const f64 angleSquared = angle * angle;
    f64 taylor = 1.0;

    for (int order = kSinTaylorOrder; order >= 3; order -= 2) {
        taylor = 1.0 - taylor * angleSquared / (f64(order) * f64(order - 1));
    }

    return angle * taylor;
}

f64 cosKernel(f64 angle) {
    const f64 angleSquared = angle * angle;
    f64 taylor = 1.0;

    for (int order = kCosTaylorOrder; order >= 2; order -= 2) {
        taylor = 1.0 - taylor * angleSquared / (f64(order) * f64(order - 1));
    }

    return taylor;
}

// x = k·π/2 + r, |r| ≤ π/4 (the quadrant k mod 4)
f64 reduce(f64 x, int& quadrant) {
    if (std::fabs(x) > kFarArgument) {
        x = std::fmod(x, kQuadrantsPerTurn * (kPio2Hi + kPio2Lo));  // [I] far out: rough
    }

    const f64 quarterTurns = std::nearbyint(x * kTwoOverPi);
    quadrant = int(i64(quarterTurns) & kQuadrantMask);
    return (x - quarterTurns * kPio2Hi) - quarterTurns * kPio2Lo;
}

bool isOddInteger(f32 value) {
    if (std::nearbyint(value) != value) return false;
    if (std::fabs(value) >= kFloatIntegerLimit) return false;
    return (i64(value) & 1) != 0;
}

// atan z for |z| ≤ 1: halved twice by atan z = 2·atan(z / (1 + √(1 + z²))) (|t| ≤ tan π/16 then),
// then its series to t^31 (the next term is below 1e−23)
f64 atanUnit(f64 z) {
    f64 halved = z;

    for (int halving = 0; halving < kAtanHalvings; halving++) {
        halved = halved / (1.0 + std::sqrt(1.0 + halved * halved));
    }

    const f64 halvedSquared = halved * halved;
    f64 series = 1.0 / f64(kAtanSeriesLastDenominator);

    for (int denominator = kAtanSeriesLastDenominator - 2; denominator >= 1; denominator -= 2) {
        series = series * -halvedSquared + 1.0 / f64(denominator);
    }

    return kAtanUndoHalvings * (halved * series);
}

}  // namespace

f32 libm_sse2_powf(f32 base, f32 exponent) {
    if (exponent == 0.0f) return 1.0f;
    if (base == 1.0f) return 1.0f;
    if (std::isnan(base) || std::isnan(exponent)) return std::numeric_limits<f32>::quiet_NaN();

    const bool exponentIsInteger = std::nearbyint(exponent) == exponent;
    const bool exponentIsOdd = isOddInteger(exponent);

    if (base == 0.0f) {
        const f32 zeroResult = exponent > 0.0f ? 0.0f : std::numeric_limits<f32>::infinity();
        return exponentIsOdd && std::signbit(base) ? -zeroResult : zeroResult;
    }

    if (std::isinf(exponent)) {
        const f32 absBase = std::fabs(base);
        if (absBase == 1.0f) return 1.0f;
        return (absBase > 1.0f) == (exponent > 0.0f) ? std::numeric_limits<f32>::infinity() : 0.0f;
    }

    if (std::isinf(base)) {
        const f32 infiniteResult = exponent > 0.0f ? std::numeric_limits<f32>::infinity() : 0.0f;
        return base < 0.0f && exponentIsOdd ? -infiniteResult : infiniteResult;
    }

    if (base < 0.0f && !exponentIsInteger) return std::numeric_limits<f32>::quiet_NaN();

    const f64 magnitude = exp(f64(exponent) * log(std::fabs(f64(base))));
    return f32(base < 0.0f && exponentIsOdd ? -magnitude : magnitude);
}

f32 libm_sse2_sinf(f32 angle) {
    if (std::isnan(angle) || std::isinf(angle)) return std::numeric_limits<f32>::quiet_NaN();
    if (angle == 0.0f) return angle;

    int quadrant = 0;
    const f64 remainder = reduce(f64(angle), quadrant);

    switch (quadrant) {
        case 0:
            return f32(sinKernel(remainder));
        case 1:
            return f32(cosKernel(remainder));
        case 2:
            return f32(-sinKernel(remainder));
        default:
            return f32(-cosKernel(remainder));
    }
}

f32 libm_sse2_cosf(f32 angle) {
    if (std::isnan(angle) || std::isinf(angle)) return std::numeric_limits<f32>::quiet_NaN();

    int quadrant = 0;
    const f64 remainder = reduce(f64(angle), quadrant);

    switch (quadrant) {
        case 0:
            return f32(cosKernel(remainder));
        case 1:
            return f32(-sinKernel(remainder));
        case 2:
            return f32(-cosKernel(remainder));
        default:
            return f32(sinKernel(remainder));
    }
}

f32 libm_sse2_tanf(f32 angle) {
    if (std::isnan(angle) || std::isinf(angle)) return std::numeric_limits<f32>::quiet_NaN();
    if (angle == 0.0f) return angle;

    int quadrant = 0;
    const f64 remainder = reduce(f64(angle), quadrant);
    const f64 sine = sinKernel(remainder);
    const f64 cosine = cosKernel(remainder);

    // The odd quadrants swap the two (tan(x + π/2) = -cos x / sin x)
    return f32((quadrant & 1) == 0 ? sine / cosine : -cosine / sine);
}

f64 libm_sse2_atan2(f64 y, f64 x) {
    if (std::isnan(x) || std::isnan(y)) return std::numeric_limits<f64>::quiet_NaN();

    const f64 pi = 2.0 * kPio2Hi + 2.0 * kPio2Lo;

    if (y == 0.0) return (x > 0.0 || (x == 0.0 && !std::signbit(x))) ? y : std::copysign(pi, y);
    if (x == 0.0) return std::copysign(kPio2Hi + kPio2Lo, y);

    if (std::isinf(x)) {
        // 0.5 · (π/2) is π/4 and 1.5 · (π/2) is 3π/4: the angles of two infinities
        if (std::isinf(y)) return std::copysign(x > 0.0 ? 0.5 * (kPio2Hi + kPio2Lo) : 1.5 * (kPio2Hi + kPio2Lo), y);
        return x > 0.0 ? std::copysign(0.0, y) : std::copysign(pi, y);
    }

    if (std::isinf(y)) return std::copysign(kPio2Hi + kPio2Lo, y);

    const f64 absX = std::fabs(x);
    const f64 absY = std::fabs(y);
    f64 angle = absY <= absX ? atanUnit(absY / absX) : (kPio2Hi - atanUnit(absX / absY)) + kPio2Lo;

    if (x < 0.0) angle = (2.0 * kPio2Hi - angle) + 2.0 * kPio2Lo;

    return std::copysign(angle, y);
}

f32 libm_sse2_asinf(f32 value) {
    if (std::isnan(value) || std::fabs(value) > 1.0f) return std::numeric_limits<f32>::quiet_NaN();
    if (value == 0.0f) return value;

    const f64 wide = f64(value);
    return f32(libm_sse2_atan2(wide, std::sqrt((1.0 - wide) * (1.0 + wide))));
}

f32 libm_sse2_acosf(f32 value) {
    if (std::isnan(value) || std::fabs(value) > 1.0f) return std::numeric_limits<f32>::quiet_NaN();

    const f64 wide = f64(value);
    return f32(libm_sse2_atan2(std::sqrt((1.0 - wide) * (1.0 + wide)), wide));
}

i64 ftol2(f32 value) {
    // 0xAA23D6
    if (!(std::fabs(value) < kTwoPow63)) return std::numeric_limits<i64>::min();
    return i64(std::trunc(f64(value)));
}

namespace {

constexpr size_t kCutoff = 8;  // partitions of up to this many elements use the selection sort

// The depth of the pending-partition stacks (8 * sizeof(void*) - 2 in the CRT; a 32-bit size never needs more)
constexpr int kPendingStackDepth = 62;

void swapBytes(char* first, char* second, size_t width) {
    if (first == second) return;

    while (width--) {
        const char saved = *first;
        *first++ = *second;
        *second++ = saved;
    }
}

// The short sort: the largest element of [lo, hi] moved to hi, hi stepped down; ties keep the first
// largest (an element replaces the running maximum only when it compares greater)
void shortSort(char* lo, char* hi, size_t width, int (*compare)(const void*, const void*)) {
    while (hi > lo) {
        char* largest = lo;

        for (char* candidate = lo + width; candidate <= hi; candidate += width) {
            if (compare(candidate, largest) > 0) largest = candidate;
        }

        swapBytes(largest, hi, width);
        hi -= width;
    }
}

}  // namespace

void qsort(void* base, size_t count, size_t width, int (*compare)(const void*, const void*)) {
    if (count < 2) return;

    // The pending partitions (8 * sizeof(void*) - 2 deep in the CRT; a 32-bit size never needs more)
    char* loStack[kPendingStackDepth];
    char* hiStack[kPendingStackDepth];
    int depth = 0;
    char* lo = static_cast<char*>(base);
    char* hi = lo + width * (count - 1);

    for (;;) {
        const size_t size = size_t(hi - lo) / width + 1;

        if (size <= kCutoff) {
            shortSort(lo, hi, width, compare);
        } else {
            // The median of the first, middle and last elements, left at the middle
            char* mid = lo + (size / 2) * width;
            if (compare(lo, mid) > 0) swapBytes(lo, mid, width);
            if (compare(lo, hi) > 0) swapBytes(lo, hi, width);
            if (compare(mid, hi) > 0) swapBytes(mid, hi, width);

            char* loGuy = lo;
            char* hiGuy = hi;

            // Partition round the element at mid (which moves when it's swapped)
            for (;;) {
                if (mid > loGuy) {
                    do {
                        loGuy += width;
                    } while (loGuy < mid && compare(loGuy, mid) <= 0);
                }

                if (mid <= loGuy) {
                    do {
                        loGuy += width;
                    } while (loGuy <= hi && compare(loGuy, mid) <= 0);
                }

                do {
                    hiGuy -= width;
                } while (hiGuy > mid && compare(hiGuy, mid) > 0);

                if (hiGuy < loGuy) break;

                swapBytes(loGuy, hiGuy, width);
                if (mid == hiGuy) mid = loGuy;
            }

            // The elements equal to the pivot next to it are left out of both halves
            hiGuy += width;

            if (mid < hiGuy) {
                do {
                    hiGuy -= width;
                } while (hiGuy > mid && compare(hiGuy, mid) == 0);
            }

            if (mid >= hiGuy) {
                do {
                    hiGuy -= width;
                } while (hiGuy > lo && compare(hiGuy, mid) == 0);
            }

            // The smaller half next, the larger one pushed
            if (hiGuy - lo >= hi - loGuy) {
                if (lo < hiGuy) {
                    loStack[depth] = lo;
                    hiStack[depth] = hiGuy;
                    ++depth;
                }

                if (loGuy < hi) {
                    lo = loGuy;
                    continue;
                }
            } else {
                if (loGuy < hi) {
                    loStack[depth] = loGuy;
                    hiStack[depth] = hi;
                    ++depth;
                }

                if (lo < hiGuy) {
                    hi = hiGuy;
                    continue;
                }
            }
        }

        if (--depth < 0) return;

        lo = loStack[depth];
        hi = hiStack[depth];
    }
}

}  // namespace LyN::CRuntime
