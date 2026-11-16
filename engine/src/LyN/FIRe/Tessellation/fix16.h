#pragma once

#include <cmath>

#include "Gear/Core/Types.h"

// The 16.16 fixed point FIRe's tessellator works in, with the routines the exe does it with. The
// products are not (a x b) >> 16: the low halves' product is rounded and the other three terms
// are exact, all in 32-bit wrap-around arithmetic, so a result is reproduced only by the same
// terms (docs/formats/fire.md 8.7).
namespace LyN::FIRe::Tessellation {

inline i32 lo16(u32 v) { return i32(v & 0xFFFF); }
inline i32 hi16(u32 v) { return i32(i16(v >> 16)); }

// 0xADC920: a x b in 16.16
inline i32 fixMul(u32 a, u32 b) {
    const u32 low = ((a & 0xFFFF) * (b & 0xFFFF) + 0x8000u) >> 16;
    const u32 sum =
        low + (b & 0xFFFF) * u32(hi16(a)) + (a & 0xFFFF) * u32(hi16(b)) + u32(hi16(a)) * u32(hi16(b)) * 0x10000u;

    return i32(sum);
}

// 0xADDFD0: a / b in 16.16, truncated (a 64-bit division of a << 16)
inline i32 fixDiv(i32 a, i32 b) {
    if (a == 0) return 0;
    if (b == 0) return i32(a < 0) + 0x7FFFFFFF;
    if (b == 0x7FFFFFFF || b == i32(0x80000000)) return 0;
    return i32(i64(a) * 65536 / b);
}

// 0xB03FF0: p0 + t x (p1 - p0), both coordinates, with the rounding of the difference's product
inline void fixLerp(const i32* p1, const i32* p0, u32 t, i32* out) {
    const i32 th = hi16(t);
    const u32 tl = t & 0xFFFF;
    for (int k = 0; k < 2; k++) {
        const u32 diff = u32(p1[k]) - u32(p0[k]);
        const u32 dl = diff & 0xFFFF;
        const i32 dh = hi16(diff);

        out[k] = i32(u32(th * dh) * 0x10000u + tl * u32(dh) + u32(p0[k]) + ((tl * dl + 0x8000u) >> 16) + dl * u32(th));
    }
}

// 0xB53A50: the integer square root (a Newton step from the table at 0xD0AA48, floor(16 sqrt i),
// then one step more, less one where its square passes)
u32 isqrt(u32 v);

}  // namespace LyN::FIRe::Tessellation
