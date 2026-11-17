#include "FIRe/Tessellation/Fix16Math.h"

#include <cmath>

// Fix16Math (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   fix16.cpp                          (no class of its own)
//   scale.cpp                          (no class of its own)
//   trig.cpp                           (no class of its own)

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

namespace {

constexpr double kPi = 3.14159265358979323846;

// 0xD098C0: 512 entries, 2^31 sin(i quarter degrees), floored
struct SineTable {
    u32 v[513];
    SineTable() {
        for (int i = 0; i < 512; i++) v[i] = u32(std::sin(i * kPi / 720.0) * 2147483648.0);
        v[512] = v[511];  // read only past 127.75 degrees, which the callers never reach
    }
};

// 0xD07290: 2^20 sqrt(1 + (i / 64)^2) rounded, 65 entries
struct HypotTable {
    u32 v[66];
    HypotTable() {
        for (int i = 0; i < 65; i++) v[i] = u32(std::sqrt(1.0 + (i / 64.0) * (i / 64.0)) * 1048576.0 + 0.5);
        v[65] = v[64];
    }
};

const SineTable& sines() {
    static const SineTable t;
    return t;
}

const HypotTable& hypots() {
    static const HypotTable t;
    return t;
}

i32 wrapMul(i32 a, i32 b) { return i32(u32(a) * u32(b)); }

// 0xB442E0 at the precisions 0x10, 0x10: sin of an angle within 0..127.75 degrees by the table and a
// linear step (0xB04B70)
i32 sineBy(u32 angle) {
    const u32 index = (angle >> 14) & 0x1FF;
    const u32 base = index << 14;
    const u32 lo = sines().v[index], hi = sines().v[index + 1];
    i32 step;

    if (hi < lo)
        step = -fixMul(lo - hi, angle - base);
    else
        step = fixMul(hi - lo, angle - base);

    return i32(((u32(1) << 14) + lo + u32(step)) >> 15);
}

}  // namespace

i32 hypot16(i32 x, i32 y) {
    u32 a = (u32(x) ^ u32(x >> 31)) - u32(x >> 31);
    u32 b = (u32(y) ^ u32(y >> 31)) - u32(y >> 31);
    u32 least = a;

    if (i32(b) < i32(a)) {
        least = b;
        b = a;
    }

    if (b == 0) return 0;
    u32 ratio;
    if (least == 0 || b == 0x7FFFFFFF || b == 0x80000000)
        ratio = 0;
    else
        ratio = u32(i64(i32(least)) * 65536 / i64(i32(b)));
    const u32 index = u32(i32(ratio) >> 10);
    const u32 f = ratio & 0x3FF;
    const i32 sum = i32((0x400 - f) * hypots().v[index] + hypots().v[index + 1] * f);
    const i32 hi = i32(i16(u32(sum) >> 30));
    const u32 lo = (u32(sum) >> 14) & 0xFFFF;
    const i32 bh = i32(i16(b >> 16));

    return i32((((b & 0xFFFF) * lo + 0x8000u) >> 16) + lo * u32(bh) + (b & 0xFFFF) * u32(hi) +
               u32(bh) * u32(hi) * 0x10000u);
}

