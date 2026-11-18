#include "CRuntime/Msvcr110.h"

#include <cmath>
#include <limits>

// Msvcr110 (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Libm.cpp                           (no class of its own)
//   Qsort.cpp                          (no class of its own)

namespace LyN::CRuntime {

// Double-precision kernels from IEEE operations only (+, −, ×, ÷ and the exact frexp, ldexp,
// nearbyint, fmod): no system libm call, so the results don't depend on the platform's.
i64 ftol2(f32 x) {
    // 0xAA23D6
    if (!(std::fabs(x) < 9.2233720368547758e18f)) return std::numeric_limits<i64>::min();
    return i64(std::trunc(f64(x)));
}

namespace {

constexpr f64 kLn2Hi = 6.93147180369123816490e-01;  // the high bits of ln 2 (a multiple of it by an
constexpr f64 kLn2Lo = 1.90821492927058770002e-10;  // integer under 2^11 is exact), and the rest
constexpr f64 kInvLn2 = 1.44269504088896338700e+00;
constexpr f64 kPio2Hi = 1.57079632673412561417e+00;  // π/2's first 33 bits, and the rest
constexpr f64 kPio2Lo = 6.07710050650619224932e-11;
constexpr f64 kTwoOverPi = 6.36619772367581382433e-01;
constexpr f64 kSqrtHalf = 7.07106781186547524401e-01;

// ln x for a finite x > 0: x = m·2^e with m in [√½, √2), ln m = 2·atanh((m − 1)/(m + 1)) by its
// series to s^23 (|s| ≤ 0.1716: the next term is below 1e−17)
f64 log(f64 x) {
    int e = 0;
    f64 m = std::frexp(x, &e);
    if (m < kSqrtHalf) {
        m = m * 2.0;
        e = e - 1;
    }

    const f64 s = (m - 1.0) / (m + 1.0);
    const f64 s2 = s * s;
    f64 sum = 1.0 / 23.0;

    for (int k = 21; k >= 1; k -= 2) sum = sum * s2 + 1.0 / f64(k);
    const f64 lnm = 2.0 * s * sum;
    return f64(e) * kLn2Hi + (f64(e) * kLn2Lo + lnm);
}

// e^t: t = k·ln 2 + r with |r| ≤ ln 2 / 2, e^r by its Taylor series to r^16
f64 exp(f64 t) {
    if (t > 709.8) return std::numeric_limits<f64>::infinity();
    if (t < -745.2) return 0.0;
    const f64 k = std::nearbyint(t * kInvLn2);
    const f64 r = (t - k * kLn2Hi) - k * kLn2Lo;
    f64 p = 1.0;

    for (int n = 16; n >= 1; n--) p = 1.0 + p * r / f64(n);
    return std::ldexp(p, int(k));
}

// sin and cos of |r| ≤ π/4 by their Taylor series (to r^21 and r^22)
f64 sinKernel(f64 r) {
    const f64 r2 = r * r;
    f64 p = 1.0;
    for (int n = 21; n >= 3; n -= 2) p = 1.0 - p * r2 / (f64(n) * f64(n - 1));
    return r * p;
}

f64 cosKernel(f64 r) {
    const f64 r2 = r * r;
    f64 p = 1.0;
    for (int n = 22; n >= 2; n -= 2) p = 1.0 - p * r2 / (f64(n) * f64(n - 1));
    return p;
}

// x = k·π/2 + r, |r| ≤ π/4 (the quadrant k mod 4)
f64 reduce(f64 x, int& quadrant) {
    if (std::fabs(x) > 1.0e6) x = std::fmod(x, 4.0 * (kPio2Hi + kPio2Lo));  // [I] far out: rough
    const f64 k = std::nearbyint(x * kTwoOverPi);
    quadrant = int(i64(k) & 3);
    return (x - k * kPio2Hi) - k * kPio2Lo;
}

bool isOddInteger(f32 y) {
    if (std::nearbyint(y) != y) return false;
    if (std::fabs(y) >= 16777216.0f) return false;
    return (i64(y) & 1) != 0;
}

}  // namespace

f32 libm_sse2_powf(f32 x, f32 y) {
    if (y == 0.0f) return 1.0f;
    if (x == 1.0f) return 1.0f;
    if (std::isnan(x) || std::isnan(y)) return std::numeric_limits<f32>::quiet_NaN();
    const bool integer = std::nearbyint(y) == y;
    const bool odd = isOddInteger(y);
    if (x == 0.0f) {
        const f32 r = y > 0.0f ? 0.0f : std::numeric_limits<f32>::infinity();
        return odd && std::signbit(x) ? -r : r;
    }

    if (std::isinf(y)) {
        const f32 ax = std::fabs(x);
        if (ax == 1.0f) return 1.0f;
        return (ax > 1.0f) == (y > 0.0f) ? std::numeric_limits<f32>::infinity() : 0.0f;
    }

    if (std::isinf(x)) {
        const f32 r = y > 0.0f ? std::numeric_limits<f32>::infinity() : 0.0f;
        return x < 0.0f && odd ? -r : r;
    }

    if (x < 0.0f && !integer) return std::numeric_limits<f32>::quiet_NaN();
    const f64 r = exp(f64(y) * log(std::fabs(f64(x))));
    return f32(x < 0.0f && odd ? -r : r);
}

f32 libm_sse2_sinf(f32 x) {
    if (std::isnan(x) || std::isinf(x)) return std::numeric_limits<f32>::quiet_NaN();
    if (x == 0.0f) return x;
    int q = 0;
    const f64 r = reduce(f64(x), q);
    switch (q) {
        case 0:
            return f32(sinKernel(r));
        case 1:
            return f32(cosKernel(r));
        case 2:
            return f32(-sinKernel(r));
        default:
            return f32(-cosKernel(r));
    }
}

f32 libm_sse2_cosf(f32 x) {
    if (std::isnan(x) || std::isinf(x)) return std::numeric_limits<f32>::quiet_NaN();
    int q = 0;
    const f64 r = reduce(f64(x), q);
    switch (q) {
        case 0:
            return f32(cosKernel(r));
        case 1:
            return f32(-sinKernel(r));
        case 2:
            return f32(-cosKernel(r));
        default:
            return f32(sinKernel(r));
    }
}

namespace {

// atan z for |z| ≤ 1: halved twice by atan z = 2·atan(z / (1 + √(1 + z²))) (|t| ≤ tan π/16 then),
// then its series to t^31 (the next term is below 1e−23)
f64 atanUnit(f64 z) {
    f64 t = z;
    for (int i = 0; i < 2; i++) t = t / (1.0 + std::sqrt(1.0 + t * t));
    const f64 t2 = t * t;
    f64 sum = 1.0 / 31.0;
    for (int k = 29; k >= 1; k -= 2) sum = sum * -t2 + 1.0 / f64(k);

    return 4.0 * (t * sum);
}

}  // namespace

f64 libm_sse2_atan2(f64 y, f64 x) {
    if (std::isnan(x) || std::isnan(y)) return std::numeric_limits<f64>::quiet_NaN();
    const f64 pi = 2.0 * kPio2Hi + 2.0 * kPio2Lo;
    if (y == 0.0) return (x > 0.0 || (x == 0.0 && !std::signbit(x))) ? y : std::copysign(pi, y);
    if (x == 0.0) return std::copysign(kPio2Hi + kPio2Lo, y);
    if (std::isinf(x)) {
        if (std::isinf(y)) return std::copysign(x > 0.0 ? 0.5 * (kPio2Hi + kPio2Lo) : 1.5 * (kPio2Hi + kPio2Lo), y);
        return x > 0.0 ? std::copysign(0.0, y) : std::copysign(pi, y);
    }

    if (std::isinf(y)) return std::copysign(kPio2Hi + kPio2Lo, y);
    const f64 ax = std::fabs(x), ay = std::fabs(y);
    f64 a = ay <= ax ? atanUnit(ay / ax) : (kPio2Hi - atanUnit(ax / ay)) + kPio2Lo;
    if (x < 0.0) a = (2.0 * kPio2Hi - a) + 2.0 * kPio2Lo;

    return std::copysign(a, y);
}

f32 libm_sse2_asinf(f32 x) {
    if (std::isnan(x) || std::fabs(x) > 1.0f) return std::numeric_limits<f32>::quiet_NaN();
    if (x == 0.0f) return x;
    const f64 d = f64(x);
    return f32(libm_sse2_atan2(d, std::sqrt((1.0 - d) * (1.0 + d))));
}

f32 libm_sse2_acosf(f32 x) {
    if (std::isnan(x) || std::fabs(x) > 1.0f) return std::numeric_limits<f32>::quiet_NaN();
    const f64 d = f64(x);
    return f32(libm_sse2_atan2(std::sqrt((1.0 - d) * (1.0 + d)), d));
}

namespace {

constexpr size_t kCutoff = 8;  // partitions of up to this many elements use the selection sort

void swapBytes(char* a, char* b, size_t width) {
    if (a == b) return;
    while (width--) {
        const char t = *a;
        *a++ = *b;
        *b++ = t;
    }
}

// The short sort: the largest element of [lo, hi] moved to hi, hi stepped down; ties keep the first
// largest (an element replaces the running maximum only when it compares greater)
void shortSort(char* lo, char* hi, size_t width, int (*compare)(const void*, const void*)) {
    while (hi > lo) {
        char* max = lo;
        for (char* p = lo + width; p <= hi; p += width)
            if (compare(p, max) > 0) max = p;
        swapBytes(max, hi, width);
        hi -= width;
    }
}

}  // namespace

void qsort(void* base, size_t num, size_t width, int (*compare)(const void*, const void*)) {
    if (num < 2) return;

    // The pending partitions (8 * sizeof(void*) - 2 deep in the CRT; a 32-bit size never needs more)
    char* loStack[62];
    char* hiStack[62];
    int depth = 0;
    char* lo = static_cast<char*>(base);
    char* hi = lo + width * (num - 1);

    for (;;) {
        const size_t size = size_t(hi - lo) / width + 1;
        if (size <= kCutoff) {
            shortSort(lo, hi, width, compare);
        } else {
            // The median of the first, middle and last elements, left at the middle
            char* mid = lo + (size / 2) * width;
            if (compare(lo, mid) > 0) swapBytes(lo, mid, width);
            if (compare(lo, hi) > 0) swapBytes(lo, hi, width);
            if (compare(mid, hi) > 0) swapBytes(mid, hi, width);
            char* loGuy = lo;
            char* hiGuy = hi;

            // Partition round the element at mid (which moves when it's swapped)
            for (;;) {
                if (mid > loGuy) {
                    do {
                        loGuy += width;
                    } while (loGuy < mid && compare(loGuy, mid) <= 0);
                }

                if (mid <= loGuy) {
                    do {
                        loGuy += width;
                    } while (loGuy <= hi && compare(loGuy, mid) <= 0);
                }

                do {
                    hiGuy -= width;
                } while (hiGuy > mid && compare(hiGuy, mid) > 0);
                if (hiGuy < loGuy) break;
                swapBytes(loGuy, hiGuy, width);
                if (mid == hiGuy) mid = loGuy;
            }

            // The elements equal to the pivot next to it are left out of both halves
            hiGuy += width;
            if (mid < hiGuy) {
                do {
                    hiGuy -= width;
                } while (hiGuy > mid && compare(hiGuy, mid) == 0);
            }

            if (mid >= hiGuy) {
                do {
                    hiGuy -= width;
                } while (hiGuy > lo && compare(hiGuy, mid) == 0);
            }

            // The smaller half next, the larger one pushed
            if (hiGuy - lo >= hi - loGuy) {
                if (lo < hiGuy) {
                    loStack[depth] = lo;
                    hiStack[depth] = hiGuy;
                    ++depth;
                }

                if (loGuy < hi) {
                    lo = loGuy;
                    continue;
                }
            } else {
                if (loGuy < hi) {
                    loStack[depth] = loGuy;
                    hiStack[depth] = hi;
                    ++depth;
                }

                if (lo < hiGuy) {
                    hi = hiGuy;
                    continue;
                }
            }
        }

        if (--depth < 0) return;
        lo = loStack[depth];
        hi = hiStack[depth];
    }
}

}  // namespace LyN::CRuntime
