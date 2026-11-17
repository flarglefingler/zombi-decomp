// Numbers to and from strings, as FIRe's runtime does them: x87 code, transcribed instruction by
// instruction with the registers' arithmetic done by fire::as::x87 at the precision of the call
// (docs/formats/fire.md 8.11). Checked digit for digit against the exe's own code under an
// emulator, at all three precisions: tools/fire_number_golden.py, `zd_fire --number-check`.
#include <cmath>
#include <cstring>

#include "FIRe/ActionScript/Conversions.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/NumberString.h"
#include "FIRe/ActionScript/X87.h"

namespace LyN::FIRe::ActionScript {

namespace {

using x87::Extended;
using x87::Precision;

// 10.0, [0xD250E8]
Extended ten() { return Extended::fromDouble(10.0); }

// 0xAFBE50: v x 10^n by repeated squaring of 10, every step rounded to the precision (the base
// squared up to 1e256 and beyond is rounded too: exact only to 1e27 in 64 bits); a negative
// exponent divides. Returns the register, not a double.
Extended scale10At(i32 n, f64 v, Precision p) {
    Extended value = Extended::fromDouble(v);
    if (n == 0) return value;
    Extended base = ten();
    const bool divide = n < 0;
    u32 k = divide ? 0u - u32(n) : u32(n);
    while (true) {
        if (k & 1) value = divide ? Extended::div(value, base, p) : Extended::mul(value, base, p);
        k >>= 1;
        base = Extended::mul(base, base, p);
        if (k == 0) break;
    }

    return value;
}

// 0xAF3270 with base 10: a signed int as digits
std::string intToString(i32 v) {
    if (v == 0) return "0";
    const bool neg = v < 0;
    u32 m = neg ? 0u - u32(v) : u32(v);
    std::string s;
    while (m) {
        s.insert(s.begin(), char('0' + m % 10));
        m /= 10;
    }

    return neg ? "-" + s : s;
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

int digitValue(char c, u32 radix) {
    int d = -1;
    if (c >= '0' && c <= '9')
        d = c - '0';
    else if (c >= 'a' && c <= 'z')
        d = c - 'a' + 10;
    else if (c >= 'A' && c <= 'Z')
        d = c - 'A' + 10;

    return d >= 0 && u32(d) < radix ? d : -1;
}

// FIRe's white space: space, tab, CR, LF (0xAF3340, 0xAF3480, 0xB2D300)
bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// 0xAF3480: a whole string as an int32 in a radix (white space, one sign, digits; a character that
// isn't a digit fails; none at all fails); the digits wrap
bool parseIntRadix(const char* p, u32 radix, i32& out) {
    while (isSpace(*p)) p++;
    bool neg = false;
    if (*p == '+' || *p == '-') neg = *p++ == '-';
    if (*p == '\0') return false;
    u32 v = 0;
    for (; *p; p++) {
        const int d = digitValue(*p, radix);
        if (d < 0) return false;
        v = v * radix + u32(d);
    }

    out = i32(neg ? 0u - v : v);
    return true;
}

// 0xB2DA90 / 0xB2DB10: "0x" 16, "0" followed only by octal digits 8, else 10, judged on the first
// characters as they stand (a sign or a space before them makes it decimal)
u32 guessRadix(const std::string& s) {
    if (!s.empty() && s[0] == '0') {
        if (s.size() > 1 && (s[1] == 'x' || s[1] == 'X')) return 16;
        for (size_t j = 1; j < s.size(); j++)
            if (s[j] < '0' || s[j] > '7') return 10;
        return 8;
    }

    return 10;
}

}  // namespace

x87::Extended scale10(i32 n, f64 v) { return scale10At(n, v, x87::precision()); }

// 0xAF3340: the decimal number at the start of a string. The digits are summed one at a time,
// each as digit x 10^k (scale10) added to the running sum, which is kept as a double between
// digits; strict: false unless the number is all of the string (the exponent's digits are
// accumulated in an int).
static bool parseDecimalNow(const char* p, bool strict, f64& out) {
    const Precision prec = x87::precision();
    bool anyDigit = false;
    i32 exponent = -1;  // the first digit's power of ten, once the integer digits are counted
    while (isSpace(*p)) p++;
    bool negative = false;
    if (*p == '+' || *p == '-') negative = *p++ == '-';
    const char* digits = p;
    const char* q = p;
    while (isDigit(*q)) {
        q++;
        exponent++;
        anyDigit = true;
    }

    if (*q == '.') {
        q++;
        while (isDigit(*q)) {
            q++;
            anyDigit = true;
        }
    }

    if (*q == 'e' || *q == 'E') {
        q++;
        bool expNegative = false;
        if (*q == '+')
            q++;
        else if (*q == '-') {
            expNegative = true;
            q++;
        }

        u32 e = 0;
        while (isDigit(*q)) e = e * 10 + u32(*q++ - '0');
        exponent += expNegative ? i32(0u - e) : i32(e);
    }

    if ((*q != '\0' && strict) || !anyDigit) return false;

    f64 sum = 0.0;
    for (p = digits;; p++) {
        if (!isDigit(*p)) {
            if (*p == '.') continue;
            break;
        }

        const int d = *p - '0';
        if (d != 0) sum = Extended::add(scale10(exponent, f64(d)), Extended::fromDouble(sum), prec).toDouble();
        exponent--;
    }

    out = negative ? -sum : sum;
    return true;
}

bool parseDecimal(const char* text, bool strict, f64& out) {
    if (!parseDecimalNow(text, strict, out)) return false;
    if (coverage().enabled) {
        NumberCensus& c = coverage().parses;
        const int i = x87::precision() == Precision::Single ? 0 : x87::precision() == Precision::Double ? 1 : 2;
        c.total[i]++;
        f64 other = 0;
        {
            const x87::PrecisionScope scope(Precision::Double);
            parseDecimalNow(text, strict, other);
            if (std::memcmp(&other, &out, 8) != 0) c.differFromDouble[i]++;
        }

        {
            const x87::PrecisionScope scope(Precision::Extended);
            parseDecimalNow(text, strict, other);
            if (std::memcmp(&other, &out, 8) != 0) c.differFromExtended[i]++;
        }
    }

    return true;
}

// 0xAF2E10: the number as text. An int32 value is printed as an int; the rest as 15 digits, made
// one at a time out of a mantissa in [1, 10) by "digit = truncate(r); r = (r - digit) x 10", the
// 16th digit rounding the 15th up from 5, trailing zeros dropped, exponential notation outside
// 1e-5 <= n < 1e15. The mantissa, the digits' remainder and the decimal exponent (the binary
// exponent x log10(2) rounded) are x87 registers.
namespace {
std::string formatNumber(f64 n) {
    const Precision prec = x87::precision();
    if (std::isinf(n)) return n < 0 ? "-Infinity" : "Infinity";  // 0xB32C00
    if (n == 0) return "0";
    if (std::isnan(n)) return "NaN";  // 0xB32C30

    const i32 asInt = x87::ftol(Extended::fromDouble(n));  // 0xAA23A0
    if (f64(asInt) == n && asInt != INT32_MIN) return intToString(asInt);

    char buf[300] = {};
    int ebx = 0;  // the write position
    f64 magnitude = n;

    if (n < 0) {
        buf[ebx++] = '-';
        magnitude = -n;
    }

    const int numberStart = ebx;

    // the decimal exponent: floor(log2) x log10(2), rounded half away from zero
    int binaryExponent = 0;
    std::frexp(magnitude, &binaryExponent);  // [0xC5E5A4]
    binaryExponent--;
    const Extended log10of2 = Extended::fromDouble(0.30102999566398120);  // [0xD046B8]
    const Extended half = Extended::fromDouble(0.5);                      // [0xC75A98]
    const Extended product = Extended::mul(Extended::fromInt(binaryExponent), log10of2, prec);
    const bool nonNegative = x87::Extended::compare(Extended::zero(), product) <= 0;
    i32 edi = x87::ftol(nonNegative ? Extended::add(product, half, prec) : Extended::sub(product, half, prec));

    // the mantissa: magnitude / 10^edi, kept in [1, 10)
    Extended r = scale10(-edi, magnitude);
    if (x87::ftol(r) == 0) {
        edi--;
        r = scale10(-edi, magnitude);
    }

    if (x87::ftol(r) >= 10) {
        edi++;
        r = scale10(-edi, magnitude);
    }

    // one digit: truncate, subtract, times ten
    auto digit = [&]() {
        const i32 d = x87::ftol(r);
        r = Extended::mul(Extended::sub(r, Extended::fromInt(d), prec), ten(), prec);
        return char(d + '0');
    };

    int esi = 0;     // where the number starts, for the leading zero
    int dotAt = 0;   // [EBP-0x10]: the second character
    if (u32(edi + 5) <= 4) {
        // 1e-5 <= n < 1: "00." and the zeros, then 15 digits
        esi = ebx;
        buf[ebx] = '0';
        dotAt = ebx + 1;
        buf[ebx + 1] = '0';
        buf[ebx + 2] = '.';
        ebx += 3;
        for (int zeros = -1 - edi; zeros > 0; zeros--) buf[ebx++] = '0';
        for (int i = 0; i < 15; i++) buf[ebx++] = digit();
        edi = 0;
    } else if (edi >= 15) {
        // 1e15 and up: "d." and 14 digits, the exponent follows
        esi = numberStart;
        buf[ebx++] = char(x87::ftol(r) + '0');
        {
            const i32 d = x87::ftol(r);
            r = Extended::mul(Extended::sub(r, Extended::fromInt(d), prec), ten(), prec);
        }

        dotAt = ebx;
        buf[ebx++] = '.';
        for (int i = 0; i < 14; i++) buf[ebx++] = digit();
    } else {
        // 1 <= n < 1e15 (and the tiny ones, below 1e-5, which print as exponents): the leading
        // digit (nothing for a zero one), edi more digits, the point, the rest up to 15
        esi = ebx;
        buf[ebx] = '0';
        dotAt = ebx + 1;
        ebx++;
        {
            const i32 d = x87::ftol(r);
            r = Extended::mul(Extended::sub(r, Extended::fromInt(d), prec), ten(), prec);
            if (d != 0) buf[ebx++] = char(d + '0');
        }

        i32 integerDigits = 0;
        if (edi > 0) {
            integerDigits = edi;
            do {
                buf[ebx++] = digit();
                edi--;
            } while (edi > 0);
        }

        buf[ebx++] = '.';
        if (integerDigits < 14) {
            for (int i = 14 - integerDigits; i > 0; i--) {
                if (r.isZero())
                    buf[ebx++] = '0';
                else
                    buf[ebx++] = digit();
            }
        }
    }

    // the 16th digit rounds the rest up
    if (x87::ftol(r) > 4) {
        for (int at = ebx - 1; at >= 0; at--) {
            char c = buf[at];
            if (c < '0') continue;  // the point, the sign
            buf[at] = ++c;
            if (c != ':') break;
            buf[at] = '0';
        }
    }

    // trailing zeros and a bare point go
    if (buf[ebx - 1] == '0') {
        ebx--;
        while (buf[ebx - 1] == '0') ebx--;
    }

    if (buf[ebx - 1] == '.') ebx--;

    if (edi != 0) {
        // the exponent form: the mantissa is shifted so its first digit is the units' digit
        int first = 0;
        while (first < ebx && buf[first] == '0') first++;
        if (ebx == first) {
            buf[ebx++] = '1';
            edi++;
        } else {
            int last = ebx;
            if (ebx > first) {
                do last--;
                while (buf[last] == '0' && last > first);
            }

            if (first == last) {
                edi += ebx - first - 1;
                ebx = last + 1;
            }
        }

        buf[ebx++] = 'e';
        if (edi > 0) buf[ebx++] = '+';
        for (char c : intToString(edi)) buf[ebx++] = c;
    }

    buf[ebx] = '\0';

    // a leading "0" not followed by the point goes
    if (buf[esi] == '0' && buf[dotAt] != '.') {
        for (int i = esi; buf[i]; i++) buf[i] = buf[i + 1];
    }

    return buf;
}
}  // namespace

std::string numberToString(f64 n) {
    const std::string text = formatNumber(n);
    if (coverage().enabled && std::isfinite(n) && n != 0 && !(f64(x87::ftol(Extended::fromDouble(n))) == n)) {
        NumberCensus& c = coverage().formats;
        const int i = x87::precision() == Precision::Single ? 0 : x87::precision() == Precision::Double ? 1 : 2;
        c.total[i]++;
        {
            const x87::PrecisionScope scope(Precision::Double);
            if (formatNumber(n) != text) c.differFromDouble[i]++;
        }

        {
            const x87::PrecisionScope scope(Precision::Extended);
            if (formatNumber(n) != text) c.differFromExtended[i]++;
        }
    }

    return text;
}

// ToNumber of a string (0xAFF110, type 4) [V]: "0x.." 16, "0" followed only by octal digits 8,
// else a decimal (0xAF3340); the radix ones through 0xAF3480 as an int32, NaN if it isn't one
f64 stringToNumber(const std::string& s) {
    const u32 radix = guessRadix(s);
    if (radix != 10) {
        i32 v = 0;
        return parseIntRadix(radix == 16 ? s.c_str() + 2 : s.c_str(), radix, v) ? f64(v) : NAN;
    }

    f64 out = 0;
    return parseDecimal(s.c_str(), true, out) ? out : NAN;
}

// parseFloat (ASnative 100, 3: 0xB2D300 case 3): 0xAF3340 without the "all of it" rule
f64 parseFloatPrefix(const std::string& s) {
    f64 out = 0;
    return parseDecimal(s.c_str(), false, out) ? out : NAN;
}

// parseInt (ASnative 100, 2: 0xB2D300 case 2) [V]: without a radix, a string that starts "0x" or
// "0X" is read in 16 after those two characters (0xB2DA90, the first characters as they stand: no
// sign or space before them), a "0" followed by nothing but 0-7 (0xB2DB10, "0" alone too) in 8,
// else in 10; with one, the radix is the argument as an integer and only the "0x" is skipped.
// Then (0xB2FE20): a radix outside 2-36 is NaN; spaces, tabs, CRs and LFs skipped, one sign, the
// digits 0-9 a-z A-Z below the radix up to the first other character, the value built as
// radix x value + digit in registers and kept as a double between digits, none at all NaN; the
// sign applies at the end.
f64 parseIntString(const std::string& str, i32 radixArg, bool radixGiven) {
    const char* p = str.c_str();
    const bool hex = p[0] == '0' && (p[1] == 'x' || p[1] == 'X');
    i32 radix;

    if (radixGiven) {
        radix = radixArg;
        if (hex) p += 2;
    } else if (hex) {
        radix = 16;
        p += 2;
    } else {
        radix = guessRadix(str) == 8 ? 8 : 10;
    }

    if (radix < 2 || radix > 36) return NAN;
    while (isSpace(*p)) p++;
    bool negative = false;
    if (*p == '+' || *p == '-') negative = *p++ == '-';
    const Precision prec = x87::precision();
    bool any = false;
    f64 result = 0;

    for (; *p; p++) {
        const int d = digitValue(*p, u32(radix));
        if (d < 0) break;
        const Extended scaled = Extended::mul(Extended::fromInt(radix), Extended::fromDouble(result), prec);
        result = Extended::add(scaled, Extended::fromInt(d), prec).toDouble();
        any = true;
    }

    if (!any) return NAN;
    return negative ? -result : result;
}

}  // namespace LyN::FIRe::ActionScript
