#pragma once

#include <cmath>

#include "Gear/Types.h"

// The fixed-point arithmetic of FIRe's tessellator, in 16.16 (docs/formats/fire.md 8.7): the exe's
// multiply, divide and interpolation (the products carry the exe's rounding, so a result is the same
// only from the same terms), the integer square root, the scale a shape's mesh is built at, and the
// trigonometry the stroker uses (angles in degrees as 16.16; sine, cosine, arctangent and hypotenuse
// from tables built as the exe's are). Point2 is the pair of 16.16 numbers those routines take.
// Was: fix16.h, scale.h, trig.h.
namespace LyN::FIRe::Tessellation {

// The 16.16 format: 16 fraction bits, so 1.0 is 0x10000; a number's halves are its low 16 bits and its
// signed high 16 bits. The names start with kFix16 because this is a header (the files that include it
// keep their own constants in anonymous namespaces).
constexpr int kFix16Shift = 16;
constexpr u32 kFix16One = 0x10000;          // 1.0
constexpr u32 kFix16LowMask = 0xFFFF;       // the fraction half
constexpr u32 kFix16RoundHalf = 0x8000;     // 0.5, added before the low halves' product is cut to 16 bits
constexpr i32 kFix16MaxValue = 0x7FFFFFFF;  // the largest value; a division by it, or by the smallest, gives 0
constexpr i32 kFix16MinValue = i32(0x80000000);

// The 16.16 fixed point FIRe's tessellator works in, with the routines the exe does it with. The
// products are not (a x b) >> 16: the low halves' product is rounded and the other three terms
// are exact, all in 32-bit wrap-around arithmetic, so a result is reproduced only by the same
// terms (docs/formats/fire.md 8.7).
inline i32 lo16(u32 v) { return i32(v & kFix16LowMask); }
inline i32 hi16(u32 v) { return i32(i16(v >> kFix16Shift)); }

// 0xADC920: a x b in 16.16
inline i32 fixMul(u32 a, u32 b) {
    const u32 low = ((a & kFix16LowMask) * (b & kFix16LowMask) + kFix16RoundHalf) >> kFix16Shift;
    const u32 sum = low + (b & kFix16LowMask) * u32(hi16(a)) + (a & kFix16LowMask) * u32(hi16(b)) +
                    u32(hi16(a)) * u32(hi16(b)) * kFix16One;

    return i32(sum);
}

// 0xADDFD0: a / b in 16.16, truncated (a 64-bit division of a << 16)
inline i32 fixDiv(i32 a, i32 b) {
    if (a == 0) return 0;
    if (b == 0) return i32(a < 0) + kFix16MaxValue;
    if (b == kFix16MaxValue || b == kFix16MinValue) return 0;
    return i32(i64(a) * kFix16One / b);
}

// 0xB03FF0: start + t x (end - start), both coordinates, with the rounding of the difference's product
inline void fixLerp(const i32* end, const i32* start, u32 t, i32* out) {
    const i32 tHigh = hi16(t);
    const u32 tLow = t & kFix16LowMask;
    for (int k = 0; k < 2; k++) {
        const u32 difference = u32(end[k]) - u32(start[k]);
        const u32 differenceLow = difference & kFix16LowMask;
        const i32 differenceHigh = hi16(difference);

        out[k] = i32(u32(tHigh * differenceHigh) * kFix16One + tLow * u32(differenceHigh) + u32(start[k]) +
                     ((tLow * differenceLow + kFix16RoundHalf) >> kFix16Shift) + differenceLow * u32(tHigh));
    }
}

// 0xB53A50: the integer square root (a Newton step from the table at 0xD0AA48, floor(16 sqrt i),
// then one step more, less one where its square passes)
u32 isqrt(u32 v);

// The scale a shape's mesh is built at (docs/formats/fire.md 8.7). The matrix is FIRe's, twips to
// quarter pixels, its four elements in 16.16.
// 0xB53950: the square root of the matrix's determinant, |a d - b c|, as 16.16
u32 matrixScale(const i32 matrix[4]);

// 0xB539F0: the exponent of the cached scale (the first one asked for) that a request goes to:
// 0 up to twice it (and down to half of it), then 1, 2, ... where the request is more than that
// doubled, and -1, -2, ... below
int scaleExponent(i32 request, i32 cached);

// 0xB539B0: the cached scale shifted by the exponent, within 0x20 and 0x8000000
i32 scaleAtExponent(i32 cached, int exponent);

// 0xB3C8E0 (0xAA21D0 of (0, 1, scale)): 2^32 / scale, the factor that takes the mesh back to twips
// (x 1 / 65536)
u32 inverseScale(i32 scale);

// The fixed-point trigonometry FIRe's stroker uses (docs/formats/fire.md 8.7): angles in degrees
// as 16.16, the tables built as the exe's are (0xD098C0: floor(2^31 sin(i / 4 degrees)), 0xD07290:
// 2^20 sqrt(1 + (i / 64)^2) rounded).
struct Point2 {
    i32 x = 0;
    i32 y = 0;
};

// 0xB04130: the length of (x, y), the longer side times a table's correction for the ratio
i32 hypot16(i32 x, i32 y);

// 0xB44050: the angle of (x, y) given as (y, x), degrees 16.16 in -180..180
i32 atan16(i32 y, i32 x);

// 0xB441C0 and 0xB44260: cos and sin of an angle, 16.16
i32 cos16(i32 angle);
i32 sin16(i32 angle);

// 0xB03FB0: the angle of a point from a centre
i32 angleOf(const Point2& point, const Point2& centre);

// 0xB04300: centre + radius (cos angle, sin angle)
Point2 onCircle(i32 radius, i32 angle, const Point2& centre);

// 0xB040D0 and 0xB04100: the distance as |dx| + |dy| less half the smaller, of two points and of a vector
i32 octagonDistance(const Point2& a, const Point2& b);
i32 octagonLength(i32 x, i32 y);

// 0xB04200: a vector scaled to the length `length` by its hypot16
void scaleToLength(Point2& vector, i32 length);

// 0xB043C0: a vector times a 16.16 factor
Point2 scaleBy(const Point2& vector, i32 factor);

}  // namespace LyN::FIRe::Tessellation
