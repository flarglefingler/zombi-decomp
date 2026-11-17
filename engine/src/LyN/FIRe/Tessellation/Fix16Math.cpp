#include "FIRe/Tessellation/Fix16Math.h"

#include <cmath>

// The tessellator's 16.16 routines that are not small enough to live in the header (Fix16Math.h has
// the multiply, divide and interpolation): the integer square root, the scale of a shape's mesh and
// its cache exponent, and the stroker's trigonometry (sine, cosine, arctangent, hypotenuse, points on
// a circle, vector lengths). The exe builds its tables as constants; here the same tables are
// computed once, from the formulas their addresses document (0xD0AA48, 0xD098C0, 0xD07290).
// Was: fix16.cpp, scale.cpp, trig.cpp.
// Specified in docs/formats/fire.md 8.7.

namespace LyN::FIRe::Tessellation {

namespace {

// The angles' units: degrees as 16.16 (a quarter turn is 90 x 0x10000)
constexpr i32 kDegrees45 = 0x2D0000;
constexpr i32 kDegrees90 = 0x5A0000;
constexpr i32 kDegrees180 = 0xB40000;
constexpr i32 kDegrees270 = 0x10E0000;
constexpr i32 kDegrees360 = 0x1680000;

// The square root table (0xD0AA48): 256 entries of floor(16 sqrt i). isqrt looks a value up after
// shifting it right by an even number of bits until its index is under the table's size; the limits
// below are the values that need 2, 4, ... more bits shifted away (4^k times the table's size).
constexpr double kSqrtTableScale = 16.0;
constexpr u32 kBelow2Pow8 = 0x100;  // the table's size: a value below it is its own index
constexpr u32 kBelow2Pow10 = 0x400;
constexpr u32 kBelow2Pow12 = 0x1000;
constexpr u32 kBelow2Pow14 = 0x4000;
constexpr u32 kBelow2Pow16 = 0x10000;
constexpr u32 kBelow2Pow18 = 0x40000;
constexpr u32 kBelow2Pow20 = 0x100000;
constexpr u32 kBelow2Pow22 = 0x400000;
constexpr u32 kBelow2Pow24 = 0x1000000;
constexpr u32 kBelow2Pow26 = 0x4000000;
constexpr u32 kBelow2Pow28 = 0x10000000;
constexpr u32 kBelow2Pow30 = 0x40000000;

// matrixScale (0xB53950): the determinant's magnitude is square-rooted as it is while it fits 32
// bits, else cut 16 bits first (a square root of 2^16 times less is 2^8 times less)
constexpr u64 kDeterminantFitsLimit = 0xFFFFFFFFull;
constexpr int kDeterminantCutShift = 16;
constexpr int kDeterminantRootShift = 8;

// scaleExponent and scaleAtExponent (0xB539F0, 0xB539B0): the x86 shift count is taken modulo 32;
// the cached scale shifted stays within these limits
constexpr int kShiftCountMask = 31;
constexpr i32 kMinScale = 0x20;
constexpr i32 kMaxScale = 0x8000000;

// inverseScale (0xB3C8E0): the numerator, 2^32
constexpr i64 kInverseScaleNumerator = i64(1) << 32;

// The sine table (0xD098C0): 512 entries, one per quarter degree (a step of 2^14 in the angle), of
// 2^31 sin, floored; one more entry is kept so the interpolation can read past the last
constexpr int kSineTableEntries = 512;
constexpr double kQuarterDegreesInHalfTurn = 720.0;  // i quarter degrees are i x pi / 720 radians
constexpr double kSineTableScale = 2147483648.0;     // 2^31
constexpr u32 kSineIndexMask = 0x1FF;                // the table's size less one
constexpr int kSineIndexShift = 14;                  // a quarter degree is 1 << 14 in the angle
constexpr int kSineResultShift = 15;                 // 2^31 down to 2^16 (16.16)
constexpr u32 kSineRoundHalf = u32(1) << 14;         // half of the last place cut off

// The hypotenuse correction table (0xD07290): 65 entries of 2^20 sqrt(1 + (i / 64)^2) rounded, one
// per 1/64 of the ratio of the shorter side to the longer; one more entry is kept for the
// interpolation (0xB04130)
constexpr int kHypotTableEntries = 65;
constexpr double kHypotTableSteps = 64.0;
constexpr double kHypotTableScale = 1048576.0;  // 2^20
constexpr u32 kHypotIndexShift = 10;            // the ratio (16.16) in 64ths: its top 6 of 16 fraction bits
constexpr u32 kHypotFractionMask = 0x3FF;       // the 10 bits under them: the step between two entries
constexpr u32 kHypotFractionOne = 0x400;        // 1.0 of those 10 bits
constexpr u32 kHypotSumIntegerShift = 30;       // the interpolated table value is 2^30 x (the factor)
constexpr u32 kHypotSumFractionShift = 14;      // its 16 fraction bits start here

// atan16 (0xB44050): atan t = t (1 - t^2 / 3 + t^4 / 5 - t^6 / 7 + t^8 / 9), the coefficients in 16.16
// (1/9 .. 1/3, each cut, not rounded), and the radians-to-degrees factor 180 / pi (0x394BB8 / 65536)
// that the exe multiplies in three parts
constexpr i32 kAtanNinth = 0x1C71;
constexpr i32 kAtanSeventh = 0x2492;
constexpr i32 kAtanFifth = 0x3333;
constexpr i32 kAtanThird = 0x5555;
constexpr u32 kDegreesPerRadian = 0x394BB8;
constexpr u32 kDegreesPerRadianLow = kDegreesPerRadian & kFix16LowMask;  // 0x4BB8
constexpr u32 kDegreesPerRadianHigh = kDegreesPerRadian >> kFix16Shift;   // 0x39

// 0xD0AA48: floor(16 sqrt(i))
u32 table(u32 i) { return u32(std::floor(kSqrtTableScale * std::sqrt(f64(i)))); }

}  // namespace

// 0xB53A50
u32 isqrt(u32 v) {
    if (v < kBelow2Pow16) {
        if (v < kBelow2Pow8) return table(v) >> 4;

        u32 guess;
        if (v < kBelow2Pow12)
            guess = v < kBelow2Pow10 ? (table(v >> 2) >> 3) + 1 : (table(v >> 4) >> 2) + 1;
        else
            guess = v < kBelow2Pow14 ? (table(v >> 6) >> 1) + 1 : table(v >> 8) + 1;
        if (guess * guess > v) guess--;

        return guess;
    }

    u32 guess;
    bool twice = false;
    if (v < kBelow2Pow24) {
        if (v < kBelow2Pow20)
            guess = v < kBelow2Pow18 ? table(v >> 10) * 2 : table(v >> 12) << 2;
        else
            guess = v < kBelow2Pow22 ? table(v >> 14) << 3 : table(v >> 16) << 4;
    } else {
        twice = true;
        if (v < kBelow2Pow28)
            guess = v < kBelow2Pow26 ? table(v >> 18) << 5 : table(v >> 20) << 6;
        else
            guess = v < kBelow2Pow30 ? table(v >> 22) << 7 : table(v >> 24) << 8;
    }

    if (twice) guess = (guess + v / guess + 1) >> 1;
    guess = (guess + v / guess + 1) >> 1;
    if (guess * guess > v) guess--;
    return guess;
}

// 0xB53950
u32 matrixScale(const i32 matrix[4]) {
    // d a - c b as 64 bits (IMUL), negated if below 0
    i64 determinant = i64(matrix[3]) * i64(matrix[0]) - i64(matrix[2]) * i64(matrix[1]);
    u64 magnitude = determinant < 0 ? u64(0) - u64(determinant) : u64(determinant);
    if (magnitude < kDeterminantFitsLimit || (determinant < 0 && i64(magnitude) < 0)) return isqrt(u32(magnitude));

    return isqrt(u32(magnitude >> kDeterminantCutShift)) << kDeterminantRootShift;
}

// 0xB539F0
int scaleExponent(i32 request, i32 cached) {
    int exponent = 0;
    if (cached < request) {
        if (i32(u32(cached) * 2u) < request) {
            int step;
            do {
                exponent++;
                step = exponent + 1;
            } while (i32(u32(cached) << (step & kShiftCountMask)) < request);

            return exponent;
        }
    } else if (request < cached) {
        i32 half = cached >> 1;
        while (request < half) {
            half = cached >> ((exponent + 2) & kShiftCountMask);
            exponent++;
        }

        exponent = -exponent;
    }

    return exponent;
}

// 0xB539B0
i32 scaleAtExponent(i32 cached, int exponent) {
    if (exponent < 0) {
        i32 scale = cached >> ((-exponent) & kShiftCountMask);
        return scale < kMinScale ? kMinScale : scale;
    }

    i32 scale = i32(u32(cached) << (exponent & kShiftCountMask));
    return scale > kMaxScale ? kMaxScale : scale;
}

// 0xB3C8E0
u32 inverseScale(i32 scale) {
    if (scale == 0) return kFix16MaxValue;
    if (scale == kFix16MaxValue || scale == kFix16MinValue) return 0;
    return u32(kInverseScaleNumerator / i64(scale));
}

namespace {

constexpr double kPi = 3.14159265358979323846;

// 0xD098C0: 512 entries, 2^31 sin(i quarter degrees), floored
struct SineTable {
    u32 v[kSineTableEntries + 1];

