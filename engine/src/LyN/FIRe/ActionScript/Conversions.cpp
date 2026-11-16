#include "FIRe/ActionScript/Conversions.h"

#include <cmath>

namespace LyN::FIRe::ActionScript {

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

}  // namespace LyN::FIRe::ActionScript
