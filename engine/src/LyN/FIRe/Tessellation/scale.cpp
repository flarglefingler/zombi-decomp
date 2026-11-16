#include "FIRe/Tessellation/scale.h"

#include "FIRe/Tessellation/fix16.h"

namespace LyN::FIRe::Tessellation {

u32 matrixScale(const i32 m[4]) {
    // d a - c b as 64 bits (IMUL), negated if below 0
    i64 det = i64(m[3]) * i64(m[0]) - i64(m[2]) * i64(m[1]);
    u64 abs = det < 0 ? u64(0) - u64(det) : u64(det);
    if (abs < 0xFFFFFFFFull || (det < 0 && i64(abs) < 0)) return isqrt(u32(abs));

    return isqrt(u32(abs >> 16)) << 8;
}

int scaleExponent(i32 request, i32 cached) {
    int e = 0;
    if (cached < request) {
        if (i32(u32(cached) * 2u) < request) {
            int step;
            do {
                e++;
                step = e + 1;
            } while (i32(u32(cached) << (step & 31)) < request);

            return e;
        }
    } else if (request < cached) {
        i32 half = cached >> 1;
        while (request < half) {
            half = cached >> ((e + 2) & 31);
            e++;
        }

        e = -e;
    }

    return e;
}

i32 scaleAtExponent(i32 cached, int exponent) {
    if (exponent < 0) {
        i32 s = cached >> ((-exponent) & 31);
        return s < 0x20 ? 0x20 : s;
    }

    i32 s = i32(u32(cached) << (exponent & 31));
    return s > 0x8000000 ? 0x8000000 : s;
}

// 0xB3C8E0
u32 inverseScale(i32 scale) {
    if (scale == 0) return 0x7FFFFFFF;
    if (scale == 0x7FFFFFFF || scale == i32(0x80000000)) return 0;
    return u32(i64(1) * (i64(1) << 32) / i64(scale));
}

}  // namespace LyN::FIRe::Tessellation
