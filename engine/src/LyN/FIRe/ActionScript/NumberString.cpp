// Numbers to and from strings, as FIRe's runtime does them: x87 code, transcribed instruction by
// instruction with the registers' arithmetic done by fire::as::x87 at the precision of the call
// (docs/formats/fire.md 8.11). Checked digit for digit against the exe's own code under an
// emulator, at all three precisions: tools/fire_number_golden.py, `zd_fire --number-check`.
// Holds: scale10 (v x 10^n), parseDecimal (the decimal number at the start of a text, 0xAF3340),
// numberToString (ToString of a number, 0xAF2E10), stringToNumber (ToNumber of a string, 0xAFF110)
// and the two natives parseFloatPrefix and parseIntString (ASnative 100, 3 and 2: 0xB2D300), with
// the small helpers they share (digits, white space, the radix guess of 0xB2DA90 / 0xB2DB10).
#include <cmath>
#include <cstring>

#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/NumberString.h"
#include "FIRe/ActionScript/X87.h"

namespace LyN::FIRe::ActionScript {

namespace {

using x87::Extended;
using x87::Precision;

// The radixes the conversions know (0xAF3270, 0xAF3480, 0xB2DA90, 0xB2DB10, 0xB2FE20).
constexpr int kDecimalRadix = 10;
constexpr int kHexRadix = 16;
constexpr int kOctalRadix = 8;
// parseInt: a radix outside 2-36 is NaN
constexpr int kMinRadix = 2;
constexpr int kMaxRadix = 36;

constexpr int kHexPrefixLength = 2;         // the "0x" in front of a hexadecimal text
constexpr int kFirstLetterDigitValue = 10;  // the letters a-z / A-Z are the digits 10 to 35

// numberToString (0xAF2E10): the layout of the text.
constexpr int kSignificantDigits = 15;         // the digits printed (the 16th only rounds)
constexpr int kFormatBufferSize = 300;         // the text's buffer
constexpr int kLowestPlainExponent = 5;        // 1e-5 <= n < 1 prints plainly, as "0." and zeros
constexpr int kFirstExponentialExponent = 15;  // 1e15 and up prints in exponential notation
constexpr int kHighestTruncatedDigit = 4;      // a 16th digit above this (5 and more) rounds the 15th up

// 10.0, [0xD250E8]
Extended ten() { return Extended::fromDouble(10.0); }

// 0xAFBE50: v x 10^n by repeated squaring of 10, every step rounded to the precision (the base
// squared up to 1e256 and beyond is rounded too: exact only to 1e27 in 64 bits); a negative
// exponent divides. Returns the register, not a double.
Extended scale10At(i32 exponent, f64 value, Precision roundTo) {
    Extended scaled = Extended::fromDouble(value);
    if (exponent == 0) return scaled;

    Extended base = ten();
    const bool divide = exponent < 0;
    u32 remainingBits = divide ? 0u - u32(exponent) : u32(exponent);

    while (true) {
        if (remainingBits & 1)
            scaled = divide ? Extended::div(scaled, base, roundTo) : Extended::mul(scaled, base, roundTo);

        remainingBits >>= 1;
        base = Extended::mul(base, base, roundTo);
        if (remainingBits == 0) break;
    }

    return scaled;
}

// 0xAF3270 with base 10: a signed int as digits
std::string intToString(i32 value) {
    if (value == 0) return "0";

    const bool negative = value < 0;
    u32 magnitude = negative ? 0u - u32(value) : u32(value);
    std::string digits;

    while (magnitude) {
        digits.insert(digits.begin(), char('0' + magnitude % kDecimalRadix));
        magnitude /= kDecimalRadix;
    }

    return negative ? "-" + digits : digits;
}

bool isDigit(char character) { return character >= '0' && character <= '9'; }

// The value of a digit character in a radix (0-9, a-z, A-Z), or -1 when it isn't one below the radix.
int digitValue(char character, u32 radix) {
    int value = -1;

    if (character >= '0' && character <= '9')
        value = character - '0';
    else if (character >= 'a' && character <= 'z')
        value = character - 'a' + kFirstLetterDigitValue;
    else if (character >= 'A' && character <= 'Z')
        value = character - 'A' + kFirstLetterDigitValue;

    return value >= 0 && u32(value) < radix ? value : -1;
}

// FIRe's white space: space, tab, CR, LF (0xAF3340, 0xAF3480, 0xB2D300)
bool isSpace(char character) { return character == ' ' || character == '\t' || character == '\r' || character == '\n'; }

// 0xAF3480: a whole string as an int32 in a radix (white space, one sign, digits; a character that
// isn't a digit fails; none at all fails); the digits wrap
bool parseIntRadix(const char* cursor, u32 radix, i32& out) {
    while (isSpace(*cursor)) cursor++;

    bool negative = false;
    if (*cursor == '+' || *cursor == '-') negative = *cursor++ == '-';
    if (*cursor == '\0') return false;

    u32 value = 0;
    for (; *cursor; cursor++) {
        const int digit = digitValue(*cursor, radix);
        if (digit < 0) return false;

        value = value * radix + u32(digit);
    }

    out = i32(negative ? 0u - value : value);
    return true;
}

// 0xB2DA90 / 0xB2DB10: "0x" 16, "0" followed only by octal digits 8, else 10, judged on the first
// characters as they stand (a sign or a space before them makes it decimal)
u32 guessRadix(const std::string& text) {
    if (!text.empty() && text[0] == '0') {
        if (text.size() > 1 && (text[1] == 'x' || text[1] == 'X')) return kHexRadix;

        for (size_t j = 1; j < text.size(); j++)
            if (text[j] < '0' || text[j] > '7') return kDecimalRadix;

        return kOctalRadix;
    }

    return kDecimalRadix;
}

// The census column of the precision in force: 0 for 24 bits, 1 for 53, 2 for 64.
int censusColumn() {
    if (x87::precision() == Precision::Single) return 0;
    if (x87::precision() == Precision::Double) return 1;
    return 2;
}

}  // namespace

x87::Extended scale10(i32 exponent, f64 value) { return scale10At(exponent, value, x87::precision()); }

// 0xAF3340: the decimal number at the start of a string. The digits are summed one at a time,
// each as digit x 10^k (scale10) added to the running sum, which is kept as a double between
// digits; strict: false unless the number is all of the string (the exponent's digits are
// accumulated in an int).
static bool parseDecimalNow(const char* text, bool strict, f64& out) {
    const Precision prec = x87::precision();
    bool anyDigit = false;
    i32 exponent = -1;  // the first digit's power of ten, once the integer digits are counted

    while (isSpace(*text)) text++;

    bool negative = false;
    if (*text == '+' || *text == '-') negative = *text++ == '-';

    const char* digits = text;
    const char* cursor = text;

    while (isDigit(*cursor)) {
        cursor++;
        exponent++;
        anyDigit = true;
    }

    if (*cursor == '.') {
        cursor++;

        while (isDigit(*cursor)) {
            cursor++;
            anyDigit = true;
        }
    }

    if (*cursor == 'e' || *cursor == 'E') {
        cursor++;

        bool exponentNegative = false;
        if (*cursor == '+') {
            cursor++;
        } else if (*cursor == '-') {
            exponentNegative = true;
            cursor++;
        }

        u32 exponentValue = 0;
        while (isDigit(*cursor)) exponentValue = exponentValue * kDecimalRadix + u32(*cursor++ - '0');

        exponent += exponentNegative ? i32(0u - exponentValue) : i32(exponentValue);
    }

    if ((*cursor != '\0' && strict) || !anyDigit) return false;

    f64 sum = 0.0;
    for (text = digits;; text++) {
        if (!isDigit(*text)) {
            if (*text == '.') continue;
            break;
        }

        const int digit = *text - '0';
        if (digit != 0) sum = Extended::add(scale10(exponent, f64(digit)), Extended::fromDouble(sum), prec).toDouble();

        exponent--;
    }

    out = negative ? -sum : sum;
    return true;
}

bool parseDecimal(const char* text, bool strict, f64& out) {
    if (!parseDecimalNow(text, strict, out)) return false;

    if (coverage().enabled) {
        NumberCensus& census = coverage().parses;
        const int column = censusColumn();
        census.total[column]++;

        f64 other = 0;
        {
            const x87::PrecisionScope scope(Precision::Double);
            parseDecimalNow(text, strict, other);
            if (std::memcmp(&other, &out, sizeof(out)) != 0) census.differFromDouble[column]++;
        }

        {
            const x87::PrecisionScope scope(Precision::Extended);
            parseDecimalNow(text, strict, other);
            if (std::memcmp(&other, &out, sizeof(out)) != 0) census.differFromExtended[column]++;
        }
    }

    return true;
}

// 0xAF2E10: the number as text. An int32 value is printed as an int; the rest as 15 digits, made
// one at a time out of a mantissa in [1, 10) by "digit = truncate(r); r = (r - digit) x 10", the
// 16th digit rounding the 15th up from 5, trailing zeros dropped, exponential notation outside
// 1e-5 <= n < 1e15. The mantissa, the digits' remainder and the decimal exponent (the binary
// exponent x log10(2) rounded) are x87 registers.
// The function stays whole although it has seams (the three layouts, the rounding, the exponent
// form): cut into steps the compiler outlines two of them and lays the registers out differently.
namespace {
std::string formatNumber(f64 number) {
    const Precision prec = x87::precision();
    if (std::isinf(number)) return number < 0 ? "-Infinity" : "Infinity";  // 0xB32C00
    if (number == 0) return "0";
    if (std::isnan(number)) return "NaN";  // 0xB32C30

    const i32 asInt = x87::ftol(Extended::fromDouble(number));  // 0xAA23A0
    if (f64(asInt) == number && asInt != INT32_MIN) return intToString(asInt);

    char text[kFormatBufferSize] = {};
    int writeAt = 0;  // the write position
    f64 magnitude = number;

    if (number < 0) {
        text[writeAt++] = '-';
        magnitude = -number;
    }

    const int numberStart = writeAt;

    // the decimal exponent: floor(log2) x log10(2), rounded half away from zero
    int binaryExponent = 0;
    std::frexp(magnitude, &binaryExponent);  // [0xC5E5A4]
    binaryExponent--;

    const Extended log10of2 = Extended::fromDouble(0.30102999566398120);  // [0xD046B8]
    const Extended half = Extended::fromDouble(0.5);                      // [0xC75A98]
    const Extended product = Extended::mul(Extended::fromInt(binaryExponent), log10of2, prec);
    const bool nonNegative = x87::Extended::compare(Extended::zero(), product) <= 0;
    i32 decimalExponent =
        x87::ftol(nonNegative ? Extended::add(product, half, prec) : Extended::sub(product, half, prec));

    // the mantissa: magnitude / 10^decimalExponent, kept in [1, 10)
    Extended mantissa = scale10(-decimalExponent, magnitude);
    if (x87::ftol(mantissa) == 0) {
        decimalExponent--;
        mantissa = scale10(-decimalExponent, magnitude);
    }

    if (x87::ftol(mantissa) >= kDecimalRadix) {
        decimalExponent++;
        mantissa = scale10(-decimalExponent, magnitude);
    }

    // one digit: truncate, subtract, times ten
    auto takeDigit = [&]() {
        const i32 truncated = x87::ftol(mantissa);
        mantissa = Extended::mul(Extended::sub(mantissa, Extended::fromInt(truncated), prec), ten(), prec);
        return char(truncated + '0');
    };

    int leadingZeroAt = 0;  // where the number starts, for the leading zero
    int dotAt = 0;          // [EBP-0x10]: the second character

    if (u32(decimalExponent + kLowestPlainExponent) <= kLowestPlainExponent - 1) {
        // 1e-5 <= n < 1: "00." and the zeros, then 15 digits
        leadingZeroAt = writeAt;
        text[writeAt] = '0';
        dotAt = writeAt + 1;
        text[writeAt + 1] = '0';
        text[writeAt + 2] = '.';
        writeAt += 3;

        for (int zeros = -1 - decimalExponent; zeros > 0; zeros--) text[writeAt++] = '0';
        for (int i = 0; i < kSignificantDigits; i++) text[writeAt++] = takeDigit();

        decimalExponent = 0;
    } else if (decimalExponent >= kFirstExponentialExponent) {
        // 1e15 and up: "d." and 14 digits, the exponent follows
        leadingZeroAt = numberStart;
        text[writeAt++] = char(x87::ftol(mantissa) + '0');
        {
            const i32 truncated = x87::ftol(mantissa);
            mantissa = Extended::mul(Extended::sub(mantissa, Extended::fromInt(truncated), prec), ten(), prec);
        }

        dotAt = writeAt;
        text[writeAt++] = '.';

        for (int i = 0; i < kSignificantDigits - 1; i++) text[writeAt++] = takeDigit();
    } else {
        // 1 <= n < 1e15 (and the tiny ones, below 1e-5, which print as exponents): the leading
        // digit (nothing for a zero one), decimalExponent more digits, the point, the rest up to 15
        leadingZeroAt = writeAt;
        text[writeAt] = '0';
        dotAt = writeAt + 1;
        writeAt++;
        {
            const i32 truncated = x87::ftol(mantissa);
            mantissa = Extended::mul(Extended::sub(mantissa, Extended::fromInt(truncated), prec), ten(), prec);
            if (truncated != 0) text[writeAt++] = char(truncated + '0');
        }

        i32 integerDigits = 0;
        if (decimalExponent > 0) {
            integerDigits = decimalExponent;
            do {
                text[writeAt++] = takeDigit();
                decimalExponent--;
            } while (decimalExponent > 0);
        }

        text[writeAt++] = '.';
        if (integerDigits < kSignificantDigits - 1) {
            for (int i = kSignificantDigits - 1 - integerDigits; i > 0; i--) {
                if (mantissa.isZero())
                    text[writeAt++] = '0';
                else
                    text[writeAt++] = takeDigit();
            }
        }
    }

    // the 16th digit rounds the rest up
    if (x87::ftol(mantissa) > kHighestTruncatedDigit) {
        for (int at = writeAt - 1; at >= 0; at--) {
            char character = text[at];
            if (character < '0') continue;  // the point, the sign

            text[at] = ++character;
            if (character != ':') break;  // ':' is '9' + 1: the carry goes on to the digit before

            text[at] = '0';
        }
    }

    // trailing zeros and a bare point go
    if (text[writeAt - 1] == '0') {
        writeAt--;
        while (text[writeAt - 1] == '0') writeAt--;
    }

    if (text[writeAt - 1] == '.') writeAt--;

    if (decimalExponent != 0) {
        // the exponent form: the mantissa is shifted so its first digit is the units' digit
        int first = 0;
        while (first < writeAt && text[first] == '0') first++;

        if (writeAt == first) {
            text[writeAt++] = '1';
            decimalExponent++;
        } else {
            int last = writeAt;
            if (writeAt > first) {
                do {
                    last--;
                } while (text[last] == '0' && last > first);
            }

            if (first == last) {
                decimalExponent += writeAt - first - 1;
                writeAt = last + 1;
            }
        }

        text[writeAt++] = 'e';
        if (decimalExponent > 0) text[writeAt++] = '+';

        for (char character : intToString(decimalExponent)) text[writeAt++] = character;
    }

    text[writeAt] = '\0';

    // a leading "0" not followed by the point goes
    if (text[leadingZeroAt] == '0' && text[dotAt] != '.') {
        for (int i = leadingZeroAt; text[i]; i++) text[i] = text[i + 1];
    }

    return text;
}
}  // namespace

std::string numberToString(f64 number) {
    const std::string result = formatNumber(number);

    if (coverage().enabled && std::isfinite(number) && number != 0 &&
        !(f64(x87::ftol(Extended::fromDouble(number))) == number)) {
        NumberCensus& census = coverage().formats;

        // (the nested ternary stays here: censusColumn() in its place compiles to other registers)
        const int column = x87::precision() == Precision::Single ? 0 : x87::precision() == Precision::Double ? 1 : 2;
        census.total[column]++;

        {
            const x87::PrecisionScope scope(Precision::Double);
            if (formatNumber(number) != result) census.differFromDouble[column]++;
        }

        {
            const x87::PrecisionScope scope(Precision::Extended);
            if (formatNumber(number) != result) census.differFromExtended[column]++;
        }
    }

    return result;
}

// ToNumber of a string (0xAFF110, type 4) [V]: "0x.." 16, "0" followed only by octal digits 8,
// else a decimal (0xAF3340); the radix ones through 0xAF3480 as an int32, NaN if it isn't one
f64 stringToNumber(const std::string& text) {
    const u32 radix = guessRadix(text);

    if (radix != kDecimalRadix) {
        i32 value = 0;
        return parseIntRadix(radix == kHexRadix ? text.c_str() + kHexPrefixLength : text.c_str(), radix, value)
                   ? f64(value)
                   : NAN;
    }

    f64 out = 0;
    return parseDecimal(text.c_str(), true, out) ? out : NAN;
}

// parseFloat (ASnative 100, 3: 0xB2D300 case 3): 0xAF3340 without the "all of it" rule
f64 parseFloatPrefix(const std::string& text) {
    f64 out = 0;
    return parseDecimal(text.c_str(), false, out) ? out : NAN;
}

// parseInt (ASnative 100, 2: 0xB2D300 case 2) [V]: without a radix, a string that starts "0x" or
// "0X" is read in 16 after those two characters (0xB2DA90, the first characters as they stand: no
// sign or space before them), a "0" followed by nothing but 0-7 (0xB2DB10, "0" alone too) in 8,
// else in 10; with one, the radix is the argument as an integer and only the "0x" is skipped.
// Then (0xB2FE20): a radix outside 2-36 is NaN; spaces, tabs, CRs and LFs skipped, one sign, the
// digits 0-9 a-z A-Z below the radix up to the first other character, the value built as
// radix x value + digit in registers and kept as a double between digits, none at all NaN; the
// sign applies at the end.
f64 parseIntString(const std::string& text, i32 radixArg, bool radixGiven) {
    const char* cursor = text.c_str();
    const bool hex = cursor[0] == '0' && (cursor[1] == 'x' || cursor[1] == 'X');
    i32 radix;

    if (radixGiven) {
        radix = radixArg;
        if (hex) cursor += kHexPrefixLength;
    } else if (hex) {
        radix = kHexRadix;
        cursor += kHexPrefixLength;
    } else {
        radix = guessRadix(text) == kOctalRadix ? kOctalRadix : kDecimalRadix;
    }

    if (radix < kMinRadix || radix > kMaxRadix) return NAN;

    while (isSpace(*cursor)) cursor++;

    bool negative = false;
    if (*cursor == '+' || *cursor == '-') negative = *cursor++ == '-';

    const Precision prec = x87::precision();
    bool any = false;
    f64 result = 0;

    for (; *cursor; cursor++) {
        const int digit = digitValue(*cursor, u32(radix));
        if (digit < 0) break;

        const Extended scaled = Extended::mul(Extended::fromInt(radix), Extended::fromDouble(result), prec);
        result = Extended::add(scaled, Extended::fromInt(digit), prec).toDouble();
        any = true;
    }

    if (!any) return NAN;

    return negative ? -result : result;
}

}  // namespace LyN::FIRe::ActionScript