    SineTable() {
        for (int i = 0; i < kSineTableEntries; i++)
            v[i] = u32(std::sin(i * kPi / kQuarterDegreesInHalfTurn) * kSineTableScale);

        // read only past 127.75 degrees, which the callers never reach
        v[kSineTableEntries] = v[kSineTableEntries - 1];
    }
};

// 0xD07290: 2^20 sqrt(1 + (i / 64)^2) rounded, 65 entries
struct HypotTable {
    u32 v[kHypotTableEntries + 1];

    HypotTable() {
        for (int i = 0; i < kHypotTableEntries; i++)
            v[i] = u32(std::sqrt(1.0 + (i / kHypotTableSteps) * (i / kHypotTableSteps)) * kHypotTableScale + 0.5);
        v[kHypotTableEntries] = v[kHypotTableEntries - 1];
    }
};

const SineTable& sines() {
    static const SineTable instance;
    return instance;
}

const HypotTable& hypots() {
    static const HypotTable instance;
    return instance;
}

i32 wrapMultiply(i32 a, i32 b) { return i32(u32(a) * u32(b)); }

// 0xB442E0 at the precisions 0x10, 0x10: sin of an angle within 0..127.75 degrees by the table and a
// linear step (0xB04B70)
i32 sineBy(u32 angle) {
    const u32 index = (angle >> kSineIndexShift) & kSineIndexMask;
    const u32 base = index << kSineIndexShift;
    const u32 low = sines().v[index];
    const u32 high = sines().v[index + 1];
    i32 step;

    if (high < low)
        step = -fixMul(low - high, angle - base);
    else
        step = fixMul(high - low, angle - base);

    return i32((kSineRoundHalf + low + u32(step)) >> kSineResultShift);
}

}  // namespace

// 0xB04130
i32 hypot16(i32 x, i32 y) {
    u32 absX = (u32(x) ^ u32(x >> 31)) - u32(x >> 31);
    u32 absY = (u32(y) ^ u32(y >> 31)) - u32(y >> 31);
    u32 shorter = absX;

    if (i32(absY) < i32(absX)) {
        shorter = absY;
        absY = absX;
    }

    // from here absY is the longer side
    if (absY == 0) return 0;

    u32 ratio;
    if (shorter == 0 || absY == u32(kFix16MaxValue) || absY == u32(kFix16MinValue))
        ratio = 0;
    else
        ratio = u32(i64(i32(shorter)) * kFix16One / i64(i32(absY)));

    // the table entry of the ratio and the next, mixed by the ratio's remaining bits
    const u32 index = u32(i32(ratio) >> kHypotIndexShift);
    const u32 fraction = ratio & kHypotFractionMask;
    const i32 sum = i32((kHypotFractionOne - fraction) * hypots().v[index] + hypots().v[index + 1] * fraction);
    const i32 factorHigh = i32(i16(u32(sum) >> kHypotSumIntegerShift));
    const u32 factorLow = (u32(sum) >> kHypotSumFractionShift) & kFix16LowMask;
    const i32 longerHigh = i32(i16(absY >> kFix16Shift));

    // the longer side times the factor (1.. 1.414, 16.16), in the multiply's four terms
    return i32((((absY & kFix16LowMask) * factorLow + kFix16RoundHalf) >> kFix16Shift) + factorLow * u32(longerHigh) +
               (absY & kFix16LowMask) * u32(factorHigh) + u32(longerHigh) * u32(factorHigh) * kFix16One);
}

// 0xB44050
i32 atan16(i32 y, i32 x) {
    const bool yNegative = y < 0;
    if (yNegative) y = -y;

    const bool xNegative = x < 0;
    if (xNegative) x = -x;

    i32 angle;
    if (x == y) {
        angle = kDegrees45;
    } else {
        i32 least = y;
        i32 most = x;
        if (x < y) {
            least = x;
            most = y;
        }

        if (least == 0) {
            angle = 0;
        } else {
            const u32 ratio = u32(fixDiv(least, most));
            const u32 ratioLow = ratio & kFix16LowMask;
            const i32 ratioHigh = hi16(ratio);

            // the ratio squared: the multiply's four terms (fixMul(ratio, ratio))
            const i32 ratioSquared =
                i32(((ratioLow * ratioLow + kFix16RoundHalf) >> kFix16Shift) + u32(ratioHigh + ratioHigh) * ratioLow +
                    u32(ratioHigh) * u32(ratioHigh) * kFix16One);

            // atan t = t (1 - t^2 / 3 + t^4 / 5 - t^6 / 7 + t^8 / 9), each step (x * t^2) >> 16
            i32 series = wrapMultiply(ratioSquared, kAtanNinth) >> kFix16Shift;
            series = wrapMultiply(series - kAtanSeventh, ratioSquared) >> kFix16Shift;
            series = wrapMultiply(series + kAtanFifth, ratioSquared) >> kFix16Shift;
            series = wrapMultiply(series - kAtanThird, ratioSquared) >> kFix16Shift;

            const u32 seriesFixed = u32(series + i32(kFix16One));
            const u32 seriesLow = seriesFixed & kFix16LowMask;
            const i32 seriesHigh = hi16(seriesFixed);
            const u32 radians = ((seriesLow * ratioLow + kFix16RoundHalf) >> kFix16Shift) + seriesLow * u32(ratioHigh) +
                                ratioLow * u32(seriesHigh) + u32(seriesHigh) * u32(ratioHigh) * kFix16One;
            const u32 radiansLow = radians & kFix16LowMask;

            // x 180 / pi (0x394BB8 / 65536)
            angle = i32(((radiansLow * kDegreesPerRadianLow + kFix16RoundHalf) >> kFix16Shift) +
                        u32(i32(i16(radians >> kFix16Shift))) * kDegreesPerRadian + radiansLow * kDegreesPerRadianHigh);
        }

        if (x < y) angle = kDegrees90 - angle;
    }

    if (xNegative) angle = kDegrees180 - angle;
    if (yNegative) angle = -angle;
    return angle;
}

namespace {

// the angle within one turn
i32 inTurn(i32 angle) {
    if (angle >= kDegrees360) angle = i32(u32(angle) - (u32(angle) / u32(kDegrees360)) * u32(kDegrees360));
    if (angle < 0) angle = i32(u32(angle) + (u32(-angle) / u32(kDegrees360) + 1) * u32(kDegrees360));
    return angle;
}

}  // namespace

// 0xB441C0
i32 cos16(i32 angle) {
    angle = inTurn(angle);
    bool negative = false;
    if (angle < kDegrees270) {
        if (angle < kDegrees90) {
            angle = kDegrees90 - angle;
        } else {
            angle -= kDegrees90;
            negative = true;
            if (kDegrees90 < angle) angle = kDegrees180 - angle;
        }
    } else {
        angle -= kDegrees270;
    }

    const i32 result = sineBy(u32(angle));
    return negative ? -result : result;
}

// 0xB44260
i32 sin16(i32 angle) {
    angle = inTurn(angle);
    const bool negative = angle >= kDegrees180;
    if (negative) angle -= kDegrees180;
    if (kDegrees90 < angle) angle = kDegrees180 - angle;
    const i32 result = sineBy(u32(angle));

    return negative ? -result : result;
}

// 0xB03FB0
i32 angleOf(const Point2& point, const Point2& centre) { return atan16(point.y - centre.y, point.x - centre.x); }

// 0xB04300
Point2 onCircle(i32 radius, i32 angle, const Point2& centre) {
    Point2 out;
    out.x = fixMul(u32(radius), u32(cos16(angle))) + centre.x;
    out.y = fixMul(u32(radius), u32(sin16(angle))) + centre.y;
    return out;
}

// 0xB04100
i32 octagonLength(i32 x, i32 y) {
    if (x < 0) x = -x;
    if (y < 0) y = -y;
    const i32 least = y <= x ? y : x;
    return (y - (least >> 1)) + x;
}

// 0xB040D0
i32 octagonDistance(const Point2& a, const Point2& b) { return octagonLength(a.x - b.x, a.y - b.y); }

// 0xB04200
void scaleToLength(Point2& vector, i32 length) {
    const i32 hypotenuse = hypot16(vector.x, vector.y);
    if (hypotenuse <= 0) return;

    u32 ratio;
    if (length == 0 || hypotenuse == kFix16MaxValue || hypotenuse == kFix16MinValue)
        ratio = 0;
    else
        ratio = u32(fixDiv(length, hypotenuse));
    vector.x = fixMul(u32(vector.x), ratio);
    vector.y = fixMul(u32(vector.y), ratio);
}

// 0xB043C0
Point2 scaleBy(const Point2& vector, i32 factor) {
    return {fixMul(u32(vector.x), u32(factor)), fixMul(u32(vector.y), u32(factor))};
}

}  // namespace LyN::FIRe::Tessellation