i32 atan16(i32 y, i32 x) {
    const bool yNegative = y < 0;
    if (yNegative) y = -y;
    const bool xNegative = x < 0;
    if (xNegative) x = -x;
    i32 angle;
    if (x == y) {
        angle = 0x2D0000;
    } else {
        i32 least = y, most = x;
        if (x < y) {
            least = x;
            most = y;
        }

        if (least == 0) {
            angle = 0;
        } else {
            const u32 t = u32(fixDiv(least, most));
            const u32 tl = t & 0xFFFF;
            const i32 th = hi16(t);
            const i32 t2 = i32(((tl * tl + 0x8000u) >> 16) + u32(th + th) * tl + u32(th) * u32(th) * 0x10000u);

            // atan t = t (1 - t^2 / 3 + t^4 / 5 - t^6 / 7 + t^8 / 9), each step (x * t^2) >> 16
            i32 p = wrapMul(t2, 0x1C71) >> 16;
            p = wrapMul(p - 0x2492, t2) >> 16;
            p = wrapMul(p + 0x3333, t2) >> 16;
            p = wrapMul(p - 0x5555, t2) >> 16;
            const u32 poly = u32(p + 0x10000);
            const u32 pl = poly & 0xFFFF;
            const i32 ph = hi16(poly);
            const u32 radians =
                ((pl * tl + 0x8000u) >> 16) + pl * u32(th) + tl * u32(ph) + u32(ph) * u32(th) * 0x10000u;
            const u32 rl = radians & 0xFFFF;

            // x 180 / pi (0x394BB8 / 65536)
            angle = i32(((rl * 0x4BB8u + 0x8000u) >> 16) + u32(i32(i16(radians >> 16))) * 0x394BB8u + rl * 0x39u);
        }

        if (x < y) angle = 0x5A0000 - angle;
    }

    if (xNegative) angle = 0xB40000 - angle;
    if (yNegative) angle = -angle;
    return angle;
}

namespace {

constexpr i32 kTurn = 0x1680000;  // 360 degrees

// the angle within one turn
i32 inTurn(i32 angle) {
    if (angle >= kTurn) angle = i32(u32(angle) - (u32(angle) / u32(kTurn)) * u32(kTurn));
    if (angle < 0) angle = i32(u32(angle) + (u32(-angle) / u32(kTurn) + 1) * u32(kTurn));
    return angle;
}

}  // namespace

i32 cos16(i32 angle) {
    angle = inTurn(angle);
    bool negative = false;
    if (angle < 0x10E0000) {
        if (angle < 0x5A0000) {
            angle = 0x5A0000 - angle;
        } else {
            angle -= 0x5A0000;
            negative = true;
            if (0x5A0000 < angle) angle = 0xB40000 - angle;
        }
    } else {
        angle -= 0x10E0000;
    }

    const i32 r = sineBy(u32(angle));
    return negative ? -r : r;
}

i32 sin16(i32 angle) {
    angle = inTurn(angle);
    const bool negative = angle >= 0xB40000;
    if (negative) angle -= 0xB40000;
    if (0x5A0000 < angle) angle = 0xB40000 - angle;
    const i32 r = sineBy(u32(angle));

    return negative ? -r : r;
}

i32 angleOf(const Point2& p, const Point2& c) { return atan16(p.y - c.y, p.x - c.x); }

Point2 onCircle(i32 radius, i32 angle, const Point2& centre) {
    Point2 out;
    out.x = fixMul(u32(radius), u32(cos16(angle))) + centre.x;
    out.y = fixMul(u32(radius), u32(sin16(angle))) + centre.y;
    return out;
}

i32 octagonLength(i32 x, i32 y) {
    if (x < 0) x = -x;
    if (y < 0) y = -y;
    const i32 least = y <= x ? y : x;
    return (y - (least >> 1)) + x;
}

i32 octagonDistance(const Point2& a, const Point2& b) { return octagonLength(a.x - b.x, a.y - b.y); }

void scaleToLength(Point2& v, i32 length) {
    const i32 h = hypot16(v.x, v.y);
    if (h <= 0) return;
    u32 ratio;
    if (length == 0 || h == 0x7FFFFFFF || h == i32(0x80000000))
        ratio = 0;
    else
        ratio = u32(fixDiv(length, h));
    v.x = fixMul(u32(v.x), ratio);
    v.y = fixMul(u32(v.y), ratio);
}

Point2 scaleBy(const Point2& v, i32 factor) { return {fixMul(u32(v.x), u32(factor)), fixMul(u32(v.y), u32(factor))}; }

}  // namespace LyN::FIRe::Tessellation
