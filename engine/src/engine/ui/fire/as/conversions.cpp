#include "fire/as/conversions.h"

#include <cmath>
#include <cstring>

namespace fire::as {

namespace {

// value x 10^exp by squaring, as Flash computes its digits (the rounding errors are part of the
// result)
f64 decimalShift(f64 value, i32 exp) {
    f64 base = 10.0;
    if (exp > 0) {
        while (exp > 0) {
            if (exp & 1) value *= base;
            exp >>= 1;
            base *= base;
        }
    } else {
        u32 e = u32(-i64(exp));
        while (e > 0) {
            if (e & 1) value /= base;
            e >>= 1;
            base *= base;
        }
    }
    return value;
}

bool isWhite(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

int digitValue(char c, u32 radix) {
    int d = -1;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
    else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
    return d >= 0 && u32(d) < radix ? d : -1;
}

// ToNumber of a string (0xAFF110, type 4) [V]: "0x.." 16, "0" followed only by octal digits 8, else
// 10, judged on the first characters as they stand (0xB2DA90, 0xB2DB10: a sign or a space before
// them makes it decimal)
u32 guessRadix(const std::string& s) {
    const size_t i = 0;
    if (i < s.size() && s[i] == '0') {
        if (i + 1 < s.size() && (s[i + 1] == 'x' || s[i + 1] == 'X')) return 16;
        for (size_t j = i + 1; j < s.size(); j++)
            if (s[j] < '0' || s[j] > '7') return 10;
        return 8;
    }
    return 10;
}

// A whole string as a wrapping int32 in a radix, with an optional sign; false if empty or not
// all digits
bool parseIntRadix(const std::string& s, u32 radix, i32& out) {
    size_t i = 0;
    bool neg = false;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) neg = s[i++] == '-';
    if (i >= s.size()) return false;
    u32 v = 0;
    for (; i < s.size(); i++) {
        const int d = digitValue(s[i], radix);
        if (d < 0) return false;
        v = v * radix + u32(d);
    }
    out = i32(neg ? 0u - v : v);
    return true;
}

// The decimal number at the start of s (after white space); `strict`: NaN unless it's all of s
f64 parseFloatImpl(const std::string& str, bool strict) {
    size_t p = 0;
    while (p < str.size() && isWhite(str[p])) p++;
    bool neg = false;
    if (p < str.size() && (str[p] == '-' || str[p] == '+')) neg = str[p++] == '-';
    const size_t afterSign = p;
    while (p < str.size() && str[p] >= '0' && str[p] <= '9') p++;
    i32 exp = i32(p - afterSign) - 1;
    if (p < str.size() && str[p] == '.') {
        p++;
        while (p < str.size() && str[p] >= '0' && str[p] <= '9') p++;
    }
    if (p == afterSign) return NAN;
    if (p < str.size() && (str[p] == 'e' || str[p] == 'E')) {
        p++;
        bool eneg = false;
        if (p < str.size() && (str[p] == '-' || str[p] == '+')) eneg = str[p++] == '-';
        u32 e = 0;
        while (p < str.size() && str[p] >= '0' && str[p] <= '9') e = e * 10 + u32(str[p++] - '0');
        exp += eneg ? -i32(e) : i32(e);
    }
    if (strict && p < str.size()) return NAN;
    f64 result = 0;
    for (size_t i = afterSign; i < str.size(); i++) {
        const char c = str[i];
        if (c >= '0' && c <= '9') {
            result += decimalShift(f64(c - '0'), exp);
            exp--;
        } else if (c != '.') {
            break;
        }
    }
    return neg ? -result : result;
}

}  // namespace

// Flash's number formatting, after Ruffle's reproduction of it (core/src/avm1/value.rs,
// f64_to_string; MIT licence, (c) Ruffle LLC and contributors): the decimal exponent from the
// binary one, the digits by repeated multiplication, 15 significant digits rounded half up on the
// 16th, exponential notation outside 1e-5 <= |n| < 1e15.
std::string numberToString(f64 n) {
    if (std::isnan(n)) return "NaN";
    if (n == INFINITY) return "Infinity";
    if (n == -INFINITY) return "-Infinity";
    if (n == 0) return "0";
    if (n >= -2147483648.0 && n <= 2147483647.0 && n == std::trunc(n)) return std::to_string(i32(n));

    std::string buf;
    const bool negative = n < 0;
    if (negative) {
        n = -n;
        buf.push_back('-');
    }
    u64 bits;
    std::memcpy(&bits, &n, 8);
    i32 expBase2 = i32((bits >> 52) & 0x7FF) - 1023;
    if (expBase2 == -1023) {  // subnormal
        const f64 scaled = n * 1.801439850948198e16;  // 2^54
        std::memcpy(&bits, &scaled, 8);
        expBase2 = i32((bits >> 52) & 0x7FF) - 1023 - 54;
    }
    i32 exp = i32(std::round(f64(expBase2) * 0.301029995663981));
    f64 mantissa = decimalShift(n, -exp);
    if (i32(mantissa) == 0) {
        exp--;
        mantissa = decimalShift(n, -exp);
    }
    if (i32(mantissa) >= 10) {
        exp++;
        mantissa = decimalShift(n, -exp);
    }
    auto digit = [&]() {
        const i32 d = i32(mantissa);
        mantissa -= f64(d);
        mantissa *= 10.0;
        return char('0' + d);
    };
    constexpr i32 kDigits = 15;
    if (exp >= 15) {
        buf.push_back(digit());
        buf.push_back('.');
        for (i32 i = 0; i < kDigits - 1; i++) buf.push_back(digit());
    } else if (exp >= 0) {
        buf.push_back('0');
        for (i32 i = 0; i <= exp; i++) buf.push_back(digit());
        buf.push_back('.');
        for (i32 i = 0; i < kDigits - exp - 1; i++) buf.push_back(digit());
        exp = 0;
    } else if (exp >= -5) {
        buf += "00.";
        buf.append(size_t(-exp - 1), '0');
        for (i32 i = 0; i < kDigits; i++) buf.push_back(digit());
        exp = 0;
    } else {
        buf.push_back('0');
        buf.push_back(digit());
        buf.push_back('.');
        for (i32 i = 0; i < kDigits - 1; i++) buf.push_back(digit());
    }
    if (digit() >= '5') {
        for (size_t i = buf.size(); i-- > 0;) {
            if (buf[i] == '9') {
                buf[i] = '0';
            } else if (buf[i] >= '0') {
                buf[i]++;
                break;
            }
        }
    }
    while (!buf.empty() && buf.back() == '0') buf.pop_back();
    if (!buf.empty() && buf.back() == '.') buf.pop_back();
    if (exp != 0) {
        size_t lead = 0;
        while (lead < buf.size() && buf[lead] == '0') lead++;
        buf.erase(0, lead);
        if (buf.empty()) {
            buf = "1";
            exp++;
        } else {
            size_t last = buf.find_last_not_of('0');
            if (last == std::string::npos) last = 0;
            if (last == 0) {
                exp += i32(buf.size()) - 1;
                buf.resize(1);
            }
        }
        buf += exp > 0 ? "e+" : "e-";
        buf += std::to_string(exp > 0 ? exp : -exp);
    }
    size_t start = 0;
    const size_t i = negative ? 1 : 0;
    if (i < buf.size() && buf[i] == '0' && (i + 1 >= buf.size() || buf[i + 1] != '.')) {
        if (i > 0) buf[i] = buf[i - 1];
        start = 1;
    }
    return buf.substr(start);
}

// 0xAFF110's string case: the radix of 0xB2DA90 / 0xB2DB10, the whole string then an int (0xAF3480) or a
// decimal number (0xAF3340), NaN if there's more
f64 stringToNumber(const std::string& s) {
    const u32 radix = guessRadix(s);
    if (radix != 10) {
        // Flash doesn't skip a hexadecimal prefix after a sign: "-0x10" is NaN
        const std::string digits = radix == 16 ? s.substr(2) : s;
        i32 v = 0;
        return parseIntRadix(digits, radix, v) ? f64(v) : NAN;
    }
    return parseFloatImpl(s, true);
}

f64 parseFloatPrefix(const std::string& s) { return parseFloatImpl(s, false); }

// parseInt (ASnative 100, 2: 0xB2D300 case 2) [V]: without a radix, a string that starts "0x" or
// "0X" is read in 16 after those two characters (0xB2DA90, the first characters as they stand: no
// sign or space before them), a "0" followed by nothing but 0-7 (0xB2DB10, "0" alone too) in 8, else
// in 10; with one, the radix is the argument as an integer and only the "0x" is skipped. Then
// (0xB2FE20): a radix outside 2-36 is NaN; spaces, tabs, CRs and LFs skipped, one sign, the digits
// 0-9 a-z A-Z below the radix up to the first other character (the value built as radix x value +
// digit), none at all NaN; the sign applies at the end.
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
        bool octal = false;
        if (p[0] == '0') {
            octal = true;
            for (const char* q = p + 1; *q; q++)
                if (*q < '0' || *q > '7') {
                    octal = false;
                    break;
                }
        }
        radix = octal ? 8 : 10;
    }
    if (radix < 2 || radix > 36) return NAN;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    bool negative = false;
    if (*p == '+' || *p == '-') negative = *p++ == '-';
    bool any = false;
    f64 result = 0;
    for (; *p; p++) {
        const int d = digitValue(*p, u32(radix));
        if (d < 0) break;
        result = f64(radix) * result + d;
        any = true;
    }
    if (!any) return NAN;
    return negative ? -result : result;
}

