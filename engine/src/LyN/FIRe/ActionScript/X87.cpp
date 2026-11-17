// The software x87 (X87.h): the FPU's 80-bit register value `Extended` (sign, 64-bit mantissa with
// its integer bit set, binary exponent; or zero, infinity, NaN) and its arithmetic, rounded to
// the mantissa width of the precision in force (24, 53 or 64 bits). Everything is integer code
// (a 128-bit intermediate for the exact sum, product and quotient, then one rounding to nearest
// even), so the results are bit for bit the FPU's on any host. Two-way conversions with a double
// (FLD / FSTP m64fp) and the ten bytes of the m80fp format, and `ftol` (__ftol2_sse, 0xAA23A0).
// Specified in docs/formats/fire.md 8.11; NumberString.cpp and Value.cpp are the callers, checked
// against the exe by `zd_fire --number-check`.
#include "FIRe/ActionScript/X87.h"

#include <cmath>
#include <cstring>

namespace LyN::FIRe::ActionScript::x87 {

namespace {

using u128 = unsigned __int128;

thread_local Precision gPrecision = kAmbientPrecision;

// The mantissa widths of the three precisions (the PC field, see Precision in X87.h).
constexpr int kSingleMantissaBits = 24;
constexpr int kDoubleMantissaBits = 53;
constexpr int kExtendedMantissaBits = 64;

// The 80-bit extended format (IEEE-754 x87 double extended): bit 63 of the mantissa is the explicit
// integer bit, value = mantissa x 2^(exponent - 63).
constexpr int kExtendedTopBit = 63;
constexpr int kExtendedExponentBias = 0x3FFF;  // 16383: the biased exponent field minus this is the exponent
constexpr int kExtendedMaxExponent = 0x3FFF;   // above this the result overflows to infinity (field 0x7FFE)
constexpr int kExtendedSignShift = 15;         // the sign is bit 15 of the 16-bit sign-and-exponent word
constexpr u16 kExtendedSignBit = 0x8000;       // the sign bit of that word
constexpr int kExtendedExponentMask = 0x7FFF;  // the 15 exponent bits; all set is infinity or NaN

// The mantissa of an infinity (the integer bit only) and of a quiet NaN (the integer bit and the quiet bit).
constexpr u64 kExtendedInfinityMantissa = 0x8000000000000000ull;
constexpr u64 kExtendedNaNMantissa = 0xC000000000000000ull;

// The 64-bit double (IEEE-754 binary64): 1 sign bit, 11 exponent bits, 52 fraction bits.
constexpr int kDoubleFractionBits = 52;  // also the position of the exponent field
constexpr int kDoubleSignShift = 63;
constexpr int kDoubleExponentMask = 0x7FF;  // the 11 exponent bits; all set is infinity or NaN
constexpr int kDoubleExponentBias = 1023;
constexpr int kDoubleMaxExponent = 1023;        // above this a double overflows to infinity
constexpr int kDoubleDenormalExponent = -1074;  // the unit of the last place of a denormal: 2^-1074

constexpr u64 kDoubleSignBit = 1ull << kDoubleSignShift;
constexpr u64 kDoubleFractionMask = 0xFFFFFFFFFFFFFull;  // the 52 fraction bits
// The integer bit a normal double leaves out.
constexpr u64 kDoubleImplicitBit = 1ull << kDoubleFractionBits;
// 2^53: a 53-bit significand that rounded up past its width.
constexpr u64 kDoubleSignificandOverflow = 1ull << kDoubleMantissaBits;
// The exponent field all set with a zero fraction: infinity.
constexpr u64 kDoubleInfinityBits = 0x7FF0000000000000ull;
// The "real indefinite": the negative quiet NaN.
constexpr u64 kDoubleNaNBits = 0xFFF8000000000000ull;

// A double's 53-bit significand placed under the extended mantissa's top bit (a shift of 11).
constexpr int kDoubleToExtendedShift = kExtendedTopBit - kDoubleFractionBits;

// The range of an int32 (the integer indefinite, 0x80000000, is the answer outside it).
constexpr f64 kBelowInt32Min = -2147483649.0;  // -2^31 - 1
constexpr f64 kAboveInt32Max = 2147483648.0;   // 2^31

// The 128-bit working registers of the arithmetic.
constexpr int kHighHalfShift = 64;  // the high 64 bits of a 128-bit value
constexpr int kLeadingBitOfHighHalf = 127;
constexpr int kLeadingBitOfLowHalf = 63;

// FADD: the smaller operand is shifted right to line up, kept in a 128-bit value with the larger
// one's mantissa put 63 bits up (room for the carry and for guard bits).
constexpr int kAddAlignShift = kExtendedTopBit;
constexpr int kAddExponentOffset = 2 * kExtendedTopBit;  // 126: both mantissas' binary points (63 + 63)
constexpr i32 kAddSticksAtGap = 127;                     // a gap this big leaves only the sticky bit

// FMUL: the product of two mantissas has its binary point 2 x 63 bits down.
constexpr int kMultiplyExponentOffset = 2 * kExtendedTopBit;

// FDIV: 96 quotient bits by two steps of long division (a 64-bit and a 32-bit one).
constexpr int kDivideFirstShift = 64;
constexpr int kDivideSecondShift = 32;
constexpr int kDivideQuotientBits = kDivideFirstShift + kDivideSecondShift;

int mantissaBits(Precision roundTo) {
    switch (roundTo) {
        case Precision::Single:
            return kSingleMantissaBits;
        case Precision::Double:
            return kDoubleMantissaBits;
        case Precision::Extended:
            return kExtendedMantissaBits;
    }

    return kExtendedMantissaBits;
}

// The index of the highest set bit of a non-zero 128-bit value.
int leadingBit(u128 value) {
    const u64 high = u64(value >> kHighHalfShift);
    if (high) return kLeadingBitOfHighHalf - __builtin_clzll(high);
    return kLeadingBitOfLowHalf - __builtin_clzll(u64(value));
}

}  // namespace

Precision precision() { return gPrecision; }

void setPrecision(Precision newPrecision) { gPrecision = newPrecision; }

Extended Extended::zero(bool negative) {
    Extended result;
    result.kind_ = Kind::Zero;
    result.neg_ = negative;
    return result;
}

Extended Extended::infinity(bool negative) {
    Extended result;
    result.kind_ = Kind::Infinity;
    result.neg_ = negative;
    return result;
}

// The "real indefinite" the FPU makes of an invalid operation: a quiet NaN with the sign set
Extended Extended::nan() {
    Extended result;
    result.kind_ = Kind::NaN;
    result.neg_ = true;
    return result;
}

Extended Extended::fromDouble(f64 value) {
    u64 bits;
    std::memcpy(&bits, &value, sizeof(bits));
    const bool negative = bits >> kDoubleSignShift;
    const i32 biasedExponent = i32((bits >> kDoubleFractionBits) & kDoubleExponentMask);
    const u64 fraction = bits & kDoubleFractionMask;

    if (biasedExponent == kDoubleExponentMask) return fraction ? nan() : infinity(negative);
    if (biasedExponent == 0 && fraction == 0) return zero(negative);

    Extended result;
    result.kind_ = Kind::Finite;
    result.neg_ = negative;

    if (biasedExponent == 0) {  // denormal
        const int leadingBitIndex = kLeadingBitOfLowHalf - __builtin_clzll(fraction);
        result.mant_ = fraction << (kExtendedTopBit - leadingBitIndex);
        result.exp_ = leadingBitIndex + kDoubleDenormalExponent;
    } else {
        result.mant_ = (fraction | kDoubleImplicitBit) << kDoubleToExtendedShift;
        result.exp_ = biasedExponent - kDoubleExponentBias;
    }

    return result;
}

Extended Extended::fromInt(i64 value) {
    if (value == 0) return zero(false);

    const bool negative = value < 0;
    const u64 magnitude = negative ? 0 - u64(value) : u64(value);
    const int leadingBitIndex = kLeadingBitOfLowHalf - __builtin_clzll(magnitude);
    Extended result;

    result.kind_ = Kind::Finite;
    result.neg_ = negative;
    result.mant_ = magnitude << (kExtendedTopBit - leadingBitIndex);
    result.exp_ = leadingBitIndex;

    return result;
}

f64 Extended::toDouble() const {
    u64 bits = 0;
    const u64 sign = neg_ ? kDoubleSignBit : 0;

    switch (kind_) {
        case Kind::Zero:
            bits = sign;
            break;
        case Kind::Infinity:
            bits = sign | kDoubleInfinityBits;
            break;
        case Kind::NaN:
            bits = kDoubleNaNBits;
            break;
        case Kind::Finite: {
            if (exp_ > kDoubleMaxExponent) {
                bits = sign | kDoubleInfinityBits;
                break;
            }

            // the unit of the last place: 2^(exp - 52), or the denormals' 2^-1074
            // (the expression stays whole: a named intermediate for exp - 52 compiles to other instructions)
            i32 lastPlaceExponent = exp_ - kDoubleFractionBits < kDoubleDenormalExponent ? kDoubleDenormalExponent
                                                                                         : exp_ - kDoubleFractionBits;
            const int dropBits = lastPlaceExponent - exp_ + kExtendedTopBit;
            u64 kept = 0;

            if (dropBits <= kExtendedMantissaBits) {
                const u128 mantissa128 = mant_;
                kept = u64(mantissa128 >> dropBits);

                const u128 remainder = mantissa128 & ((u128(1) << dropBits) - 1);
                const u128 half = u128(1) << (dropBits - 1);
                if (remainder > half || (remainder == half && (kept & 1))) kept++;
            }

            if (kept == kDoubleSignificandOverflow) {  // rounded up into the next binade
                kept >>= 1;
                lastPlaceExponent++;
            }

            if (kept == 0) {
                bits = sign;
            } else if (lastPlaceExponent + kDoubleFractionBits > kDoubleMaxExponent) {
                bits = sign | kDoubleInfinityBits;
            } else if (kept >= kDoubleImplicitBit) {
                bits = sign |
                       (u64(lastPlaceExponent + kDoubleFractionBits + kDoubleExponentBias) << kDoubleFractionBits) |
                       (kept - kDoubleImplicitBit);
            } else {
                bits = sign | kept;  // denormal
            }

            break;
        }
    }

    f64 value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// FSTP m80fp: the mantissa's 8 bytes, then the 16-bit word of the sign and the biased exponent
void Extended::toBytes(u8 out[kExtendedByteCount]) const {
    u64 mantissa = 0;
    u16 signAndExponent = neg_ ? kExtendedSignBit : 0;

    switch (kind_) {
        case Kind::Zero:
            break;
        case Kind::Infinity:
            mantissa = kExtendedInfinityMantissa;
            signAndExponent |= kExtendedExponentMask;
            break;
        case Kind::NaN:
            mantissa = kExtendedNaNMantissa;
            signAndExponent |= kExtendedExponentMask;
            break;
        case Kind::Finite:
            mantissa = mant_;
            signAndExponent |= u16(exp_ + kExtendedExponentBias);
            break;
    }

    std::memcpy(out, &mantissa, sizeof(mantissa));
    std::memcpy(out + sizeof(mantissa), &signAndExponent, sizeof(signAndExponent));
}

Extended Extended::fromBytes(const u8 in[kExtendedByteCount]) {
    u64 mantissa;
    u16 signAndExponent;
    std::memcpy(&mantissa, in, sizeof(mantissa));
    std::memcpy(&signAndExponent, in + sizeof(mantissa), sizeof(signAndExponent));

    const bool negative = signAndExponent >> kExtendedSignShift;
    const int biasedExponent = signAndExponent & kExtendedExponentMask;

    if (biasedExponent == kExtendedExponentMask) return (mantissa << 1) ? nan() : infinity(negative);
    if (mantissa == 0) return zero(negative);

    Extended result;
    result.kind_ = Kind::Finite;
    result.neg_ = negative;

    const int leadingZeros = __builtin_clzll(mantissa);  // a denormal or unnormal is normalised
    result.mant_ = mantissa << leadingZeros;
    result.exp_ = (biasedExponent == 0 ? 1 : biasedExponent) - kExtendedExponentBias - leadingZeros;

    return result;
}

Extended Extended::negated() const {
    Extended result = *this;
    result.neg_ = !neg_;
    return result;
}

// value = mantissa128 x 2^exponent (a little more when sticky), rounded to the precision's width
Extended Extended::finite(bool neg, i32 exponent, u128 mantissa128, bool sticky, Precision roundTo) {
    if (mantissa128 == 0) return zero(neg);

    const int bits = mantissaBits(roundTo);
    int top = leadingBit(mantissa128);
    const int dropBits = top + 1 - bits;
    u64 kept;

    if (dropBits <= 0) {
        kept = u64(mantissa128 << -dropBits);
    } else {
        u128 shifted = mantissa128 >> dropBits;
        const u128 remainder = mantissa128 & ((u128(1) << dropBits) - 1);
        const u128 half = u128(1) << (dropBits - 1);

        if (remainder > half || (remainder == half && (sticky || (shifted & 1)))) shifted++;

        if (shifted >> bits) {  // carried into a new top bit
            shifted >>= 1;
            top++;
        }

        kept = u64(shifted);
    }

    Extended result;
    result.kind_ = Kind::Finite;
    result.neg_ = neg;
    result.mant_ = kept << (kExtendedMantissaBits - bits);
    result.exp_ = exponent + top;
    if (result.exp_ > kExtendedMaxExponent) return infinity(neg);

    return result;
}

Extended Extended::add(const Extended& left, const Extended& right, Precision roundTo) {
    if (left.kind_ == Kind::NaN || right.kind_ == Kind::NaN) return nan();

    if (left.kind_ == Kind::Infinity || right.kind_ == Kind::Infinity) {
        if (left.kind_ == Kind::Infinity && right.kind_ == Kind::Infinity && left.neg_ != right.neg_) return nan();
        return left.kind_ == Kind::Infinity ? left : right;
    }

    if (left.kind_ == Kind::Zero && right.kind_ == Kind::Zero) return zero(left.neg_ && right.neg_);
    if (left.kind_ == Kind::Zero) return finite(right.neg_, right.exp_ - kExtendedTopBit, right.mant_, false, roundTo);
    if (right.kind_ == Kind::Zero) return finite(left.neg_, left.exp_ - kExtendedTopBit, left.mant_, false, roundTo);

    // the larger magnitude first
    const Extended* larger = &left;
    const Extended* smaller = &right;
    if (right.exp_ > left.exp_ || (right.exp_ == left.exp_ && right.mant_ > left.mant_)) std::swap(larger, smaller);

    const i32 exponentGap = larger->exp_ - smaller->exp_;
    const u128 largerMantissa = u128(larger->mant_) << kAddAlignShift;
    u128 smallerMantissa = u128(smaller->mant_) << kAddAlignShift;
    bool sticky = false;

    if (exponentGap >= kAddSticksAtGap) {
        smallerMantissa = 0;
        sticky = true;
    } else if (exponentGap > 0) {
        sticky = (smallerMantissa & ((u128(1) << exponentGap) - 1)) != 0;
        smallerMantissa >>= exponentGap;
    }

    const i32 exponent = larger->exp_ - kAddExponentOffset;
    if (larger->neg_ == smaller->neg_)
        return finite(larger->neg_, exponent, largerMantissa + smallerMantissa, sticky, roundTo);

    u128 difference = largerMantissa - smallerMantissa;
    if (sticky) difference -= 1;
    if (difference == 0 && !sticky) return zero(false);

    return finite(larger->neg_, exponent, difference, sticky, roundTo);
}

Extended Extended::sub(const Extended& left, const Extended& right, Precision roundTo) {
    return add(left, right.negated(), roundTo);
}

Extended Extended::mul(const Extended& left, const Extended& right, Precision roundTo) {
    if (left.kind_ == Kind::NaN || right.kind_ == Kind::NaN) return nan();

    const bool negative = left.neg_ != right.neg_;
    if (left.kind_ == Kind::Infinity || right.kind_ == Kind::Infinity) {
        if (left.kind_ == Kind::Zero || right.kind_ == Kind::Zero) return nan();
        return infinity(negative);
    }

    if (left.kind_ == Kind::Zero || right.kind_ == Kind::Zero) return zero(negative);

    return finite(negative, left.exp_ + right.exp_ - kMultiplyExponentOffset, u128(left.mant_) * right.mant_, false,
                  roundTo);
}

Extended Extended::div(const Extended& left, const Extended& right, Precision roundTo) {
    if (left.kind_ == Kind::NaN || right.kind_ == Kind::NaN) return nan();

    const bool negative = left.neg_ != right.neg_;
    if (left.kind_ == Kind::Infinity) return right.kind_ == Kind::Infinity ? nan() : infinity(negative);
    if (right.kind_ == Kind::Infinity) return zero(negative);
    if (right.kind_ == Kind::Zero) return left.kind_ == Kind::Zero ? nan() : infinity(negative);
    if (left.kind_ == Kind::Zero) return zero(negative);

    // 96 quotient bits by two steps of long division, the rest of the division the sticky bit
    const u128 numerator = u128(left.mant_) << kDivideFirstShift;
    u128 quotient = numerator / right.mant_;
    const u128 firstRemainder = numerator % right.mant_;
    const u128 nextNumerator = firstRemainder << kDivideSecondShift;

    quotient = (quotient << kDivideSecondShift) + nextNumerator / right.mant_;

    const bool sticky = nextNumerator % right.mant_ != 0;
    return finite(negative, left.exp_ - right.exp_ - kDivideQuotientBits, quotient, sticky, roundTo);
}

int Extended::compare(const Extended& left, const Extended& right) {
    if (left.kind_ == Kind::NaN || right.kind_ == Kind::NaN) return kUnordered;
    if (left.kind_ == Kind::Zero && right.kind_ == Kind::Zero) return 0;

    int leftSign = left.neg_ ? -1 : 1;
    if (left.kind_ == Kind::Zero) leftSign = 0;

    int rightSign = right.neg_ ? -1 : 1;
    if (right.kind_ == Kind::Zero) rightSign = 0;

    if (leftSign != rightSign) return leftSign < rightSign ? -1 : 1;

    int magnitudeOrder = 0;  // |left| against |right|
    if (left.kind_ == Kind::Infinity || right.kind_ == Kind::Infinity) {
        magnitudeOrder = (left.kind_ == Kind::Infinity ? 1 : 0) - (right.kind_ == Kind::Infinity ? 1 : 0);
    } else if (left.exp_ != right.exp_) {
        magnitudeOrder = left.exp_ < right.exp_ ? -1 : 1;
    } else if (left.mant_ != right.mant_) {
        magnitudeOrder = left.mant_ < right.mant_ ? -1 : 1;
    }

    return leftSign < 0 ? -magnitudeOrder : magnitudeOrder;
}

i32 ftol(const Extended& value) {
    const f64 asDouble = value.toDouble();
    if (!(asDouble > kBelowInt32Min && asDouble < kAboveInt32Max)) return INT32_MIN;
    return i32(asDouble);
}

}  // namespace LyN::FIRe::ActionScript::x87
