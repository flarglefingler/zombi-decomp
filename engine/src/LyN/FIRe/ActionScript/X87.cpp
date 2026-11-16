#include "FIRe/ActionScript/X87.h"

#include <cmath>
#include <cstring>

namespace LyN::FIRe::ActionScript::x87 {

namespace {

using u128 = unsigned __int128;

thread_local Precision gPrecision = kAmbientPrecision;

int mantissaBits(Precision p) {
    switch (p) {
        case Precision::Single:
            return 24;
        case Precision::Double:
            return 53;
        case Precision::Extended:
            return 64;
    }

    return 64;
}

int leadingBit(u128 v) {
    const u64 hi = u64(v >> 64);
    if (hi) return 127 - __builtin_clzll(hi);
    return 63 - __builtin_clzll(u64(v));
}

}  // namespace

Precision precision() { return gPrecision; }

void setPrecision(Precision p) { gPrecision = p; }

Extended Extended::zero(bool negative) {
    Extended r;
    r.kind_ = Kind::Zero;
    r.neg_ = negative;
    return r;
}

Extended Extended::infinity(bool negative) {
    Extended r;
    r.kind_ = Kind::Infinity;
    r.neg_ = negative;
    return r;
}

// The "real indefinite" the FPU makes of an invalid operation: a quiet NaN with the sign set
Extended Extended::nan() {
    Extended r;
    r.kind_ = Kind::NaN;
    r.neg_ = true;
    return r;
}

Extended Extended::fromDouble(f64 d) {
    u64 bits;
    std::memcpy(&bits, &d, 8);
    const bool neg = bits >> 63;
    const i32 e = i32((bits >> 52) & 0x7FF);
    u64 frac = bits & 0xFFFFFFFFFFFFFull;

    if (e == 0x7FF) return frac ? nan() : infinity(neg);
    if (e == 0 && frac == 0) return zero(neg);
    Extended r;
    r.kind_ = Kind::Finite;
    r.neg_ = neg;
    if (e == 0) {  // denormal
        const int lead = 63 - __builtin_clzll(frac);
        r.mant_ = frac << (63 - lead);
        r.exp_ = lead - 1074;
    } else {
        r.mant_ = (frac | (1ull << 52)) << 11;
        r.exp_ = e - 1023;
    }

    return r;
}

Extended Extended::fromInt(i64 v) {
    if (v == 0) return zero(false);
    const bool neg = v < 0;
    const u64 mag = neg ? 0 - u64(v) : u64(v);
    const int lead = 63 - __builtin_clzll(mag);
    Extended r;

    r.kind_ = Kind::Finite;
    r.neg_ = neg;
    r.mant_ = mag << (63 - lead);
    r.exp_ = lead;

    return r;
}

f64 Extended::toDouble() const {
    u64 bits = 0;
    const u64 sign = neg_ ? 1ull << 63 : 0;
    switch (kind_) {
        case Kind::Zero:
            bits = sign;
            break;
        case Kind::Infinity:
            bits = sign | 0x7FF0000000000000ull;
            break;
        case Kind::NaN:
            bits = 0xFFF8000000000000ull;
            break;
        case Kind::Finite: {
            if (exp_ > 1023) {
                bits = sign | 0x7FF0000000000000ull;
                break;
            }

            // the unit of the last place: 2^(exp - 52), or the denormals' 2^-1074
            i32 lsbExp = exp_ - 52 < -1074 ? -1074 : exp_ - 52;
            const int drop = lsbExp - exp_ + 63;
            u64 kept = 0;

            if (drop <= 64) {
                const u128 m = mant_;
                kept = u64(m >> drop);
                const u128 rem = m & ((u128(1) << drop) - 1);
                const u128 half = u128(1) << (drop - 1);
                if (rem > half || (rem == half && (kept & 1))) kept++;
            }

            if (kept == (1ull << 53)) {  // rounded up into the next binade
                kept >>= 1;
                lsbExp++;
            }

            if (kept == 0) {
                bits = sign;
            } else if (lsbExp + 52 > 1023) {
                bits = sign | 0x7FF0000000000000ull;
            } else if (kept >= (1ull << 52)) {
                bits = sign | (u64(lsbExp + 52 + 1023) << 52) | (kept - (1ull << 52));
            } else {
                bits = sign | kept;  // denormal
            }

            break;
        }
    }

    f64 d;
    std::memcpy(&d, &bits, 8);
    return d;
}

void Extended::toBytes(u8 out[10]) const {
    u64 mant = 0;
    u16 se = neg_ ? 0x8000 : 0;
    switch (kind_) {
        case Kind::Zero:
            break;
        case Kind::Infinity:
            mant = 0x8000000000000000ull;
            se |= 0x7FFF;
            break;
        case Kind::NaN:
            mant = 0xC000000000000000ull;
            se |= 0x7FFF;
            break;
        case Kind::Finite:
            mant = mant_;
            se |= u16(exp_ + 16383);
            break;
    }

    std::memcpy(out, &mant, 8);
    std::memcpy(out + 8, &se, 2);
}

Extended Extended::fromBytes(const u8 in[10]) {
    u64 mant;
    u16 se;
    std::memcpy(&mant, in, 8);
    std::memcpy(&se, in + 8, 2);
    const bool neg = se >> 15;
    const int e = se & 0x7FFF;
    if (e == 0x7FFF) return (mant << 1) ? nan() : infinity(neg);
    if (mant == 0) return zero(neg);
    Extended r;
    r.kind_ = Kind::Finite;
    r.neg_ = neg;
    const int lead = __builtin_clzll(mant);  // a denormal or unnormal is normalised
    r.mant_ = mant << lead;
    r.exp_ = (e == 0 ? 1 : e) - 16383 - lead;

    return r;
}

Extended Extended::negated() const {
    Extended r = *this;
    r.neg_ = !neg_;
    return r;
}

// value = mant128 x 2^exp (a little more when sticky), rounded to the precision's width
Extended Extended::finite(bool neg, i32 e, u128 m, bool sticky, Precision p) {
    if (m == 0) return zero(neg);
    const int bits = mantissaBits(p);
    int top = leadingBit(m);
    const int drop = top + 1 - bits;
    u64 kept;

    if (drop <= 0) {
        kept = u64(m << -drop);
    } else {
        u128 k = m >> drop;
        const u128 rem = m & ((u128(1) << drop) - 1);
        const u128 half = u128(1) << (drop - 1);

        if (rem > half || (rem == half && (sticky || (k & 1)))) k++;
        if (k >> bits) {  // carried into a new top bit
            k >>= 1;
            top++;
        }

        kept = u64(k);
    }

    Extended r;
    r.kind_ = Kind::Finite;
    r.neg_ = neg;
    r.mant_ = kept << (64 - bits);
    r.exp_ = e + top;
    if (r.exp_ > 16383) return infinity(neg);

    return r;
}

Extended Extended::add(const Extended& a, const Extended& b, Precision p) {
    if (a.kind_ == Kind::NaN || b.kind_ == Kind::NaN) return nan();
    if (a.kind_ == Kind::Infinity || b.kind_ == Kind::Infinity) {
        if (a.kind_ == Kind::Infinity && b.kind_ == Kind::Infinity && a.neg_ != b.neg_) return nan();
        return a.kind_ == Kind::Infinity ? a : b;
    }

    if (a.kind_ == Kind::Zero && b.kind_ == Kind::Zero) return zero(a.neg_ && b.neg_);
    if (a.kind_ == Kind::Zero) return finite(b.neg_, b.exp_ - 63, b.mant_, false, p);
    if (b.kind_ == Kind::Zero) return finite(a.neg_, a.exp_ - 63, a.mant_, false, p);

    // the larger magnitude first
    const Extended* big = &a;
    const Extended* small = &b;
    if (b.exp_ > a.exp_ || (b.exp_ == a.exp_ && b.mant_ > a.mant_)) std::swap(big, small);
    const i32 diff = big->exp_ - small->exp_;
    const u128 bigM = u128(big->mant_) << 63;
    u128 smallM = u128(small->mant_) << 63;
    bool sticky = false;

    if (diff >= 127) {
        smallM = 0;
        sticky = true;
    } else if (diff > 0) {
        sticky = (smallM & ((u128(1) << diff) - 1)) != 0;
        smallM >>= diff;
    }

    const i32 e = big->exp_ - 126;
    if (big->neg_ == small->neg_) return finite(big->neg_, e, bigM + smallM, sticky, p);
    u128 r = bigM - smallM;
    if (sticky) r -= 1;
    if (r == 0 && !sticky) return zero(false);

    return finite(big->neg_, e, r, sticky, p);
}

Extended Extended::sub(const Extended& a, const Extended& b, Precision p) { return add(a, b.negated(), p); }

Extended Extended::mul(const Extended& a, const Extended& b, Precision p) {
    if (a.kind_ == Kind::NaN || b.kind_ == Kind::NaN) return nan();
    const bool neg = a.neg_ != b.neg_;
    if (a.kind_ == Kind::Infinity || b.kind_ == Kind::Infinity) {
        if (a.kind_ == Kind::Zero || b.kind_ == Kind::Zero) return nan();
        return infinity(neg);
    }

    if (a.kind_ == Kind::Zero || b.kind_ == Kind::Zero) return zero(neg);
    return finite(neg, a.exp_ + b.exp_ - 126, u128(a.mant_) * b.mant_, false, p);
}

Extended Extended::div(const Extended& a, const Extended& b, Precision p) {
    if (a.kind_ == Kind::NaN || b.kind_ == Kind::NaN) return nan();
    const bool neg = a.neg_ != b.neg_;
    if (a.kind_ == Kind::Infinity) return b.kind_ == Kind::Infinity ? nan() : infinity(neg);
    if (b.kind_ == Kind::Infinity) return zero(neg);
    if (b.kind_ == Kind::Zero) return a.kind_ == Kind::Zero ? nan() : infinity(neg);
    if (a.kind_ == Kind::Zero) return zero(neg);

    // 96 quotient bits by two steps of long division, the rest of the division the sticky bit
    const u128 num = u128(a.mant_) << 64;
    u128 q = num / b.mant_;
    const u128 r1 = num % b.mant_;
    const u128 next = r1 << 32;

    q = (q << 32) + next / b.mant_;
    const bool sticky = next % b.mant_ != 0;
    return finite(neg, a.exp_ - b.exp_ - 96, q, sticky, p);
}

int Extended::compare(const Extended& a, const Extended& b) {
    if (a.kind_ == Kind::NaN || b.kind_ == Kind::NaN) return 2;
    if (a.kind_ == Kind::Zero && b.kind_ == Kind::Zero) return 0;
    const int sa = a.kind_ == Kind::Zero ? 0 : (a.neg_ ? -1 : 1);
    const int sb = b.kind_ == Kind::Zero ? 0 : (b.neg_ ? -1 : 1);
    if (sa != sb) return sa < sb ? -1 : 1;
    int mag = 0;  // |a| against |b|
    if (a.kind_ == Kind::Infinity || b.kind_ == Kind::Infinity) {
        mag = (a.kind_ == Kind::Infinity ? 1 : 0) - (b.kind_ == Kind::Infinity ? 1 : 0);
    } else if (a.exp_ != b.exp_) {
        mag = a.exp_ < b.exp_ ? -1 : 1;
    } else if (a.mant_ != b.mant_) {
        mag = a.mant_ < b.mant_ ? -1 : 1;
    }

    return sa < 0 ? -mag : mag;
}

i32 ftol(const Extended& v) {
    const f64 d = v.toDouble();
    if (!(d > -2147483649.0 && d < 2147483648.0)) return INT32_MIN;
    return i32(d);
}

}  // namespace LyN::FIRe::ActionScript::x87
