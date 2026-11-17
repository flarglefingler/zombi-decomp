#pragma once

#include <cmath>

#include "Gear/Types.h"

// Fix16Math (header): Point2.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   fix16.h                            (no class of its own)
//   scale.h                            (no class of its own)
//   trig.h                             Point2

namespace LyN::FIRe::Tessellation {

// The 16.16 fixed point FIRe's tessellator works in, with the routines the exe does it with. The
// products are not (a x b) >> 16: the low halves' product is rounded and the other three terms
// are exact, all in 32-bit wrap-around arithmetic, so a result is reproduced only by the same
// terms (docs/formats/fire.md 8.7).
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
    i32 x = 0, y = 0;
};

// 0xB04130: the length of (x, y), the longer side times a table's correction for the ratio
i32 hypot16(i32 x, i32 y);

// 0xB44050: the angle of (x, y) given as (y, x), degrees 16.16 in -180..180
i32 atan16(i32 y, i32 x);

// 0xB441C0 and 0xB44260: cos and sin of an angle, 16.16
i32 cos16(i32 angle);
i32 sin16(i32 angle);

// 0xB03FB0: the angle of a point from a centre
i32 angleOf(const Point2& p, const Point2& centre);

// 0xB04300: centre + radius (cos angle, sin angle)
Point2 onCircle(i32 radius, i32 angle, const Point2& centre);

// 0xB040D0 and 0xB04100: the distance as |dx| + |dy| less half the smaller, of two points and of a vector
i32 octagonDistance(const Point2& a, const Point2& b);
i32 octagonLength(i32 x, i32 y);

// 0xB04200: a vector scaled to the length `length` by its hypot16
void scaleToLength(Point2& v, i32 length);

// 0xB043C0: a vector times a 16.16 factor
Point2 scaleBy(const Point2& v, i32 factor);

}  // namespace LyN::FIRe::Tessellation
