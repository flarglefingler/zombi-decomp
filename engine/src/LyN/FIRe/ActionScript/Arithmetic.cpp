#include "FIRe/ActionScript/Arithmetic.h"

#include <cmath>
#include <cstring>

#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/X87.h"

namespace LyN::FIRe::ActionScript::arith {

using x87::Extended;
using x87::Precision;

namespace {

bool sameBits(f64 a, f64 b) {
    u64 x, y;
    std::memcpy(&x, &a, 8);
    std::memcpy(&y, &b, 8);
    return x == y || (std::isnan(a) && std::isnan(b));
}

int index(Precision p) { return p == Precision::Single ? 0 : p == Precision::Double ? 1 : 2; }

// One operation at the precision now in force; with the census on, also at the other two
template <class Op>
f64 run(Op op) {
    const Precision now = x87::precision();
    const f64 result = op(now);
    if (coverage().enabled) {
        NumberCensus& c = coverage().arithmetic;
        const int i = index(now);
        c.total[i]++;
        if (!sameBits(result, op(Precision::Double))) c.differFromDouble[i]++;
        if (!sameBits(result, op(Precision::Extended))) c.differFromExtended[i]++;
    }

    return made(result);
}

}  // namespace

// 0xB07100 / 0xB07070: a value that is a whole number from 0 up is kept as an int, so -0 (equal
// to the int 0) becomes 0; everything else is stored as it is
f64 made(f64 result) { return result == 0 ? 0.0 : result; }

f64 add(f64 a, f64 b) {
    return run(
        [&](Precision p) { return Extended::add(Extended::fromDouble(a), Extended::fromDouble(b), p).toDouble(); });
}

f64 subtract(f64 a, f64 b) {
    return run(
        [&](Precision p) { return Extended::sub(Extended::fromDouble(a), Extended::fromDouble(b), p).toDouble(); });
}

f64 multiply(f64 a, f64 b) {
    return run(
        [&](Precision p) { return Extended::mul(Extended::fromDouble(a), Extended::fromDouble(b), p).toDouble(); });
}

f64 divide(f64 a, f64 b) {
    return run([&](Precision p) {
        const Extended x = Extended::fromDouble(a);
        if (b != 0) return Extended::div(x, Extended::fromDouble(b), p).toDouble();

        // 0xB32B90: a zero divisor gives the dividend times infinity, 0 / 0 NaN
        if (a != 0) return Extended::mul(x, Extended::infinity(false), p).toDouble();
        return f64(NAN);
    });
}

// 0xB32C90: _CIfmod is exact (FPREM), so the register's remainder is the double's
f64 modulo(f64 a, f64 b) {
    if (b == 0) return NAN;
    return made(std::fmod(a, b));
}

}  // namespace LyN::FIRe::ActionScript::arith
