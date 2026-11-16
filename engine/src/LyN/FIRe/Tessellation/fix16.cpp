#include "FIRe/Tessellation/fix16.h"

namespace LyN::FIRe::Tessellation {

namespace {

// 0xD0AA48: floor(16 sqrt(i))
u32 table(u32 i) { return u32(std::floor(16.0 * std::sqrt(f64(i)))); }

}  // namespace

u32 isqrt(u32 v) {
    if (v < 0x10000) {
        if (v < 0x100) return table(v) >> 4;
        u32 guess;
        if (v < 0x1000)
            guess = v < 0x400 ? (table(v >> 2) >> 3) + 1 : (table(v >> 4) >> 2) + 1;
        else
            guess = v < 0x4000 ? (table(v >> 6) >> 1) + 1 : table(v >> 8) + 1;
        if (guess * guess > v) guess--;

        return guess;
    }

    u32 guess;
    bool twice = false;
    if (v < 0x1000000) {
        if (v < 0x100000)
            guess = v < 0x40000 ? table(v >> 10) * 2 : table(v >> 12) << 2;
        else
            guess = v < 0x400000 ? table(v >> 14) << 3 : table(v >> 16) << 4;
    } else {
        twice = true;
        if (v < 0x10000000)
            guess = v < 0x4000000 ? table(v >> 18) << 5 : table(v >> 20) << 6;
        else
            guess = v < 0x40000000 ? table(v >> 22) << 7 : table(v >> 24) << 8;
    }

    if (twice) guess = (guess + v / guess + 1) >> 1;
    guess = (guess + v / guess + 1) >> 1;
    if (guess * guess > v) guess--;
    return guess;
}

}  // namespace LyN::FIRe::Tessellation
