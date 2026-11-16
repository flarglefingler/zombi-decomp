#pragma once

#include "Gear/Core/Types.h"

// The fixed-point trigonometry FIRe's stroker uses (docs/formats/fire.md 8.7): angles in degrees
// as 16.16, the tables built as the exe's are (0xD098C0: floor(2^31 sin(i / 4 degrees)), 0xD07290:
// 2^20 sqrt(1 + (i / 64)^2) rounded).
namespace LyN::FIRe::Tessellation {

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