i32 toInt32(f64 n) { return i32(toUint32(n)); }

u32 toUint32(f64 n) {
    if (!std::isfinite(n)) return 0;
    const f64 t = std::trunc(n);
    const f64 m = std::fmod(t, 4294967296.0);
    return u32(i64(m < 0 ? m + 4294967296.0 : m));
}

std::u16string toUtf16(const std::string& s) {
    std::u16string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const u8 c = u8(s[i]);
        u32 cp = 0xFFFD;
        size_t n = 1;
        if (c < 0x80) {
            cp = c;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            cp = (c & 0x1F) << 6 | (u8(s[i + 1]) & 0x3F);
            n = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            cp = (c & 0x0F) << 12 | (u8(s[i + 1]) & 0x3F) << 6 | (u8(s[i + 2]) & 0x3F);
            n = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
            cp = (c & 0x07) << 18 | (u8(s[i + 1]) & 0x3F) << 12 | (u8(s[i + 2]) & 0x3F) << 6 | (u8(s[i + 3]) & 0x3F);
            n = 4;
        }
        i += n;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(char16_t(0xD800 + (cp >> 10)));
            out.push_back(char16_t(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(char16_t(cp));
        }
    }
    return out;
}

namespace {
void appendUtf8(std::string& out, u32 cp) {
    if (cp < 0x80) {
        out.push_back(char(cp));
    } else if (cp < 0x800) {
        out.push_back(char(0xC0 | cp >> 6));
        out.push_back(char(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(char(0xE0 | cp >> 12));
        out.push_back(char(0x80 | (cp >> 6 & 0x3F)));
        out.push_back(char(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(char(0xF0 | cp >> 18));
        out.push_back(char(0x80 | (cp >> 12 & 0x3F)));
        out.push_back(char(0x80 | (cp >> 6 & 0x3F)));
        out.push_back(char(0x80 | (cp & 0x3F)));
    }
}
}  // namespace

std::string toUtf8(const std::u16string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        u32 cp = s[i];
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (s[i + 1] - 0xDC00);
            i++;
        }
        appendUtf8(out, cp);
    }
    return out;
}

std::string toUtf8(char16_t c) {
    std::string out;
    appendUtf8(out, c);
    return out;
}

bool isAscii(const std::string& s) {
    for (char c : s)
        if (u8(c) >= 0x80) return false;
    return true;
}

}  // namespace fire::as
